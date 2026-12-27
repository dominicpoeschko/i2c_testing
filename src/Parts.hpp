#pragma once
#include "ApplicationConfig.hpp"
//

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <kvasir/Devices/I2C/Adapters/SegmentBackends.hpp>
#include <string_view>
#include <utility>

// -- the parts that are more than read: what the bench does with them ----------------------------
//
// The memory's log book, the expander's change log, the 7-segment display on the LED driver, the
// vibration sensor's swings, the DHT20's calibration restore, and for the boards of 2026-09-16 the
// GNSS receiver's frames, the clock set from them, the soil sensor's one-time provisioning and
// the NAU7802's calibration registers: the state that sits on top of the engine for the parts
// the bench exercises rather than only reads. main.cpp's App owns one
// of each and calls them from its loop; Overview.hpp draws what they know.

// -- the CAT24C512's log book --------------------------------------------------------------

using EepromRead  = Chips::At24c512::ReadPage;
using EepromWrite = Chips::At24c512::WritePage;

constexpr std::size_t eepromPageSize = 128;

/// The *last* page of the 65536-byte part, so that a bench firmware writing its own book
/// keeping does not step on whatever someone put at the front of the memory.
constexpr std::uint16_t eepromLogPage = 0xFF80;

/// How often the page is read back once it has been written: retention, and a standing
/// exercise of the two-address-byte read path.
constexpr auto eepromWatchPeriod = std::chrono::seconds{5};

/// A page the firmware wrote: four signature bytes, a boot counter, and a pattern derived
/// from that counter over the rest. Reading it back tells three things at once -- the part
/// answers, it kept what it was given, and how many times this firmware has started.
constexpr std::array<std::uint8_t, 4> eepromMagic{'K', 'V', 'S', 'R'};

using EepromPage = std::array<std::uint8_t, eepromPageSize>;

constexpr std::uint8_t eepromFill(std::size_t   i,
                                  std::uint32_t boots) {
    return static_cast<std::uint8_t>((i * 7U + boots * 31U) & 0xFFU);
}

constexpr void makeLogPage(EepromPage&   page,
                           std::uint32_t boots) {
    for(std::size_t i = 0; i < eepromMagic.size(); ++i) { page[i] = eepromMagic[i]; }
    for(std::size_t i = 0; i < 4; ++i) {
        page[4 + i] = static_cast<std::uint8_t>((boots >> (8U * i)) & 0xFFU);
    }
    for(std::size_t i = 8; i < eepromPageSize; ++i) { page[i] = eepromFill(i, boots); }
}

constexpr bool hasMagic(EepromPage const& page) {
    for(std::size_t i = 0; i < eepromMagic.size(); ++i) {
        if(page[i] != eepromMagic[i]) { return false; }
    }
    return true;
}

constexpr std::uint32_t bootsIn(EepromPage const& page) {
    std::uint32_t v = 0;
    for(std::size_t i = 0; i < 4; ++i) { v |= static_cast<std::uint32_t>(page[4 + i]) << (8U * i); }
    return v;
}

/// Where the page read back differs from the page written, or EepromPageSize when it does
/// not. The offset is what tells a bit that did not stick from a page that never landed.
constexpr std::size_t firstDifference(EepromPage const& page,
                                      std::uint32_t     boots) {
    EepromPage want{};
    makeLogPage(want, boots);
    for(std::size_t i = 0; i < eepromPageSize; ++i) {
        if(page[i] != want[i]) { return i; }
    }
    return eepromPageSize;
}

/// Read the log book, write the next entry, read it back, then keep reading it. The
/// memory is the one device here with no cyclic group of its own -- it answers only what
/// it is asked -- so this is what asking looks like: request<ReadPage>() and set<WritePage>()
/// with the phases in between spelled out.
///
/// One page write per boot. The part is good for a million of them, and a write is the
/// only way to know a memory works: a read alone cannot tell a working device from one
/// that is holding what somebody else wrote in 2019.
struct EepromLogBook {
    enum class Phase : std::uint8_t {
        firstRead,   ///< what the last boot left, if anything
        write,       ///< this boot's entry
        verify,      ///< and straight back off the glass
        watch,       ///< re-read every EepromWatchPeriod for as long as it runs
    };

    explicit EepromLogBook(Eeprom& device) : eeprom_{device} {}

    [[nodiscard]] bool hadBook() const { return hadBook_; }

    [[nodiscard]] bool verified() const { return verified_; }

    [[nodiscard]] std::uint32_t boots() const { return boots_; }

    [[nodiscard]] std::uint32_t reads() const { return reads_; }

    [[nodiscard]] std::uint32_t mismatches() const { return mismatches_; }

private:
    Phase                  phase_{Phase::firstRead};
    bool                   asked_{};        ///< the request for this phase is out
    Kvasir::Engine::Ticket ticket_{};       ///< and its ticket, to ask how it went
    bool                   hadBook_{};      ///< the page already carried a log book
    bool                   verified_{};     ///< the read-back matched what was written
    std::uint32_t          boots_{};        ///< the entry this boot wrote
    std::uint32_t          reads_{};        ///< pages read back in the watch phase
    std::uint32_t          mismatches_{};   ///< of those, ones that did not match
    Clock::time_point      next_;

public:
    void turn(Clock::time_point now) {
        // Parked: nothing to ask it, and a phase in flight when it went away is re-asked below
        // once it is back. Not "answering": the memory has no bring-up script and nothing
        // cyclic, so it only answers once something is asked of it -- which is this.
        if(eeprom_.absent()) {
            asked_ = false;
            return;
        }

        // A read that failed on the wire or came back unusable: ask again. Only the reads -- a
        // write stays dirty in the driver until it lands, so the engine is already retrying it
        // and re-setting it here would burn a write cycle for nothing. (Before tickets a failed
        // read was told to the device and not to whoever asked, so this was a 2 s timeout: on
        // 2026-09-09 a wedged bus had left the walk at "boot 0, verify pending" for good.)
        if(asked_ && phase_ != Phase::write && failed_()) { asked_ = false; }

        switch(phase_) {
        case Phase::firstRead:
            if(!asked_) {
                ask();
            } else if(answered_()) {
                auto const& page = eeprom_.latest().data;
                hadBook_         = hasMagic(page);
                boots_           = (hadBook_ ? bootsIn(page) : 0U) + 1U;
                UC_LOG_I("CAT24C512: log book at {:#06x} {}, this is boot {}",
                         eepromLogPage,
                         std::string_view{hadBook_ ? "found" : "not found, writing a new one"},
                         boots_);
                EepromWrite::Value entry{};
                entry.address = eepromLogPage;
                entry.length  = eepromPageSize;
                makeLogPage(entry.data, boots_);
                eeprom_.set<EepromWrite>(entry);
                phase_ = Phase::write;
                asked_ = false;
            }
            break;

        case Phase::write:
            // The driver owns the retry, the page's 10 ms write cycle and the order: the
            // only thing to wait for here is the page no longer being owed.
            if(!eeprom_.pending<EepromWrite>()) {
                phase_ = Phase::verify;
                asked_ = false;
            }
            break;

        case Phase::verify:
            if(!asked_) {
                ask();
            } else if(answered_()) {
                auto const at = firstDifference(eeprom_.latest().data, boots_);
                verified_     = at == eepromPageSize;
                if(verified_) {
                    UC_LOG_I("CAT24C512: {} bytes written at {:#06x} and read back identical",
                             eepromPageSize,
                             eepromLogPage);
                } else {
                    UC_LOG_E("CAT24C512: read-back differs at byte {} of the page at {:#06x}",
                             at,
                             eepromLogPage);
                }
                phase_ = Phase::watch;
                asked_ = false;
                next_  = now + eepromWatchPeriod;
            }
            break;

        case Phase::watch:
            if(asked_ && answered_()) {
                asked_ = false;
                ++reads_;
                auto const at = firstDifference(eeprom_.latest().data, boots_);
                if(at != eepromPageSize) {
                    ++mismatches_;
                    UC_LOG_E("CAT24C512: the page at {:#06x} changed under us at byte {}",
                             eepromLogPage,
                             at);
                }
            }
            if(!asked_ && now >= next_) {
                next_ = now + eepromWatchPeriod;
                ask();
            }
            break;
        }
    }

private:
    Eeprom& eeprom_;

    void ask() {
        ticket_ = eeprom_.request<EepromRead>({eepromLogPage});
        asked_  = true;
    }

    [[nodiscard]] bool answered_() const {
        return eeprom_.answer<EepromRead>(ticket_) == Kvasir::Engine::Answer::ok;
    }

    [[nodiscard]] bool failed_() const {
        auto const how = eeprom_.answer<EepromRead>(ticket_);
        return how == Kvasir::Engine::Answer::failed || how == Kvasir::Engine::Answer::rejected;
    }
};

// -- the MCP23017's pins -------------------------------------------------------------------

/// Nothing is wired to the expander here, so all sixteen pins stay inputs (the part's
/// reset state, and the driver's Initial for Direction) with the pull-ups on: a floating
/// pin then reads 1 and a wire to ground reads 0. `changes` counts the transitions, which
/// is what a probe wire on the bench produces and what the page below shows.
struct ExpanderWatch {
    explicit ExpanderWatch(Expander& device) : expander_{device} {}

    [[nodiscard]] std::uint32_t changes() const { return changes_; }

private:
    std::uint16_t pins_{0xFFFF};
    std::uint32_t changes_{};
    bool          known_{};

public:
    void turn() {
        if(!expander_.fresh()) { return; }
        auto const now = expander_.latest().port;
        if(known_ && now == pins_) { return; }
        if(known_) {
            ++changes_;
            UC_LOG_I("MCP23017: pins {:#06x} -> {:#06x} (A {:#04x} B {:#04x})",
                     pins_,
                     now,
                     now & 0xFFU,
                     now >> 8U);
        } else {
            UC_LOG_I("MCP23017: pins {:#06x} (all inputs, pull-ups on)", now);
        }
        pins_  = now;
        known_ = true;
    }

private:
    Expander& expander_;
};

// -- the three-digit 7-segment display on the PCA9956B --------------------------------------

/// The glyphs, the board's wiring and the LEDOUT arithmetic are the library's
/// (kvasir_devices SegmentDisplay.hpp, I2C/Adapters/SegmentBackends.hpp), shared with jbc_solder_station_fw and water_mix, whose
/// hand-written byte tables it static_asserts against.
namespace SevenSegment = Kvasir::SegmentDisplay;
using SegDigitsValue   = SevenSegment::Digits<3>;

/// The display: HW::SegmentCurrent a segment against the board's 2.2 k at HW::SegmentPwm (dimmed
/// for this bench's supply, HWConfig.hpp), and the digits handed over every frame -- LEDOUT goes
/// out only when the number on the glass changed.
using SevenSegDisplay = Kvasir::I2C::Pca9956bDisplay<SevenSeg>;

/// How long after each bring-up the latched LED errors are cleared. The part comes up with
/// every channel in PWM mode and IREF at zero, which is an output that is on and passing no
/// current -- an open circuit as far as the detector is concerned -- so ERROR is set before the
/// firmware has said anything at all. One CLRERR once the outputs are real makes the flag mean
/// an actual open or shorted segment from then on.
constexpr auto clearErrorsAfter = std::chrono::milliseconds{500};

// -- the Vibra Sense 2: a vibration, fifty samples a second ---------------------------------

/// One sample of a piezo film says little, so every sample passes through here -- the device's
/// fresh() hands them out one at a time -- and is kept as the lowest and highest code over
/// three spans: since the last readings line (Views.hpp), since the LCD's last update
/// (LcdPage), and each frame of the black panel, whose swings are the trace drawNew shows.
class VibraWatch {
public:
    struct Swing {
        std::uint16_t low{0xFFFF};
        std::uint16_t high{0};

        constexpr void add(std::uint16_t code) {
            low  = std::min(low, code);
            high = std::max(high, code);
        }

        [[nodiscard]] constexpr bool empty() const { return high < low; }

        [[nodiscard]] constexpr std::uint16_t span() const {
            return empty() ? std::uint16_t{0} : static_cast<std::uint16_t>(high - low);
        }
    };

    static constexpr std::size_t columns = 128;

    explicit VibraWatch(Vibra& dev) : dev_{dev} {}

    void turn() {
        if(!dev_.fresh()) { return; }
        auto const code = dev_.latest().code;
        log_.add(code);
        page_.add(code);
        frame_.add(code);
    }

    Swing takeLogSwing() { return std::exchange(log_, Swing{}); }

    Swing takePageSwing() { return std::exchange(page_, Swing{}); }

    /// Close this frame's swing into the trace.
    void closeFrame() {
        trace_[head_] = std::exchange(frame_, Swing{}).span();
        head_         = (head_ + 1) % columns;
    }

    /// Column i of the trace, 0 the oldest frame.
    [[nodiscard]] std::uint16_t column(std::size_t i) const {
        return trace_[(head_ + i) % columns];
    }

private:
    Vibra&                             dev_;
    Swing                              log_{};
    Swing                              page_{};
    Swing                              frame_{};
    std::array<std::uint16_t, columns> trace_{};
    std::size_t                        head_{};
};

/// A DHT20 whose status lacks the calibration bits at bring-up gets the vendor's register
/// restore, once per bring-up: chips/Dht20.hpp says why that is the application's call and not
/// the description's. A part that is brought up again (parked, then back) is looked at again.
class Dht20Watch {
public:
    void turn(Dht20& d) {
        if(!d.answering()) { return; }
        if(d.broughtUp(lookedAt_)) {
            if(!d.state().calibrated()) {
                UC_LOG_W(
                  "CH{} DHT20: status {:#04x} lacks the calibration bits, restoring 0x1B, 0x1C, "
                  "0x1E",
                  channelOf<Dht20>,
                  d.state().status);
                ticket_  = d.request<Chips::Dht20::Restore>();
                waiting_ = true;
            }
        }
        if(!waiting_) { return; }
        auto const how = d.answer<Chips::Dht20::Restore>(ticket_);
        if(how == Kvasir::Engine::Answer::pending) { return; }
        waiting_ = false;
        if(how == Kvasir::Engine::Answer::ok) {
            UC_LOG_I("CH{} DHT20: restore done, status {:#04x}{}",
                     channelOf<Dht20>,
                     d.latest<Chips::Dht20::Restore>().status,
                     std::string_view{d.latest<Chips::Dht20::Restore>().calibrated()
                                        ? ""
                                        : " -- STILL NOT CALIBRATED"});
        } else {
            UC_LOG_W("CH{} DHT20: restore {}, looked at again at the next bring-up",
                     channelOf<Dht20>,
                     how);
        }
    }

private:
    std::uint16_t          lookedAt_{};   ///< the bring-up whose calibration was looked at
    Kvasir::Engine::Ticket ticket_{};
    bool                   waiting_{};
};

// -- the SAM-M8Q: UBX frames out of a byte stream --------------------------------------------

/// The receiver is not a register chip: its Stream group hands out whatever bytes the DDC port
/// had waiting, a chunk at a time (chips/SamM8q.hpp), and a UBX frame can straddle any number of
/// chunks. Every chunk goes through the framer here -- the device's fresh() hands them out one at
/// a time, and a run completes at most one per loop turn, so calling this after every
/// bus.turn() sees each -- which keeps the last UBX-NAV-PVT and when it arrived, and counts
/// the rest: frames, bad checksums and oversize frames (the framer's own), and the ACK-ACK and
/// ACK-NAK the bring-up's three CFG messages are answered with. A NAK there is the description's
/// VERIFY on the CFG-PRT bitfields coming true.
class GnssWatch {
public:
    using NavPvt = Kvasir::Gnss::Ublox::NavPvt;

    /// A NAV-PVT older than this is not "now" any more: the receiver sends one a second.
    static constexpr auto stale = std::chrono::seconds{2};

    explicit GnssWatch(Gnss& dev) : dev_{dev} {}

    void turn(Clock::time_point now) {
        if(!dev_.fresh()) { return; }
        auto const badBefore = ubx_.bad();
        ubx_.feed(dev_.latest().data(), [&](Kvasir::Gnss::UbxMessage const& m) {
            if(m.is(Kvasir::Gnss::Ublox::navPvtClass, Kvasir::Gnss::Ublox::navPvtId)) {
                pvt_   = Kvasir::Gnss::Ublox::decodeNavPvt(m.payload);
                pvtAt_ = now;
                ++navPvts_;
            } else if(m.is(ackClass, ackAck)) {
                ++acks_;
            } else if(m.is(ackClass, ackNak)) {
                ++naks_;
                UC_LOG_W("SAM-M8Q: ACK-NAK for class {:#04x} id {:#04x}",
                         m.payload.empty() ? 0U : static_cast<unsigned>(m.payload[0]),
                         m.payload.size() < 2 ? 0U : static_cast<unsigned>(m.payload[1]));
            }
        });
        // When, and what the chunk looked like: the counters in the 30 s line do not say whether
        // a frame was lost to a scan, a recovery or the receiver itself.
        if(ubx_.bad() != badBefore) {
            auto const& c = dev_.latest();
            UC_LOG_W(
              "SAM-M8Q: frame lost (#{}: {} bad checksum, {} oversize, {} abandoned) in a "
              "chunk of {} byte(s), {} had been waiting; device errors {}",
              ubx_.bad(),
              ubx_.badChecksum,
              ubx_.oversize,
              ubx_.abandoned,
              c.length,
              c.available,
              dev_.errors());
            // The bytes, beside the last chunk that held a good frame: what is wrong with them
            // (a bit, a byte missing, a byte twice) says where they went wrong. Eight to a line.
            dump_("lost", c.data());
            dump_("good", std::span<std::byte const>{lastGood_}.first(lastGoodLength_));
        } else if(dev_.latest().length >= 8) {
            auto const d    = dev_.latest().data();
            lastGoodLength_ = d.size();
            for(std::size_t i = 0; i < d.size(); ++i) { lastGood_[i] = d[i]; }
        }
    }

    static void dump_([[maybe_unused]] std::string_view what,
                      std::span<std::byte const>        bytes) {
        for(std::size_t i = 0; i < bytes.size(); i += 8) {
            [[maybe_unused]] auto const b = [&](std::size_t k) {
                return i + k < bytes.size() ? static_cast<unsigned>(bytes[i + k]) : 0U;
            };
            UC_LOG_W("SAM-M8Q {} +{}: {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x}",
                     what,
                     i,
                     b(0),
                     b(1),
                     b(2),
                     b(3),
                     b(4),
                     b(5),
                     b(6),
                     b(7));
        }
    }

    [[nodiscard]] bool hasPvt() const { return navPvts_ != 0; }

    [[nodiscard]] Kvasir::Gnss::Ubx<> const& ubx() const { return ubx_; }

    [[nodiscard]] NavPvt const& pvt() const { return pvt_; }

    [[nodiscard]] std::uint32_t navPvts() const { return navPvts_; }

    [[nodiscard]] std::uint32_t acks() const { return acks_; }

    [[nodiscard]] std::uint32_t naks() const { return naks_; }

    /// The last NAV-PVT carries a UTC date and time the receiver vouches for -- valid date, valid
    /// time, the leap seconds known -- and is recent enough to count forward from.
    [[nodiscard]] bool utcKnown(Clock::time_point now) const {
        return hasPvt() && now - pvtAt_ < stale && pvt_.validDate && pvt_.validTime
            && pvt_.fullyResolved && pvt_.second.count() <= 59;
    }

    /// UTC at `now`: the epoch of the last NAV-PVT, moved on by the time since it arrived. What
    /// the receiver took to put the frame out and the stream poll to fetch it is not in it (tens
    /// of milliseconds).
    [[nodiscard]] auto utc(Clock::time_point now) const {
        using Ms = std::chrono::milliseconds;
        return std::chrono::local_days{pvt_.date} + pvt_.hour + pvt_.minute + pvt_.second
             + std::chrono::duration_cast<Ms>(pvt_.nano)
             + std::chrono::duration_cast<Ms>(now - pvtAt_);
    }

private:
    std::array<std::byte, 128> lastGood_{};
    std::size_t                lastGoodLength_{};

    Kvasir::Gnss::Ubx<> ubx_{};
    NavPvt              pvt_{};
    Clock::time_point   pvtAt_;
    std::uint32_t       navPvts_{};
    std::uint32_t       acks_{};
    std::uint32_t       naks_{};

    // UBX-ACK-ACK and UBX-ACK-NAK (protocol spec 32.5.1).
    static constexpr std::uint8_t ackClass = 0x05;
    static constexpr std::uint8_t ackNak   = 0x00;
    static constexpr std::uint8_t ackAck   = 0x01;

    Gnss& dev_;
};

// -- the RV-8803, set from the GNSS ------------------------------------------------------------

/// Sets the clock from the receiver's UTC when the clock does not have the time: its V2F says
/// the time was lost (a power-on without a backup supply), or it reads more than a second away
/// from the receiver. At most once per bring-up of the clock -- a part that lost its supply comes
/// back through a bring-up and is looked at again -- so a clock that will not take the time is
/// not set in a loop.
///
/// SetTime writes whole seconds and the part's second starts counting when the write completes
/// (Rv8803.hpp), so the write goes out in the first Window of a UTC second: the clock is then
/// behind by that, plus the frame's age that utc() cannot see, plus the bus -- tens of
/// milliseconds, well inside the second the comparison allows. The comparison is made on every
/// clock sample, when one has just been read, and kept as `drift` for the log.
class RtcSync {
public:
    using RtcChip = Chips::Rv8803<>;

    static constexpr auto tolerance = std::chrono::seconds{1};
    static constexpr auto window    = std::chrono::milliseconds{20};
    /// The clock is read once a second: three reads and not one good sample.
    static constexpr auto noSampleAfter = std::chrono::seconds{3};

    void turn(Rtc&              rtc,
              GnssWatch const&  gnss,
              Clock::time_point now) {
        if(rtc.broughtUp(bringUp_)) {
            setThisBringUp_ = false;
            compared_       = false;
            upSince_        = now;
        }
        // Taken every turn, so a sample is compared only in the turn it arrived, never one that
        // waited for the receiver's time and is up to a second old by then.
        bool const sample = rtc.fresh(seen_);
        if(!rtc.answering() || !gnss.utcKnown(now)) { return; }
        auto const utc = gnss.utc(now);

        if(sample) {
            drift_
              = std::chrono::duration_cast<std::chrono::milliseconds>(utc - rtc.latest().local());
            compared_ = true;
        }
        if(setThisBringUp_) { return; }

        // Before the first sample of this bring-up only V2F from the bring-up can say the time
        // is gone; a part whose registers are undefined may never give a sample at all.
        // And a part can hold registers that are no time -- an hour of 0x3E, a weekday of 0x7E --
        // with V2F clear: seen 2026-09-19, after a day of stray traffic on the bus and with the
        // board's backup supply keeping what that left. Every sample is then rejected and no flag
        // says why, so a clock that has answered for NoSampleAfter without one good sample has
        // lost its time as well.
        bool const silent = !rtc.valid() && now - upSince_ > noSampleAfter;
        bool const lost   = rtc.valid() ? !rtc.latest().valid : (rtc.state().timeLost || silent);
        bool const off    = rtc.valid() && compared_ && (drift_ > tolerance || drift_ < -tolerance);
        if(!lost && !off) { return; }

        auto const whole = std::chrono::floor<std::chrono::seconds>(utc);
        if(utc - whole >= window) { return; }
        auto const day = std::chrono::floor<std::chrono::days>(whole);
        auto const t
          = RtcChip::Time::at(day, std::chrono::duration_cast<RtcChip::Centiseconds>(whole - day));
        static_cast<void>(rtc.set<RtcChip::SetTime>(t));
        setThisBringUp_ = true;
        compared_       = false;
        ++sets_;

        [[maybe_unused]] auto const hms = t.hms();
        if(lost) {
            UC_LOG_W(
              "RV-8803: time not valid -- set from GNSS to {}-{:02}-{:02} {:02}:{:02}:{:02} "
              "UTC ({} satellites, time accuracy {})",
              static_cast<int>(t.date.year()),
              static_cast<unsigned>(t.date.month()),
              static_cast<unsigned>(t.date.day()),
              hms.hours().count(),
              hms.minutes().count(),
              hms.seconds().count(),
              gnss.pvt().numSv,
              gnss.pvt().tAcc);
        } else {
            UC_LOG_W(
              "RV-8803: {} off the GNSS -- set to {}-{:02}-{:02} {:02}:{:02}:{:02} UTC ({} "
              "satellites, time accuracy {})",
              drift_,
              static_cast<int>(t.date.year()),
              static_cast<unsigned>(t.date.month()),
              static_cast<unsigned>(t.date.day()),
              hms.hours().count(),
              hms.minutes().count(),
              hms.seconds().count(),
              gnss.pvt().numSv,
              gnss.pvt().tAcc);
        }
    }

    /// The receiver's UTC less the clock's time at the last clock sample, while one has been
    /// compared since the clock was last set or brought up.
    [[nodiscard]] bool compared() const { return compared_; }

    [[nodiscard]] std::chrono::milliseconds drift() const { return drift_; }

    /// SetTime writes since power-up.
    [[nodiscard]] std::uint32_t sets() const { return sets_; }

private:
    std::chrono::milliseconds drift_{};
    std::uint32_t             sets_{};
    std::uint16_t             bringUp_{};
    Clock::time_point         upSince_;
    std::uint32_t             seen_{};
    bool                      setThisBringUp_{};
    bool                      compared_{};
};

// -- the soil moisture sensor: its configuration is in the part's flash -----------------------

/// The CY8CMBR3102 keeps its configuration in its own flash, not in RAM: what the part holds
/// survives a power cycle, and every save spends one of the flash's write cycles. So the
/// description never writes it by itself (chips/Cy8cmbr3102.hpp): the bring-up reads the stored
/// CRC and state().configured says whether the part already holds the configuration this
/// firmware wants. When it does not -- a new board, with SparkFun's factory setup -- this
/// provisions it: a warning, and Provision once per power-up of the firmware at most. Once the
/// write has gone out, Stored is read back to see whether the save took. A part that still
/// disagrees after that (a refused save as lastError, a CRC the part computes differently as
/// crcMismatch) is reported, not written again: the CRC algorithm is checked against its
/// published check value only, not yet on a real part.
class SoilWatch {
public:
    void turn(Soil& d) {
        checkSave_(d);
        if(!d.answering() || !d.broughtUp(lookedAt_)) { return; }
        auto const& st = d.state();
        if(st.lastError != Soil::Chip::CommandError::none) {
            UC_LOG_W("CH{} CY8CMBR3102: the last command came to {}",
                     channelOf<Soil>,
                     st.lastError);
        }
        if(st.configured) {
            UC_LOG_I("CH{} CY8CMBR3102: holds this firmware's configuration (CRC {:#06x})",
                     channelOf<Soil>,
                     st.storedCrc);
            return;
        }
        if(provisioned_) {
            UC_LOG_E(
              "CH{} CY8CMBR3102: still holds CRC {:#06x}, not {:#06x}, after provisioning -- "
              "not written again before the next power-up",
              channelOf<Soil>,
              st.storedCrc,
              Soil::Chip::configCrc);
            return;
        }
        UC_LOG_W(
          "CH{} CY8CMBR3102: holds CRC {:#06x}{}, not this firmware's {:#06x} -- writing the "
          "configuration to its flash, once",
          channelOf<Soil>,
          st.storedCrc,
          std::string_view{st.factoryDefaults ? " (factory defaults)" : ""},
          Soil::Chip::configCrc);
        static_cast<void>(d.set<Soil::Chip::Provision>(0));
        provisioned_ = true;
    }

    [[nodiscard]] bool provisioned() const { return provisioned_; }

    /// Stored said the configuration is on the part since the provisioning.
    [[nodiscard]] bool saveConfirmed() const { return saveConfirmed_; }

private:
    /// After the Provision write: ask for Stored once, and report what it says.
    void checkSave_(Soil& d) {
        if(!provisioned_ || d.writes<Soil::Chip::Provision>() == 0) { return; }
        if(!storedAsked_) {
            stored_      = d.request<Soil::Chip::Stored>();
            storedAsked_ = true;
            return;
        }
        if(storedLogged_
           || d.answer<Soil::Chip::Stored>(stored_) == Kvasir::Engine::Answer::pending)
        {
            return;
        }
        storedLogged_ = true;
        auto const& s = d.latest<Soil::Chip::Stored>();
        if(d.answer<Soil::Chip::Stored>(stored_) == Kvasir::Engine::Answer::ok && s.configured) {
            saveConfirmed_ = true;
            UC_LOG_I("CH{} CY8CMBR3102: the configuration is saved (CRC {:#06x})",
                     channelOf<Soil>,
                     s.storedCrc);
        } else {
            UC_LOG_E("CH{} CY8CMBR3102: the save did not take: CRC {:#06x}, CTRL_CMD_ERR {}",
                     channelOf<Soil>,
                     s.storedCrc,
                     s.lastError);
        }
    }

    std::uint16_t          lookedAt_{};
    bool                   provisioned_{};   ///< Provision was sent since power-up
    bool                   storedAsked_{};
    bool                   storedLogged_{};
    bool                   saveConfirmed_{};
    Kvasir::Engine::Ticket stored_{};
};

// -- the NAU7802: what its calibration came to ------------------------------------------------

/// Every bring-up of the NAU7802 ends in an internal offset calibration (chips/Nau7802.hpp).
/// What it came to -- OCAL and GCAL of both channels -- is read once afterwards and logged, so a
/// drifting offset shows from boot to boot. Nothing restores it: an internal calibration is the
/// part's own and is made again at every bring-up; a system calibration against a known load
/// would be worth keeping, and there is no load cell on this bench yet.
class ScaleWatch {
public:
    using Calibration = HW::Nau7802::Calibration;

    void turn(Scale& d) {
        if(!d.answering()) { return; }
        if(d.broughtUp(lookedAt_)) {
            ticket_  = d.request<Calibration>();
            waiting_ = true;
        }
        if(!waiting_) { return; }
        auto const how = d.answer<Calibration>(ticket_);
        if(how == Kvasir::Engine::Answer::pending) { return; }
        waiting_ = false;
        if(how != Kvasir::Engine::Answer::ok) {
            UC_LOG_W("CH{} NAU7802: calibration read {}", channelOf<Scale>, how);
            return;
        }
        [[maybe_unused]] auto const& c = d.latest<Calibration>();
        UC_LOG_I(
          "CH{} NAU7802: revision {:#04x}, calibration {}{}; OCAL/GCAL channel 1 {} / "
          "{:#010x}, channel 2 {} / {:#010x}",
          channelOf<Scale>,
          d.state().revision,
          std::string_view{c.calibrating ? "still running" : "done"},
          std::string_view{c.calError ? ", CAL_ERR" : ""},
          c.channels[0].offset,
          c.channels[0].gain,
          c.channels[1].offset,
          c.channels[1].gain);
    }

private:
    std::uint16_t          lookedAt_{};
    Kvasir::Engine::Ticket ticket_{};
    bool                   waiting_{};
};
