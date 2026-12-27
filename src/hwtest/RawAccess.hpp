#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/I2C/Mux.hpp>
#include <span>

namespace HwTest {

/// The test's own way to the silicon, past the driver under test: one transaction on the queued
/// bus, behind the switch's channel if the part is behind one. What it reads is held against
/// what the driver says, and what the data sheet says the driver should have written.
///
/// It takes the switch through the arbiter the gates use (as BusScan does), so the drivers go on
/// between two transactions. A transaction is one request -- a write, or a write and a read
/// after a repeated start -- so it cannot land inside a driver's own. That makes it safe beside
/// a register-style driver, whose every read sets the pointer first. It is **not** safe beside a
/// command-style part in the middle of a measurement (an SHT4x between its command and the read):
/// those are not read this way.
///
///     raw.read(segment, 0x48, 0x0F, 2);        // or transfer(segment, address, tx, rxCount)
///     ...
///     switch(raw.poll()) { case Outcome::ok: raw.be16(0); ... }
template<typename BusT, typename MuxT, typename Policy>
class RawAccess {
public:
    using I2c   = typename BusT::I2cBus;
    using Clock = typename BusT::ClockT;
    using Port  = Kvasir::I2C::MuxPort<MuxT, Policy>;

    static constexpr std::size_t maxSend    = 34;
    static constexpr std::size_t maxReceive = 64;
    static constexpr auto        timeout    = std::chrono::seconds{1};

    enum class Outcome : std::uint8_t {
        idle,      ///< nothing asked
        waiting,   ///< claiming the switch, or on the wire
        ok,
        nak,
        fault,   ///< a bus fault, or the switch was not to be had within Timeout
    };

    explicit RawAccess(BusT& bus) {
        port_.bind(bus.template get<MuxT>(),
                   bus.template arbiter<0>(),
                   bus.template arbiter<0>().turnSwitch);
    }

    RawAccess(RawAccess const&)            = delete;
    RawAccess& operator=(RawAccess const&) = delete;

    /// `tx` then, if `rxCount` is not 0, a repeated start and `rxCount` bytes read. False while
    /// another transaction is under way, or when it does not fit.
    bool transfer(std::size_t                   segment,
                  std::uint8_t                  address,
                  std::span<std::uint8_t const> tx,
                  std::size_t                   rxCount) {
        if(state_ == State::claim || state_ == State::wait) { return false; }
        if(tx.size() > maxSend || rxCount > maxReceive) { return false; }
        for(std::size_t i = 0; i < tx.size(); ++i) { tx_[i] = std::byte{tx[i]}; }
        txCount_ = tx.size();
        rxCount_ = rxCount;
        segment_ = segment;
        address_ = address;
        askedAt_ = Clock::now();
        state_   = State::claim;
        outcome_ = Outcome::waiting;
        return true;
    }

    /// `count` bytes from the one-byte register `reg`.
    bool read(std::size_t  segment,
              std::uint8_t address,
              std::uint8_t reg,
              std::size_t  count) {
        std::array<std::uint8_t, 1> const tx{reg};
        return transfer(segment, address, tx, count);
    }

    /// One byte into the one-byte register `reg`.
    bool write(std::size_t  segment,
               std::uint8_t address,
               std::uint8_t reg,
               std::uint8_t value) {
        std::array<std::uint8_t, 2> const tx{reg, value};
        return transfer(segment, address, tx, 0);
    }

    /// Once per loop turn while a transaction is under way; what became of it.
    Outcome poll() {
        switch(state_) {
        case State::idle: return outcome_;
        case State::claim:
            if(segment_ != 0 && !port_.claim(BusT::channelOfSegment(segment_))) {
                if(Clock::now() - askedAt_ > timeout) { finish_(Outcome::fault); }
                return outcome_;
            }
            if(submit_()) { state_ = State::wait; }
            return outcome_;
        case State::wait:
            if(ready_.load(std::memory_order_acquire)) {
                auto const r = result_.load(std::memory_order_relaxed);
                finish_(r == I2c::Result::ok     ? Outcome::ok
                        : r == I2c::Result::nack ? Outcome::nak
                                                 : Outcome::fault);
            } else if(Clock::now() - sentAt_ > timeout) {
                generation_.fetch_add(1, std::memory_order_relaxed);
                finish_(Outcome::fault);
            }
            return outcome_;
        }
        return outcome_;
    }

    [[nodiscard]] bool busy() const { return state_ != State::idle; }

    [[nodiscard]] std::uint8_t u8(std::size_t i) const { return static_cast<std::uint8_t>(rx_[i]); }

    [[nodiscard]] std::uint16_t be16(std::size_t i) const {
        return static_cast<std::uint16_t>((static_cast<unsigned>(u8(i)) << 8U) | u8(i + 1));
    }

    [[nodiscard]] std::uint16_t le16(std::size_t i) const {
        return static_cast<std::uint16_t>((static_cast<unsigned>(u8(i + 1)) << 8U) | u8(i));
    }

    [[nodiscard]] std::int16_t s16be(std::size_t i) const {
        return static_cast<std::int16_t>(be16(i));
    }

    [[nodiscard]] std::int16_t s16le(std::size_t i) const {
        return static_cast<std::int16_t>(le16(i));
    }

private:
    enum class State : std::uint8_t { idle, claim, wait };

    bool submit_() {
        ready_.store(false, std::memory_order_relaxed);
        typename I2c::Request req{};
        req.address     = address_;
        req.sendData    = std::span<std::byte const>{tx_}.first(txCount_);
        req.receiveData = std::span<std::byte>{rx_}.first(rxCount_);
        // As ProbeSlot: an answer to a transaction that was given up on is not this one's.
        auto const gen = generation_.load(std::memory_order_relaxed);
        req.callback   = [this, gen](typename I2c::Result r) {
            if(gen != generation_.load(std::memory_order_relaxed)) { return; }
            result_.store(r, std::memory_order_relaxed);
            ready_.store(true, std::memory_order_release);
        };
        if(!I2c::submit(req)) { return false; }   // a full queue: next turn
        sentAt_ = Clock::now();
        return true;
    }

    void finish_(Outcome outcome) {
        if(segment_ != 0) { port_.release(); }
        outcome_ = outcome;
        state_   = State::idle;
    }

    Port                              port_{};
    std::array<std::byte, maxSend>    tx_{};
    std::array<std::byte, maxReceive> rx_{};
    std::size_t                       txCount_{};
    std::size_t                       rxCount_{};
    std::size_t                       segment_{};
    std::uint8_t                      address_{};
    State                             state_{State::idle};
    Outcome                           outcome_{Outcome::idle};
    typename Clock::time_point        askedAt_{};
    typename Clock::time_point        sentAt_{};
    std::atomic<std::uint32_t>        generation_;
    std::atomic<bool>                 ready_{false};
    std::atomic<typename I2c::Result> result_{};
};

}   // namespace HwTest
