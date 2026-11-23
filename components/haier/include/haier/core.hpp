#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace haier {
using Time = uint64_t; // monotonic milliseconds
constexpr std::array<uint16_t, 4> starts{101, 141, 201, 241}, counts{6, 16, 1, 22};
enum class Mode : uint8_t { Off = 0, Cool = 3, Heat = 4, Unknown = 255 };
enum class Kind : uint8_t { State, HeatSetpoint, CoolSetpoint, Preset, PowerOn };
enum class Phase : uint8_t { Listening, Settling, AwaitAck, Restoring, Confirming };
enum class Result : uint8_t { None, Pending, Confirmed, Expired, Rejected, Uncertain, Mismatch, BusLost, Deadline };
struct Config {
    uint8_t unit = 17;
    uint32_t quiet_ms = 30, window_ms = 100, settle_ms = 1000, ack_ms = 300;
    uint32_t restore_ms = 50, isolation_ms = 2000, fresh_ms = 10000;
    uint32_t command_ms = 10000, confirm_ms = 10000;
    // Observed controller's optional end-of-cycle poll; zero disables recognition.
    uint8_t tail_unit = 16;
    uint16_t tail_register = 0x10cd;
    int16_t min_centi = 500, max_centi = 6000;
};
struct Frame { std::array<uint8_t, 256> data{}; size_t size = 0; };
uint16_t crc16(const uint8_t *, size_t);
bool valid_crc(const uint8_t *, size_t);
void append_crc(Frame &);
using FrameCallback = void (*)(void *, const Frame &, Time);
class Parser {
public:
    Parser(uint8_t unit, FrameCallback cb, void *context) : unit_(unit), cb_(cb), context_(context) {}
    void feed(uint8_t, Time);
    void reset() { frame_.size = 0; }
    uint32_t errors() const { return errors_; }
    uint32_t frames() const { return frames_; }
    uint32_t ignored_frames() const { return ignored_frames_; }
private:
    Frame frame_{};
    uint8_t unit_;
    FrameCallback cb_;
    void *context_;
    Time last_ = 0;
    uint32_t errors_ = 0;
    uint32_t frames_ = 0;
    uint32_t ignored_frames_ = 0;
};
struct Snapshot {
    std::array<std::array<uint16_t, 22>, 4> blocks{};
    std::array<Time, 4> at{};
    uint8_t valid = 0;
    uint32_t generation = 0;
    bool fresh(size_t, Time, uint32_t) const;
    bool complete(Time, uint32_t) const;
    Mode mode() const;
    int16_t target() const;
    uint8_t preset() const;
    int16_t inlet() const;
    int16_t outlet() const;
    uint8_t compressor_actual_hz() const;
    uint8_t compressor_set_hz() const;
    bool water_pump_on() const;
};
struct Command { Kind kind = Kind::State; int16_t value = 0; Time queued = 0; };
bool encode(const Snapshot &, const Command &, const Config &, Frame &);
bool matches(const Snapshot &, const Command &);
struct Diagnostics {
    uint32_t sent = 0, confirmed = 0, failed = 0, expired = 0;
    Result result = Result::None;
};
class Transport {
public:
    virtual ~Transport() = default;
    virtual bool isolate(Time maximum_ms) = 0;
    virtual void reconnect() = 0;
    virtual bool isolated() const = 0;
    virtual void clear_rx() = 0;
    virtual bool transmit(const Frame &) = 0;
};
class Engine {
public:
    Engine(Transport &io, Config cfg = {}) : io_(io), cfg_(cfg), parser_(cfg.unit, receive, this) {}
    void feed(uint8_t, Time);
    void tick(Time);
    bool submit(Kind, int16_t, Time);
    void set_connected(bool);
    void set_enabled(bool);
    void reset_observation();
    const Snapshot &snapshot() const { return snapshot_; }
    const Diagnostics &diagnostics() const { return diag_; }
    Phase phase() const { return phase_; }
    uint32_t crc_errors() const { return parser_.errors(); }
    uint32_t valid_frames() const { return parser_.frames(); }
    uint32_t ignored_frames() const { return parser_.ignored_frames(); }
    bool writable(Time) const;
    bool enabled() const { return enabled_; }
    bool connected() const { return connected_; }
    int16_t heat_target() const { return targets_[0]; }
    int16_t cool_target() const { return targets_[1]; }
private:
    static void receive(void *, const Frame &, Time);
    void on_frame(const Frame &, Time);
    void finish(Result);
    void cancel_queue();
    void pop();
    Transport &io_;
    Config cfg_;
    Parser parser_;
    Snapshot snapshot_{};
    Diagnostics diag_{};
    std::array<Command, 4> queue_{};
    size_t queued_ = 0;
    Command active_{};
    Frame outgoing_{};
    Phase phase_ = Phase::Listening;
    Time last_byte_ = 0, window_at_ = 0, phase_at_ = 0, isolated_at_ = 0, confirm_at_ = 0;
    int expected_block_ = -1;
    Time request_at_ = 0;
    uint8_t cycle_mask_ = 0, cycles_ = 0;
    Frame tail_request_{};
    size_t tail_bytes_ = 0;
    bool tail_candidate_ = false;
    bool window_ = false, connected_ = false, enabled_ = false, ack_ = false, cancel_active_ = false;
    std::array<int16_t, 2> targets_{0, 0};
    uint32_t confirm_generation_ = 0;
};
} // namespace haier
