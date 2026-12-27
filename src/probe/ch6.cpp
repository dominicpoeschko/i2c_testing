// The TLV493D on channel 6 through the real Device engine, with a chosen set of its neighbours
// (bench of 2026-09-19: the raw probe next door, tlv493d.cpp, never loses the part -- alone, with
// its neighbours read, with the switch going back and forth -- and the bench firmware loses it
// 0.4 s after every boot). Same target as the raw probe, so dominic's log printer stays:
//
//     cmake -DTLVPROBE_ENGINE=<set> build && kvasir_bench.py flash i2c_testing/build tlvprobe_sanitize
//
// <set>: 0 the raw probe; 1 the TLV493D alone; 2 all of channel 6; 3 + LSM6DSO; 4 + IIS2DULPX;
// 5 + AS5600; 6 + MPR121; 7 + INA237; 8 all of channel 6 and ResetCh6; 9 the whole bench Bus;
// 10 channel 6 and the parts in front of the switch; 11..15 channel 6 and channel 0..4; 16 and
// channel 5; 17 and channel 7; 18..23 channel 6 and one part in front of the switch (MCP23017,
// BH1750, 64x48 OLED, CAT24C512, RV-8803, SAM-M8Q); 24 channel 6 and the SAM-M8Q behind a gate
// of channel 2. The drivers' own bring-ups and periods, nothing else on
// the Bus. `CH6|` lines: every 2 s the TLV493D's link and sample count and i2c1's fault
// counters, every 10 s one health line per part.
#include "ApplicationConfig.hpp"
//
#include "Parts.hpp"
#include "WireTap.hpp"

#include <kvasir/StartUp/StartUp.hpp>

// i2c1 on the Feather (wiretap/README.md)
using BenchTap = WireTap::TapOn<HW::Pin::sda, HW::Pin::scl>;

#include <array>
#include <atomic>
#include <chrono>
#include <cmake_git_version/version.hpp>
#include <cstddef>
#include <cstdint>
#include <kvasir/Register/Register.hpp>
#include <peripherals/PADS_BANK0.hpp>
#include <peripherals/SIO.hpp>
#include <span>
#include <string_view>
#include <type_traits>

namespace {
// PADS_BANK0 GPIOn picked by number at run time, and SIO GPIO_IN: the generated registers through the register layer
template<unsigned N>
using PadOf  = typename Kvasir::Peripheral::PADS_BANK0::Registers<>::template GPIO<N>::PAD;
using Pads   = Kvasir::Register::Array<PadOf, 48>;
using PadReg = PadOf<0>;   // the fields, the same in every pad

// The drive strength (0..3 = 2/4/8/12 mA) and the slew rate of one of the I2C pads, the rest of the pad as it is
template<unsigned Gpio>
[[maybe_unused]] void setPadDrive(unsigned drive) {
    using Drive = typename decltype(PadReg::drive)::DataType;
    apply(write(PadOf<Gpio>::drive, static_cast<Drive>(drive)));
}

template<unsigned Gpio>
void setPadDrive(unsigned drive,
                 unsigned fast) {
    using Drive = typename decltype(PadReg::drive)::DataType;
    apply(write(PadOf<Gpio>::drive, static_cast<Drive>(drive)), write(PadOf<Gpio>::slewfast, fast));
}

[[maybe_unused]] std::uint32_t gpioIn() {
    return Kvasir::Register::readWhole(Kvasir::Peripheral::SIO::Registers<>::GPIO_IN::FULLREGISTER);
}

#if TLVPROBE_ENGINE == 1
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux, Tlv493d>;
constexpr std::string_view Set = "the TLV493D alone";
#elif TLVPROBE_ENGINE == 2
using Ch6 = Kvasir::I2C::Bus<I2c1, Clock, Mux, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237>;
constexpr std::string_view Set = "all of channel 6";
#elif TLVPROBE_ENGINE == 3
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux, Lsm6dso, Tlv493d>;
constexpr std::string_view Set = "the TLV493D and the LSM6DSO";
#elif TLVPROBE_ENGINE == 4
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux, Iis2dulpx, Tlv493d>;
constexpr std::string_view Set = "the TLV493D and the IIS2DULPX";
#elif TLVPROBE_ENGINE == 5
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux, As5600, Tlv493d>;
constexpr std::string_view Set = "the TLV493D and the AS5600";
#elif TLVPROBE_ENGINE == 6
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux, Tlv493d, Mpr121>;
constexpr std::string_view Set = "the TLV493D and the MPR121";
#elif TLVPROBE_ENGINE == 7
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux, Tlv493d, Ina237>;
constexpr std::string_view Set = "the TLV493D and the INA237";
#elif TLVPROBE_ENGINE == 8
using Ch6 = Kvasir::I2C::
  Bus<I2c1, Clock, Mux, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237, ResetCh6>;
constexpr std::string_view Set = "all of channel 6 and the general call description";
#elif TLVPROBE_ENGINE == 9
using Ch6                      = Sensors;
constexpr std::string_view Set = "the bench firmware's whole Bus, without its main()";
#elif TLVPROBE_ENGINE == 10
using Ch6                      = Kvasir::I2C::Bus<I2c1,
                                                  Clock,
                                                  Mux,
                                                  Expander,
                                                  Bh1750,
                                                  OledSmall,
                                                  Eeprom,
                                                  Rtc,
                                                  Gnss,
                                                  Lsm6dso,
                                                  Iis2dulpx,
                                                  As5600,
                                                  Tlv493d,
                                                  Mpr121,
                                                  Ina237>;
constexpr std::string_view Set = "all of channel 6 and the parts in front of the switch";
#elif TLVPROBE_ENGINE == 11
using Ch6                      = Kvasir::I2C::Bus<I2c1,
                                                  Clock,
                                                  Mux,
                                                  Veml6030,
                                                  Tsl2591,
                                                  Apds9960,
                                                  Ltr507,
                                                  Ltr390,
                                                  Htu21d,
                                                  Lsm6dso,
                                                  Iis2dulpx,
                                                  As5600,
                                                  Tlv493d,
                                                  Mpr121,
                                                  Ina237>;
constexpr std::string_view Set = "all of channel 6 and channel 0";
#elif TLVPROBE_ENGINE == 12
using Ch6                      = Kvasir::I2C::Bus<I2c1,
                                                  Clock,
                                                  Mux,
                                                  As7341,
                                                  Vl53l1x,
                                                  Opt4048,
                                                  Tmp119,
                                                  Ina3221,
                                                  OledBlack,
                                                  Lsm6dso,
                                                  Iis2dulpx,
                                                  As5600,
                                                  Tlv493d,
                                                  Mpr121,
                                                  Ina237>;
constexpr std::string_view Set = "all of channel 6 and channel 1";
#elif TLVPROBE_ENGINE == 13
using Ch6                      = Kvasir::I2C::Bus<I2c1,
                                                  Clock,
                                                  Mux,
                                                  Sht41,
                                                  Shtc3,
                                                  Aht20,
                                                  Dps310,
                                                  Mcp9808,
                                                  Tmp117,
                                                  Lsm6dso,
                                                  Iis2dulpx,
                                                  As5600,
                                                  Tlv493d,
                                                  Mpr121,
                                                  Ina237>;
constexpr std::string_view Set = "all of channel 6 and channel 2 (no LCD)";
#elif TLVPROBE_ENGINE == 14
using Ch6                      = Kvasir::I2C::Bus<I2c1,
                                                  Clock,
                                                  Mux,
                                                  Mcp47a1,
                                                  Ads1115,
                                                  Mcp4018,
                                                  Ina219,
                                                  Slider,
                                                  Sht45,
                                                  Mpu6050,
                                                  Lsm6dso,
                                                  Iis2dulpx,
                                                  As5600,
                                                  Tlv493d,
                                                  Mpr121,
                                                  Ina237>;
constexpr std::string_view Set = "all of channel 6 and channel 3";
#elif TLVPROBE_ENGINE == 15
using Ch6                      = Kvasir::I2C::Bus<I2c1,
                                                  Clock,
                                                  Mux,
                                                  Ads1015,
                                                  Ina228,
                                                  Rotary,
                                                  Ds3502,
                                                  Vibra,
                                                  Lsm6dso,
                                                  Iis2dulpx,
                                                  As5600,
                                                  Tlv493d,
                                                  Mpr121,
                                                  Ina237>;
constexpr std::string_view Set = "all of channel 6 and channel 4";
#elif TLVPROBE_ENGINE == 16
using Ch6                      = Kvasir::I2C::Bus<I2c1,
                                                  Clock,
                                                  Mux,
                                                  Ads1219,
                                                  Sht31,
                                                  OledBig,
                                                  Soil,
                                                  Dht20,
                                                  Lsm6dso,
                                                  Iis2dulpx,
                                                  As5600,
                                                  Tlv493d,
                                                  Mpr121,
                                                  Ina237>;
constexpr std::string_view Set = "all of channel 6 and channel 5 (no NAU7802)";
#elif TLVPROBE_ENGINE == 17
using Ch6                      = Kvasir::I2C::Bus<I2c1,
                                                  Clock,
                                                  Mux,
                                                  Lsm303Accel,
                                                  Lsm303Mag,
                                                  Tmag5273,
                                                  OledWide,
                                                  SevenSeg,
                                                  Lsm6dso,
                                                  Iis2dulpx,
                                                  As5600,
                                                  Tlv493d,
                                                  Mpr121,
                                                  Ina237>;
constexpr std::string_view Set = "all of channel 6 and channel 7 (no LCD)";
#elif TLVPROBE_ENGINE == 18
using Ch6 = Kvasir::I2C::
  Bus<I2c1, Clock, Mux, Expander, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237>;
constexpr std::string_view Set = "all of channel 6 and the MCP23017 in front of the switch";
#elif TLVPROBE_ENGINE == 19
using Ch6
  = Kvasir::I2C::Bus<I2c1, Clock, Mux, Bh1750, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237>;
constexpr std::string_view Set = "all of channel 6 and the BH1750 in front of the switch";
#elif TLVPROBE_ENGINE == 20
using Ch6 = Kvasir::I2C::
  Bus<I2c1, Clock, Mux, OledSmall, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237>;
constexpr std::string_view Set = "all of channel 6 and the 64x48 OLED in front of the switch";
#elif TLVPROBE_ENGINE == 21
using Ch6
  = Kvasir::I2C::Bus<I2c1, Clock, Mux, Eeprom, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237>;
constexpr std::string_view Set = "all of channel 6 and the CAT24C512 in front of the switch";
#elif TLVPROBE_ENGINE == 22
using Ch6
  = Kvasir::I2C::Bus<I2c1, Clock, Mux, Rtc, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237>;
constexpr std::string_view Set = "all of channel 6 and the RV-8803 in front of the switch";
#elif TLVPROBE_ENGINE == 23
using Ch6
  = Kvasir::I2C::Bus<I2c1, Clock, Mux, Gnss, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237>;
constexpr std::string_view Set = "all of channel 6 and the SAM-M8Q in front of the switch";
#elif TLVPROBE_ENGINE == 24
// The SAM-M8Q where it is, in front of the switch, but described as a part of channel 2: its
// gate then has channel 2 open, and channel 6 cut off, whenever it talks.
using GnssNotOn6 = OnChannel<Chips::SamM8q<>, 2>;
using Ch6        = Kvasir::I2C::
  Bus<I2c1, Clock, Mux, GnssNotOn6, Lsm6dso, Iis2dulpx, As5600, Tlv493d, Mpr121, Ina237>;
constexpr std::string_view Set
  = "all of channel 6 and the SAM-M8Q, talked to only while channel 2 is the open one";
#elif TLVPROBE_ENGINE == 44
// The RV-8803's registers 0x10..0x1F (time, alarm, timer, extension, flags, control).
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux>;
constexpr std::string_view Set = "nothing: a register dump";
    #define PROBE_NO_TLV        1
    #define PROBE_DUMP_ADDRESS  0x32
    #define PROBE_DUMP_REGISTER 0x10
#elif TLVPROBE_ENGINE == 42
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux>;
constexpr std::string_view Set = "nothing: the TLV493D is left at 0x1F";
    #define PROBE_NO_TLV    1
    #define PROBE_TLV_TO_1F 1
#elif TLVPROBE_ENGINE == 41
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux>;
constexpr std::string_view Set = "nothing: the pull-up meter";
    #define PROBE_NO_TLV       1
    #define PROBE_PULLUP_METER 1
#elif TLVPROBE_ENGINE == 40
// The NAU7802 (0x2A, channel 5) by hand: rawProbe().
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux>;
constexpr std::string_view Set = "nothing: a raw probe";
    #define PROBE_NO_TLV        1
    #define PROBE_RAW_ADDRESS   0x2A
    #define PROBE_RAW_CHANNEL   5
    #define PROBE_RAW_REGISTER  0x1F   // the revision register (data sheet 11.15.3)
    #define PROBE_RAW_TAP_FIRST 1
    #define PROBE_RAW_REALIGN   1
#elif TLVPROBE_ENGINE == 43
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux>;
constexpr std::string_view Set = "nothing: a raw probe, the soil sensor asleep";
    #define PROBE_NO_TLV         1
    #define PROBE_RAW_ADDRESS    0x2A
    #define PROBE_RAW_CHANNEL    5
    #define PROBE_RAW_REGISTER   0x1F
    #define PROBE_RAW_SLEEP_SOIL 1
#elif TLVPROBE_ENGINE >= 100
// The SAM-M8Q and a chosen set of its channel-0 neighbours: TLVPROBE_ENGINE = 100 + a mask, bit n
// the n-th of VEML6030, TSL2591, APDS-9960, LTR-507ALS, LTR390, HTU21D, MCP23017, BH1750, 64x48
// OLED, CAT24C512, RV-8803 (2147 is all eleven; 100 the receiver alone, as 30). Written for the
// stuck SDA behind the first write to the receiver in every boot (doc/hwtest-findings.md).
namespace Pick {
    template<typename... Ts>
    struct Pack {};
    template<typename A, typename B>
    struct Cat;

    template<typename... As, typename... Bs>
    struct Cat<Pack<As...>, Pack<Bs...>> {
        using type = Pack<As..., Bs...>;
    };

    template<unsigned Bit, typename T>
    using Opt = std::conditional_t<(((TLVPROBE_ENGINE - 100U) >> Bit) & 1U) != 0, Pack<T>, Pack<>>;

    template<typename... Ps>
    struct Join {
        using type = Pack<>;
    };

    template<typename P, typename... Ps>
    struct Join<P, Ps...> {
        using type = typename Cat<P, typename Join<Ps...>::type>::type;
    };
    template<typename P>
    struct ToBus;

    template<typename... Ds>
    struct ToBus<Pack<Ds...>> {
        using type = Kvasir::I2C::Bus<I2c1, Clock, Mux, Ds..., Gnss>;
    };

    using Chosen = Join<Opt<0, Veml6030>,
                        Opt<1, Tsl2591>,
                        Opt<2, Apds9960>,
                        Opt<3, Ltr507>,
                        Opt<4, Ltr390>,
                        Opt<5, Htu21d>,
                        Opt<6, Expander>,
                        Opt<7, Bh1750>,
                        Opt<8, OledSmall>,
                        Opt<9, Eeprom>,
                        Opt<10, Rtc>>::type;
}   // namespace Pick

using Ch6                      = Pick::ToBus<Pick::Chosen>::type;
constexpr std::string_view Set = "the SAM-M8Q and the channel-0 neighbours of the mask";
    #define PROBE_NO_TLV 1
#elif TLVPROBE_ENGINE == 31
// The SAM-M8Q's writes by hand: which of them leaves SDA held (ubloxWrites()).
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux>;
constexpr std::string_view Set = "nothing: the SAM-M8Q's configuration frames by hand";
    #define PROBE_NO_TLV       1
    #define PROBE_UBLOX_WRITES 1
#elif TLVPROBE_ENGINE == 32
// The receiver's READ side against its neighbours: UBX-MON-VER polled once a second. Its reply is
// text -- "FWVER=SPG ...", "GPS;GLO;GAL;BDS", "SBAS;IMES;QZSS" -- so full of 'S' 0x53 (the
// TSL2591, read), 'Q' 0x51 (its second address, read) and 's' 0x73 (the APDS-9960, read).
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux, Gnss>;
constexpr std::string_view Set = "the SAM-M8Q alone, UBX-MON-VER polled every second";
    #define PROBE_NO_TLV      1
    #define PROBE_GNSS_MONVER 1
#elif TLVPROBE_ENGINE == 30
using Ch6                      = Kvasir::I2C::Bus<I2c1, Clock, Mux, Gnss>;
constexpr std::string_view Set = "the SAM-M8Q alone (and the switch)";
    #define PROBE_NO_TLV         1
    #define PROBE_TAP_GNSS_CHUNK 3
#else
    #error "TLVPROBE_ENGINE is 1..24 or 30 here (0 builds tlv493d.cpp)"
#endif

/// One request, waited for -- only for the known state below, before the Bus exists.
I2c1::Result transfer(std::uint8_t               address,
                      std::span<std::byte const> tx,
                      std::span<std::byte>       rx) {
    static std::atomic<bool>         done;
    static std::atomic<I2c1::Result> result;
    done.store(false, std::memory_order_relaxed);
    I2c1::Request req{};
    req.address     = address;
    req.sendData    = tx;
    req.receiveData = rx;
    req.callback    = [](I2c1::Result r) {
        result.store(r, std::memory_order_relaxed);
        done.store(true, std::memory_order_release);
    };
    while(!I2c1::submit(req)) { I2c1::turn(); }
    while(!done.load(std::memory_order_acquire)) { I2c1::turn(); }
    return result.load(std::memory_order_relaxed);
}

std::string_view answer(std::uint8_t address) {
    std::array<std::byte, 1> rx{};
    return transfer(address, {}, rx) == I2c1::Result::ok ? "answers" : "does not answer";
}

void wait(std::chrono::microseconds d) {
    auto const until = Clock::now() + d;
    while(Clock::now() < until) { I2c1::turn(); }
}

/// A flash does not cut the part's power, so a run starts from wherever the last one left it
/// (at 0x1F, or hung). Channel 6 open, a general call 0xFF (user manual 5.7.1: a reset, and with
/// SDA high the part comes back at 0x5E), its start-up time, and where it answers now.
void knownState() {
    std::array<std::byte, 1> const ch6{std::byte{1U << 6U}};
    std::array<std::byte, 1> const ones{std::byte{0xFF}};
    transfer(0x71, ch6, {});
    UC_LOG_I("CH6| before: 0x5e {}, 0x1f {}", answer(0x5E), answer(0x1F));
    transfer(0x00, ones, {});
    wait(Chips::Tlv493d::startupDelay);
    UC_LOG_I("CH6| after a general call 0xFF: 0x5e {}, 0x1f {}", answer(0x5E), answer(0x1F));
}

#ifdef PROBE_UBLOX_WRITES
/// UBX frames to the receiver on channel 0, one transaction each, and after each whether the
/// driver found SDA held (its idle check asks for a recovery, which frees it). Which frame, after
/// which, how long after.
void ubloxWrites() {
    namespace U                         = Kvasir::Gnss::Ublox;
    constexpr auto                 prt  = U::cfgPrtDdc(0x42, U::ProtoUbx, U::ProtoUbx);
    constexpr auto                 msg  = U::cfgMsg(U::NavPvtClass, U::NavPvtId, 1);
    constexpr auto                 rate = U::cfgRate(std::chrono::milliseconds{1000});
    std::array<std::byte, 1> const ch0{std::byte{1U << 0U}};
    transfer(0x71, ch0, {});
    auto const sendTo = [](std::uint8_t address, std::string_view what, auto const& frame) {
        auto const stuck = I2c1::Recovery::idleStuck();
        auto const r     = transfer(address, std::as_bytes(std::span{frame}), {});
        wait(std::chrono::milliseconds{40});
        bool const held = I2c1::Recovery::idleStuck() != stuck;
        // The line free again before the next frame, or that one is judged by this one's hold.
        auto quiet = I2c1::Recovery::idleStuck();
        for(int i = 0; i < 40; ++i) {
            wait(std::chrono::milliseconds{25});
            if(I2c1::Recovery::idleStuck() == quiet && I2c1::Recovery::sdaIsHigh()) { break; }
            quiet = I2c1::Recovery::idleStuck();
        }
        UC_LOG_I("UBW| {}: {}, SDA {} after it ({} recoveries to free it)",
                 what,
                 r == I2c1::Result::ok ? std::string_view{"sent"} : std::string_view{"FAILED"},
                 held ? std::string_view{"HELD"} : std::string_view{"free"},
                 I2c1::Recovery::idleStuck() - stuck);
    };
    auto const send = [&](std::string_view what, auto const& frame) { sendTo(0x42, what, frame); };
    auto const poll = [] {
        std::array<std::byte, 1> const reg{std::byte{0xFD}};
        std::array<std::byte, 2>       rx{};
        auto const                     stuck = I2c1::Recovery::idleStuck();
        auto const                     r     = transfer(0x42, reg, rx);
        wait(std::chrono::milliseconds{20});
        UC_LOG_I("UBW| read of 0xFD: {}, {} {} waiting, {} stuck SDA after it",
                 r == I2c1::Result::ok ? std::string_view{"ok"} : std::string_view{"FAILED"},
                 static_cast<unsigned>(rx[0]),
                 static_cast<unsigned>(rx[1]),
                 I2c1::Recovery::idleStuck() - stuck);
    };
    using std::chrono::milliseconds;
    // Which frames: by length, by last byte. CFG-MSG with three payload bytes is 11 long, with
    // eight (a rate per port, 32.10.18.3) 16; a poll of CFG-PRT for port 0 is 9, of MON-VER 8.
    constexpr auto msg8
      = Kvasir::Gnss::ubxFrame(0x06,
                               0x01,
                               std::array<std::uint8_t, 8>{0x01, 0x07, 1, 0, 0, 0, 0, 0});
    constexpr auto msg0    = U::cfgMsg(0x01, 0x03, 0);   // NAV-STATUS off: another checksum
    constexpr auto pollPrt = Kvasir::Gnss::ubxFrame(0x06, 0x00, std::array<std::uint8_t, 1>{0x00});
    constexpr auto pollVer = Kvasir::Gnss::ubxFrame(0x0A, 0x04, std::array<std::uint8_t, 0>{});
    constexpr auto pollMsg
      = Kvasir::Gnss::ubxFrame(0x06, 0x01, std::array<std::uint8_t, 2>{0x01, 0x07});
    // Not the length, not CFG-MSG: the frame that sticks ends in 0x13 0x51, and 0x51 is "0x28,
    // read" -- the TSL2591's second address on this channel. Bytes that are no UBX frame (the
    // receiver drops them), ending in a neighbour's address with the read bit, or not.
    static_cast<void>(prt);
    static_cast<void>(rate);
    static_cast<void>(msg);
    auto const raw = [&](std::string_view what, std::uint8_t a, std::uint8_t b, std::uint8_t c) {
        std::array<std::uint8_t, 3> const bytes{a, b, c};
        send(what, bytes);
    };
    raw("ff 13 51 (0x28 read, the TSL2591's second address)", 0xFF, 0x13, 0x51);
    raw("ff 12 51 (the same behind a byte ending in 0)", 0xFF, 0x12, 0x51);
    raw("ff 13 53 (0x29 read, the TSL2591)", 0xFF, 0x13, 0x53);
    raw("ff 13 50 (0x28 write)", 0xFF, 0x13, 0x50);
    raw("ff 13 73 (0x39 read, the APDS-9960)", 0xFF, 0x13, 0x73);
    raw("ff 13 47 (0x23 read, the BH1750)", 0xFF, 0x13, 0x47);
    raw("ff 13 41 (0x20 read, the MCP23017)", 0xFF, 0x13, 0x41);
    raw("ff 13 65 (0x32 read, the RV-8803)", 0xFF, 0x13, 0x65);
    raw("ff 13 55 (0x2a read, nobody here)", 0xFF, 0x13, 0x55);
    raw("ff 13 91 (0x48 read, the VEML6030)", 0xFF, 0x13, 0x91);
    raw("ff 13 75 (0x3a read, the LTR-507ALS)", 0xFF, 0x13, 0x75);
    raw("ff 13 a7 (0x53 read, the LTR390)", 0xFF, 0x13, 0xA7);
    raw("ff 13 81 (0x40 read, the HTU21D)", 0xFF, 0x13, 0x81);
    raw("ff 13 7b (0x3d read, the 64x48 OLED)", 0xFF, 0x13, 0x7B);
    raw("ff 13 a1 (0x50 read, the CAT24C512)", 0xFF, 0x13, 0xA1);
    raw("ff 13 e3 (0x71 read, the switch itself)", 0xFF, 0x13, 0xE3);
    // The control: the same bytes acknowledged by somebody else on the channel. The RV-8803's
    // register 07h is a byte of user RAM (RV8803.md:642..644).
    sendTo(0x32, "to the RV-8803: 07 51", std::array<std::uint8_t, 2>{0x07, 0x51});
    sendTo(0x32, "to the RV-8803: 07 73", std::array<std::uint8_t, 2>{0x07, 0x73});
    sendTo(0x32, "to the RV-8803: 07 53", std::array<std::uint8_t, 2>{0x07, 0x53});
    static_cast<void>(poll);
    raw("ff 00 51", 0xFF, 0x00, 0x51);
    raw("ff ff 51", 0xFF, 0xFF, 0x51);
    raw("ff 13 51 again", 0xFF, 0x13, 0x51);
    raw("51 13 ff (0x51 first)", 0x51, 0x13, 0xFF);
    raw("ff 51 13 (0x51 in the middle)", 0xFF, 0x51, 0x13);
    UC_LOG_I("UBW| end");
}
#endif

#if TLVPROBE_ENGINE == 9 || TLVPROBE_ENGINE == 10 || TLVPROBE_ENGINE == 23    \
  || TLVPROBE_ENGINE == 30 || TLVPROBE_ENGINE == 32 || TLVPROBE_ENGINE >= 100
constexpr bool WithGnss = true;
#else
constexpr bool WithGnss = false;
#endif
#ifndef PROBE_NO_TLV
    #define PROBE_NO_TLV 0
#endif

#ifdef PROBE_GNSS_MONVER
constexpr bool MonVer = true;
#else
constexpr bool MonVer = false;
#endif

/// Set by whoever wants the wire as it was just now: the main loop freezes the tap and dumps it.
bool tapWanted = false;

/// The receiver's side of a run: a framer of its own (UBX-NAV-SAT with thirty satellites is 368
/// bytes, more than GnssWatch's framer holds), the last navigation solution, and every 10 s a
/// poll of UBX-MON-HW (antenna, noise, AGC; protocol spec 32.16.4) and of UBX-NAV-SAT (what the
/// receiver tracks and how strongly, 32.17.20).
template<typename Bus>
struct GnssReport {
    using Chip = typename Gnss::Chip;
    using Ubx  = Kvasir::Gnss::Ublox::NavPvt;

    static constexpr int PollEvery = 5;

    explicit GnssReport(Bus& bus) : dev{bus.template get<Gnss>()} {}

    static std::uint8_t u1(std::span<std::byte const> p,
                           std::size_t                i) {
        return static_cast<std::uint8_t>(p[i]);
    }

    static unsigned u2(std::span<std::byte const> p,
                       std::size_t                i) {
        return static_cast<unsigned>(u1(p, i)) | (static_cast<unsigned>(u1(p, i + 1)) << 8U);
    }

    void turn(Clock::time_point now) {
        if(dev.fresh()) {
            ++chunks;
#ifdef PROBE_TAP_GNSS_CHUNK
            if(chunks == PROBE_TAP_GNSS_CHUNK) { tapWanted = true; }
#endif
            // The third to fifth long chunk, byte for byte: a NAV-PVT without a fix is nearly the
            // same every second, so two runs' dumps side by side show which bytes a second part
            // on the wire changes.
            auto const chunk = dev.latest().data();
            if(chunk.size() >= 40) {
                ++longChunks;
                if(longChunks >= 3 && longChunks <= 6 && !MonVer) {
                    // Eight bytes a line: a log line with many arguments is dropped whole.
                    for(std::size_t i = 0; i + 8 <= chunk.size(); i += 8) {
                        auto const b
                          = [&](std::size_t k) { return static_cast<std::uint8_t>(chunk[i + k]); };
                        UC_LOG_I(
                          "GPS| chunk {} of {} +{}: {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} "
                          "{:02x} {:02x}",
                          longChunks,
                          chunk.size(),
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
            }
            framer.feed(dev.latest().data(), [&](Kvasir::Gnss::UbxMessage const& m) {
                auto const p = m.payload;
                if(m.is(0x01, 0x07)) {
                    pvt = Kvasir::Gnss::Ublox::decodeNavPvt(p);
                    ++navPvts;
                } else if(m.is(0x05, 0x01)) {
                    ++acks;
                } else if(m.is(0x05, 0x00)) {
                    ++naks;
                } else if(m.is(0x0A, 0x04)) {
                    ++verReplies;
                } else if(m.is(0x0A, 0x09) && p.size() >= 60) {
                    UC_LOG_I(
                      "GPS| MON-HW: noise {}, AGC {} of 8191, antenna status {} (2 = OK, 3 = "
                      "short, 4 = open), antenna power {} (1 = on), flags {:#04x}, CW "
                      "jamming {} of 255",
                      u2(p, 16),
                      u2(p, 18),
                      u1(p, 20),
                      u1(p, 21),
                      u1(p, 22),
                      u1(p, 45));
                } else if(m.is(0x01, 0x35) && p.size() >= 8) {
                    std::size_t const n = u1(p, 5);
                    unsigned          withSignal{};
                    unsigned          used{};
                    unsigned          best{};
                    for(std::size_t i = 0; i < n && 8 + 12 * (i + 1) <= p.size(); ++i) {
                        auto const cno = u1(p, 10 + 12 * i);
                        if(cno != 0) { ++withSignal; }
                        if(cno > best) { best = cno; }
                        if((u1(p, 16 + 12 * i) & 0x08U) != 0) { ++used; }
                    }
                    UC_LOG_I(
                      "GPS| NAV-SAT: {} satellite(s) known, {} with a signal, {} used, "
                      "strongest {} dBHz",
                      n,
                      withSignal,
                      used,
                      best);
                }
            });
        }
        if(now >= nextPoll && dev.answering()) {
#ifdef PROBE_GNSS_MONVER
            nextPoll = now + std::chrono::seconds{1};
            ++verPolls;
            dev.template set<typename Chip::Command>(
              Chip::Frame::of(Kvasir::Gnss::ubxFrame(0x0A, 0x04)));
            return;
#endif
            nextPoll = now + std::chrono::seconds{PollEvery};
            pollSat  = !pollSat;
            dev.template set<typename Chip::Command>(
              pollSat ? Chip::Frame::of(Kvasir::Gnss::ubxFrame(0x01, 0x35))
                      : Chip::Frame::of(Kvasir::Gnss::ubxFrame(0x0A, 0x09)));
        }
    }

    void log() const {
        UC_LOG_I(
          "GPS| {}: {} chunk(s), {} frame(s), {} NAV-PVT, {} bad checksum(s), {} oversize, "
          "CFG ACK {} NAK {}",
          dev.link(),
          chunks,
          framer.frames,
          navPvts,
          framer.badChecksum,
          framer.oversize,
          acks,
          naks);
#ifdef PROBE_GNSS_MONVER
        UC_LOG_I("GPS| MON-VER: {} poll(s), {} whole repl(y/ies)", verPolls, verReplies);
#endif
        if(navPvts != 0) {
            auto const& p = pvt;
            UC_LOG_I(
              "GPS| fix {}{}, {} satellite(s), {:.6f} {:.6f}, hAcc {:.1f} m; UTC {}:{}:{} "
              "date valid {} time valid {} resolved {}",
              p.fixType,
              std::string_view{p.fixOk ? "" : " (not OK)"},
              p.numSv,
              static_cast<double>(Kvasir::Units::value(p.lat)) / 1e6,
              static_cast<double>(Kvasir::Units::value(p.lon)) / 1e6,
              Kvasir::Units::in(p.hAcc, Kvasir::Units::si::metre),
              p.hour.count(),
              p.minute.count(),
              p.second.count(),
              p.validDate,
              p.validTime,
              p.fullyResolved);
        }
    }

    Gnss&                       dev;
    Kvasir::Gnss::Ubx<600>      framer{};
    Kvasir::Gnss::Ublox::NavPvt pvt{};
    Clock::time_point           nextPoll{Clock::now() + std::chrono::seconds{3}};
    bool                        pollSat{};
    std::uint32_t               chunks{};
    std::uint32_t               longChunks{};
    std::uint32_t               navPvts{};
    mutable std::uint32_t       verPolls{};
    std::uint32_t               verReplies{};
    std::uint32_t               acks{};
    std::uint32_t               naks{};
};

struct NoGnssReport {
    template<typename Bus>
    [[maybe_unused]] explicit NoGnssReport(Bus&) {}

    [[maybe_unused]] void turn(Clock::time_point) {}

    [[maybe_unused]] void log() const {}
};

constexpr std::size_t TapEdges = 2400;

#ifdef PROBE_PULLUP_METER
/// How hard the wire is pulled up, segment by segment, without a meter: each line is taken over
/// as a GPIO and driven low at each of the pad's four drive strengths (PADS_BANK0 GPIOn, DRIVE
/// bits 5:4: 2, 4, 8, 12 mA -- RP2350 data sheet, table 853; GPIO2 at offset 0x0C, GPIO3 at 0x10),
/// and read back. A line that still reads high while a 2 mA pad pulls it low carries pull-ups far
/// below what I2C allows (3 mA at 0.4 V: 967 ohm at 3.3 V). Then the time the released line
/// takes to read high again, which is the pull-ups against the wire's capacitance.
[[noreturn]] void pullupMeter() {
    UC_LOG_I("PUL| pull-up meter: every position of the switch, both lines, four drive strengths");
    for(unsigned position = 0; position <= 8; ++position) {
        std::array<std::byte, 1> const mask{position == 8 ? std::byte{0}
                                                          : static_cast<std::byte>(1U << position)};
        auto const                     sw = transfer(0x71, mask, {});
        wait(std::chrono::milliseconds{2});
        std::array<std::array<bool, 4>, 2> readsHigh{};
        std::array<std::uint32_t, 2>       riseNs{};
        for(unsigned line = 0; line < 2; ++line) {
            unsigned const gpio   = 2 + line;
            auto const     before = Pads::readWhole(gpio);
            for(unsigned drive = 0; drive < 4; ++drive) {
                if(line == 0) {
                    setPadDrive<2>(drive);
                } else {
                    setPadDrive<3>(drive);
                }
                if(line == 0) {
                    apply(makeOutputInitHigh(HW::Pin::sda{}));
                    apply(clear(HW::Pin::sda{}));
                } else {
                    apply(makeOutputInitHigh(HW::Pin::scl{}));
                    apply(clear(HW::Pin::scl{}));
                }
                wait(std::chrono::microseconds{200});
                readsHigh[line][drive] = (gpioIn() & (1U << gpio)) != 0;
                if(drive == 3) {
                    // Released from a solid low: count until it reads high.
                    auto const t0 = Clock::now();
                    if(line == 0) {
                        apply(makeInput(HW::Pin::sda{}));
                    } else {
                        apply(makeInput(HW::Pin::scl{}));
                    }
                    while((gpioIn() & (1U << gpio)) == 0
                          && Clock::now() - t0 < std::chrono::milliseconds{5})
                    {}
                    riseNs[line] = static_cast<std::uint32_t>(
                      std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0)
                        .count());
                } else if(line == 0) {
                    apply(makeInput(HW::Pin::sda{}));
                } else {
                    apply(makeInput(HW::Pin::scl{}));
                }
                wait(std::chrono::microseconds{200});
            }
            Pads::writeWhole(gpio, before);
        }
        apply(I2c1::base::initStepPinConfig);
        I2c1::reset();
        wait(std::chrono::milliseconds{2});
        UC_LOG_I(
          "PUL| switch {} ({}): SDA driven low reads high at 2/4/8/12 mA: {} {} {} {}, rise "
          "{} ns | SCL: {} {} {} {}, rise {} ns",
          position,
          std::string_view{sw == I2c1::Result::ok ? "ok" : "NOT WRITTEN"},
          readsHigh[0][0],
          readsHigh[0][1],
          readsHigh[0][2],
          readsHigh[0][3],
          riseNs[0],
          readsHigh[1][0],
          readsHigh[1][1],
          readsHigh[1][2],
          readsHigh[1][3],
          riseNs[1]);
        wait(std::chrono::milliseconds{20});
    }
    while(true) { I2c1::turn(); }
}
#endif

#ifdef PROBE_RAW_ADDRESS
/// One address on one channel, by hand, with the tap on: what the part does with its own
/// address, a register pointer and a read -- for a part the Bus cannot get an answer from.
[[noreturn]] void rawProbe() {
    UC_LOG_I("RAW| address {:#04x} behind channel {}, i2c1 at {} Hz; wire tap on core 1: {}",
             PROBE_RAW_ADDRESS,
             PROBE_RAW_CHANNEL,
             HW::I2c1Config::baudRate,
             BenchTap::start());
    // A line somebody holds from the run before: what the bench firmware's boot probe does to
    // free it (main.cpp probeLine) -- SDA pushed high for 20 us with SCL high, a forced STOP.
    if(!I2c1::Recovery::sdaIsHigh()) {
        apply(makeOutputInitHigh(HW::Pin::sda{}));
        wait(std::chrono::microseconds{20});
        apply(makeInput(HW::Pin::sda{}));
        wait(std::chrono::microseconds{200});
        apply(I2c1::base::initStepPinConfig);
        I2c1::reset();
        UC_LOG_W("RAW| SDA was held low at the start; after a forced STOP it reads {}",
                 std::string_view{I2c1::Recovery::sdaIsHigh() ? "high" : "LOW"});
    }
    std::array<std::byte, 1> const channel{static_cast<std::byte>(1U << PROBE_RAW_CHANNEL)};
    auto const                     name = [](I2c1::Result r) -> std::string_view {
        return r == I2c1::Result::ok ? "ok" : r == I2c1::Result::nack ? "NAK" : "FAILED";
    };
    UC_LOG_I("RAW| switch: {}", name(transfer(0x71, channel, {})));
    wait(std::chrono::milliseconds{5});
    #ifdef PROBE_RAW_SLEEP_SOIL
    // The soil sensor next to it into deep sleep first (CY8CMBR3102 CTRL_CMD 0x86 = 7, TRM 1.5.80;
    // it does not acknowledge while it wakes, so a few tries): on this bench the NAU7802 has only
    // ever answered on channel 5 in the one boot in which the soil sensor did not.
    for(int i = 0; i < 6; ++i) {
        std::array<std::byte, 2> const sleep{std::byte{0x86}, std::byte{7}};
        auto const                     r = transfer(0x37, sleep, {});
        UC_LOG_I("RAW| soil sensor deep sleep, try {}: {}", i, name(r));
        if(r == I2c1::Result::ok) { break; }
        wait(std::chrono::milliseconds{5});
    }
    wait(std::chrono::milliseconds{50});
    #endif
    #ifdef PROBE_RAW_REALIGN
    // A part whose acknowledge comes one clock late is one bit out of step with the wire. If that
    // is a state it carries from one transaction into the next, k clocks by hand put it back in
    // step for one k of 1..9: after each, a forced STOP and the question again.
    auto const forcedStop = [] {
        apply(makeOutputInitHigh(HW::Pin::sda{}));
        wait(std::chrono::microseconds{20});
        apply(makeInput(HW::Pin::sda{}));
        wait(std::chrono::microseconds{100});
    };
    for(int k = 0; k <= 9; ++k) {
        apply(makeInput(HW::Pin::sda{}));
        for(int i = 0; i < k; ++i) {
            apply(makeOutputInitHigh(HW::Pin::scl{}));
            apply(clear(HW::Pin::scl{}));
            wait(std::chrono::microseconds{10});
            apply(makeInput(HW::Pin::scl{}));
            wait(std::chrono::microseconds{10});
        }
        forcedStop();
        apply(I2c1::base::initStepPinConfig);
        I2c1::reset();
        wait(std::chrono::milliseconds{1});
        std::array<std::byte, 1>       rx{};
        std::array<std::byte, 1> const pointer{std::byte{PROBE_RAW_REGISTER}};
        auto const                     r = transfer(PROBE_RAW_ADDRESS, pointer, rx);
        wait(std::chrono::milliseconds{3});
        UC_LOG_I(
          "RAW| {} clock(s) by hand, a forced STOP, then the register read: {} -> {:#04x}; SDA {}",
          k,
          name(r),
          static_cast<std::uint8_t>(rx[0]),
          std::string_view{I2c1::Recovery::sdaIsHigh() ? "high" : "LOW"});
        if(!I2c1::Recovery::sdaIsHigh()) {
            forcedStop();
            apply(I2c1::base::initStepPinConfig);
            I2c1::reset();
        }
    }
    #endif
    #ifdef PROBE_RAW_TAP_FIRST
    {
        std::array<std::byte, 1>       rx{};
        std::array<std::byte, 1> const pointer{std::byte{PROBE_RAW_REGISTER}};
        auto const                     bare = transfer(PROBE_RAW_ADDRESS, {}, rx);
        wait(std::chrono::milliseconds{5});
        auto const reg = transfer(PROBE_RAW_ADDRESS, pointer, rx);
        wait(std::chrono::milliseconds{150});   // more than one conversion at 10 SPS
        UC_LOG_I("RAW| first: bare read {}, register read {} -> {:#04x}; SDA {} SCL {}, {} stuck",
                 name(bare),
                 name(reg),
                 static_cast<std::uint8_t>(rx[0]),
                 std::string_view{I2c1::Recovery::sdaIsHigh() ? "high" : "LOW"},
                 std::string_view{I2c1::Recovery::sclIsHigh() ? "high" : "LOW"},
                 I2c1::Recovery::idleStuck());
        BenchTap::freeze();
        BenchTap::dump<Clock>(600, static_cast<std::uint32_t>(HW::clockSpeedValue), [] {
            I2c1::turn();
        });
        BenchTap::resume();
    }
    #endif
    // The same question at each of the pad's drive strengths (PADS_BANK0 GPIO2/GPIO3, DRIVE bits
    // 5:4, RP2350 data sheet table 853) and with the slew rate fast and slow (bit 0): a part that
    // double-clocks on a ringing edge answers at one and not at another.
    for(unsigned setting = 0; setting < 8; ++setting) {
        unsigned const drive = setting & 3U;
        unsigned const fast  = setting >> 2U;
        setPadDrive<2>(drive, fast);
        setPadDrive<3>(drive, fast);
        unsigned acks = 0;
        for(int i = 0; i < 10; ++i) {
            std::array<std::byte, 1>       rx{};
            std::array<std::byte, 1> const pointer{std::byte{PROBE_RAW_REGISTER}};
            if(transfer(PROBE_RAW_ADDRESS, pointer, rx) == I2c1::Result::ok) { ++acks; }
            wait(std::chrono::milliseconds{2});
        }
        UC_LOG_I("RAW| drive setting {} (0..3 = 2/4/8/12 mA), slew fast {}: {} of 10 answered",
                 drive,
                 fast,
                 acks);
    }
    setPadDrive<2>(1U, 0U);   // 4 mA, slow
    setPadDrive<3>(1U, 0U);
    for(int round = 0; round < 3; ++round) {
        std::array<std::byte, 1>       rx{};
        std::array<std::byte, 1> const pointer{std::byte{PROBE_RAW_REGISTER}};
        auto const                     bare = transfer(PROBE_RAW_ADDRESS, {}, rx);
        wait(std::chrono::milliseconds{2});
        auto const reg = transfer(PROBE_RAW_ADDRESS, pointer, rx);
        UC_LOG_I(
          "RAW| round {}: bare read {}, register {:#04x} read {} -> {:#04x}; SDA {} SCL {}; "
          "{} stuck while idle",
          round,
          name(bare),
          PROBE_RAW_REGISTER,
          name(reg),
          static_cast<std::uint8_t>(rx[0]),
          std::string_view{I2c1::Recovery::sdaIsHigh() ? "high" : "LOW"},
          std::string_view{I2c1::Recovery::sclIsHigh() ? "high" : "LOW"},
          I2c1::Recovery::idleStuck());
        wait(std::chrono::milliseconds{20});
    }
    // A part that is somewhere inside a transfer of its own -- a read it was never clocked out of,
    // or a non-standard mode -- may come back when it is clocked through: 40 clocks by hand with
    // SDA released, a STOP, and the same two questions again.
    UC_LOG_I("RAW| 40 clocks by hand with SDA released, then a STOP");
    apply(makeInput(HW::Pin::sda{}));
    for(int i = 0; i < 40; ++i) {
        apply(makeOutputInitHigh(HW::Pin::scl{}));
        apply(clear(HW::Pin::scl{}));
        wait(std::chrono::microseconds{5});
        apply(makeInput(HW::Pin::scl{}));
        wait(std::chrono::microseconds{5});
    }
    apply(makeOutputInitHigh(HW::Pin::sda{}));
    apply(clear(HW::Pin::sda{}));
    wait(std::chrono::microseconds{5});
    apply(makeInput(HW::Pin::sda{}));   // SDA rises with SCL high: STOP
    wait(std::chrono::microseconds{5});
    apply(I2c1::base::initStepPinConfig);
    I2c1::reset();
    wait(std::chrono::milliseconds{2});
    for(int round = 0; round < 2; ++round) {
        std::array<std::byte, 1>       rx{};
        std::array<std::byte, 1> const pointer{std::byte{PROBE_RAW_REGISTER}};
        auto const                     reg = transfer(PROBE_RAW_ADDRESS, pointer, rx);
        UC_LOG_I("RAW| after the clocks, round {}: register {:#04x} read {} -> {:#04x}",
                 round,
                 PROBE_RAW_REGISTER,
                 name(reg),
                 static_cast<std::uint8_t>(rx[0]));
        wait(std::chrono::milliseconds{20});
    }
    // And every address of the channel, in case the part answers somewhere else.
    for(std::uint8_t a = 0x08; a < 0x78; ++a) {
        std::array<std::byte, 1> rx{};
        if(transfer(a, {}, rx) == I2c1::Result::ok) { UC_LOG_I("RAW| {:#04x} answers", a); }
        wait(std::chrono::microseconds{300});
    }
    BenchTap::freeze();
    while(true) { I2c1::turn(); }
}
#endif

#ifdef PROBE_TLV_TO_1F
/// Leaves the TLV493D at 0x1F on purpose (a general call with SDA low, user manual 5.7.1), for
/// the bench firmware's AbsentWatch to find after the next flash.
[[noreturn]] void tlvTo1f() {
    std::array<std::byte, 1> const ch6{std::byte{1U << 6U}};
    std::array<std::byte, 1> const zeros{std::byte{0x00}};
    transfer(0x71, ch6, {});
    transfer(0x00, zeros, {});
    wait(Chips::Tlv493d::startupDelay);
    UC_LOG_I("CH6| after a general call 0x00: 0x5e {}, 0x1f {}", answer(0x5E), answer(0x1F));
    while(true) { I2c1::turn(); }
}
#endif

#ifdef PROBE_DUMP_ADDRESS
/// Sixteen registers of one part in front of the switch, as they are: what a driver that rejects
/// every sample is looking at.
[[noreturn]] void dumpRegisters() {
    std::array<std::byte, 1> const closed{std::byte{0}};
    transfer(0x71, closed, {});
    for(int round = 0; round < 3; ++round) {
        std::array<std::byte, 1> const pointer{std::byte{PROBE_DUMP_REGISTER}};
        std::array<std::byte, 16>      rx{};
        auto const                     r = transfer(PROBE_DUMP_ADDRESS, pointer, rx);
        auto const u = [&](std::size_t i) { return static_cast<std::uint8_t>(rx[i]); };
        UC_LOG_I(
          "DMP| {:#04x} from {:#04x} ({}): {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x}",
          PROBE_DUMP_ADDRESS,
          PROBE_DUMP_REGISTER,
          r == I2c1::Result::ok,
          u(0),
          u(1),
          u(2),
          u(3),
          u(4),
          u(5),
          u(6),
          u(7));
        UC_LOG_I("DMP|      +8: {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x} {:02x}",
                 u(8),
                 u(9),
                 u(10),
                 u(11),
                 u(12),
                 u(13),
                 u(14),
                 u(15));
        wait(std::chrono::milliseconds{1000});
    }
    while(true) { I2c1::turn(); }
}
#endif

[[noreturn]] void run() {
#ifdef PROBE_DUMP_ADDRESS
    dumpRegisters();
#endif
#ifdef PROBE_TLV_TO_1F
    tlvTo1f();
#endif
#ifdef PROBE_PULLUP_METER
    pullupMeter();
#endif
#ifdef PROBE_RAW_ADDRESS
    rawProbe();
#endif
#ifdef PROBE_UBLOX_WRITES
    ubloxWrites();
#endif
    UC_LOG_D("{}", CMakeGitVersion::fullVersion);
    UC_LOG_I("CH6| the Device engine on channel 6, set {}: {}; i2c1 at {} Hz",
             TLVPROBE_ENGINE,
             Set,
             HW::I2c1Config::baudRate);

    bool const tapping = BenchTap::start();
    UC_LOG_I("CH6| wire tap on core 1: {}", tapping);
    knownState();

    Ch6                                                         bus{};
    std::conditional_t<WithGnss, GnssReport<Ch6>, NoGnssReport> gnssReport{bus};
    bool                                                        tapped = false;
    auto const abortsAtStart = I2c1::sdaLowAfterAbort();   // knownState()'s general call counts
    auto const stuckAtStart  = I2c1::Recovery::idleStuck();
    auto       nextLine      = Clock::now() + std::chrono::seconds{2};
    auto       nextHealth    = Clock::now() + std::chrono::seconds{10};

    while(true) {
        I2c1::turn();
        bus.turn();
        auto const now = Clock::now();
        gnssReport.turn(now);
        // The first fault of the run: the wire as core 1 saw it, up to this moment.
        if(tapping && !tapped
           && (tapWanted || I2c1::sdaLowAfterAbort() != abortsAtStart
               || I2c1::Recovery::idleStuck() != stuckAtStart))
        {
            BenchTap::freeze();
            tapped = true;
            UC_LOG_W("CH6| first fault: {} SDA low after an abort, {} stuck while idle -- the tap",
                     I2c1::sdaLowAfterAbort(),
                     I2c1::Recovery::idleStuck());
            BenchTap::dump<Clock>(TapEdges, static_cast<std::uint32_t>(HW::clockSpeedValue), [&] {
                I2c1::turn();
                bus.turn();
            });
        }
        if(now >= nextLine) {
            nextLine = now + std::chrono::seconds{2};
#if PROBE_NO_TLV
            UC_LOG_I(
              "CH6| i2c1: {} timeout(s), {} SDA low after an abort, {} stuck while idle, {} "
              "recovery sequence(s)",
              I2c1::timeouts(),
              I2c1::sdaLowAfterAbort(),
              I2c1::Recovery::idleStuck(),
              I2c1::Recovery::recoveries());
#else
            UC_LOG_I(
              "CH6| TLV493D {}; i2c1: {} timeout(s), {} SDA low after an abort, {} stuck "
              "while idle, {} recovery sequence(s); SDA {}",
              bus.template get<Tlv493d>().link(),
              I2c1::timeouts(),
              I2c1::sdaLowAfterAbort(),
              I2c1::Recovery::idleStuck(),
              I2c1::Recovery::recoveries(),
              std::string_view{I2c1::Recovery::sdaIsHigh() ? "high" : "LOW"});
#endif
            gnssReport.log();
        }
        if(now >= nextHealth) {
            nextHealth = now + std::chrono::seconds{10};
            bus.logHealth();
        }
    }
}

}   // namespace

int main() { run(); }

template struct Kvasir::Startup::Start<Startup>;
