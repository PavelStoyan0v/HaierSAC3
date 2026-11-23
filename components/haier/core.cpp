#include "haier/core.hpp"
#include <algorithm>

namespace haier {
uint16_t crc16(const uint8_t *p, size_t n) {
    uint16_t crc = 0xffff;
    while (n--) { crc ^= *p++; for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xa001 : 0); }
    return crc;
}
bool valid_crc(const uint8_t *p, size_t n) { return n >= 5 && crc16(p, n) == 0; }
void append_crc(Frame &f) {
    const uint16_t c = crc16(f.data.data(), f.size);
    f.data[f.size++] = c & 255; f.data[f.size++] = c >> 8;
}
void Parser::feed(uint8_t b, Time now) {
    // 'now' is when the task drains UART, not a wire arrival timestamp. Valid
    // captured frames span 5-17ms task scheduling gaps. CRC/length delimit frames;
    // this longer bound only abandons stalled partial assembly. The independent
    // 30ms no-received-data gate for relay isolation remains unchanged.
    if (frame_.size && now - last_ >= 50) { ++errors_; reset(); }
    last_ = now;
    if (frame_.size == frame_.data.size()) { ++errors_; reset(); }
    frame_.data[frame_.size++] = b;
    for (;;) {
        if (!frame_.size) return;
        size_t need = 0; auto &p = frame_.data;
        bool bad = p[0] == 0 || p[0] > 247;
        if (!bad && frame_.size >= 2) {
            if (p[1] == 3) {
                if (frame_.size < 3) return;
                // A second unit on the real bus polls 0x10CD. Recognize its
                // eight-byte request rather than mistaking the high address
                // byte for a response byte count. Only CRC-valid traffic passes.
                const bool request = p[0] != unit_ && frame_.size >= 8 && p[4] == 0 && p[5] > 0 && p[5] <= 125 && valid_crc(p.data(),8);
                if (request || p[2] == 0) need = 8;
                else if (p[2] <= 250 && !(p[2] & 1)) need = p[2] + 5;
                else if (frame_.size < 8) return;
                else bad = true;
            } else if (p[1] == 0x10) {
                if (frame_.size < 8) return;
                if (valid_crc(p.data(), 8)) need = 8;
                else if (p[6] && p[6] <= 246 && !(p[6] & 1)) need = 9 + p[6];
                else bad = true;
            } else if (p[1] == 0x83 || p[1] == 0x90) need = 5;
            else bad = true;
        } else if (!bad) return;
        if (!bad && frame_.size < need) return;
        if (!bad && valid_crc(p.data(), need)) {
            ++frames_;
            if (p[0] != unit_) ++ignored_frames_;
            Frame ready = frame_; ready.size = need;
            const size_t left = frame_.size - need;
            std::move(p.begin() + need, p.begin() + frame_.size, p.begin()); frame_.size = left;
            cb_(context_, ready, now);
        } else {
            ++errors_; std::move(p.begin() + 1, p.begin() + frame_.size, p.begin()); --frame_.size;
        }
    }
}
bool Snapshot::fresh(size_t b, Time now, uint32_t limit) const { return (valid & (1u << b)) && now - at[b] <= limit; }
bool Snapshot::complete(Time now, uint32_t limit) const {
    for (size_t i = 0; i < 4; ++i) if (!fresh(i, now, limit)) return false;
    return true;
}
Mode Snapshot::mode() const {
    switch (blocks[0][0] & 255) {
    case 0: case 2: case 4: return Mode::Off;
    case 3: return Mode::Cool;
    case 5: return Mode::Heat;
    default: return Mode::Unknown;
    }
}
int16_t Snapshot::target() const { return (blocks[0][1] >> 8) * 50; }
uint8_t Snapshot::preset() const { return (blocks[2][0] & 255) <= 2 ? blocks[2][0] & 255 : 255; }
int16_t Snapshot::inlet() const {
    const int raw = ((blocks[1][5] & 15) << 8) | (blocks[1][6] >> 8);
    return raw <= 1250 ? raw * 10 : INT16_MIN;
}
int16_t Snapshot::outlet() const {
    const int raw = (((blocks[1][5] >> 4) & 15) << 8) | (blocks[1][6] & 255);
    return raw <= 1250 ? raw * 10 : INT16_MIN;
}
uint8_t Snapshot::compressor_actual_hz() const { return uint8_t(blocks[3][3] >> 8); }
uint8_t Snapshot::compressor_set_hz() const { return uint8_t(blocks[3][2] & 255); }
bool Snapshot::water_pump_on() const { return (blocks[1][3] >> 8) != 16; }
static uint16_t word(const uint8_t *p) { return (uint16_t(p[0]) << 8) | p[1]; }
bool encode(const Snapshot &s, const Command &c, const Config &cfg, Frame &f) {
    if (s.mode() == Mode::Unknown) return false;
    std::array<uint16_t, 6> r{}; std::copy_n(s.blocks[0].begin(), 6, r.begin());
    uint16_t start = 101, count = 6;
    if (c.kind == Kind::Preset) {
        if (c.value < 0 || c.value > 2) return false;
        start = 201; count = 1; r[0] = 0x100 | c.value;
    } else {
        // PyHaier command bits are not the same as observed status words.
        r[3] &= 0x000f; r[4] &= 0x00ff;
        if (c.kind == Kind::PowerOn) {
            const auto low = s.blocks[0][0] & 255;
            // PyHaier SetState("on") is a distinct power flag. It preserves
            // the selected mode; the queued State command selects the desired
            // mode only after resumed polling confirms power-on.
            if (s.mode() != Mode::Off || (low != 2 && low != 4) ||
                c.value != (low == 4 ? int(Mode::Heat) : int(Mode::Cool))) return false;
            r[0] = 0x0100 | (low + 1);
        } else if (c.kind == Kind::State) {
            if (c.value == int(Mode::Off)) {
                uint8_t low = r[0] & 255; if (low == 3 || low == 5) --low;
                r[0] = 0x0100 | low;
            } else if (c.value == int(Mode::Heat)) r[0] = 0x8605;
            else if (c.value == int(Mode::Cool)) r[0] = 0x8603;
            else return false;
        } else {
            if (c.value < cfg.min_centi || c.value > cfg.max_centi || c.value % 50) return false;
            r[0] = 0x0400 | (r[0] & 255);
            r[1] = uint16_t((c.value / 50) << 8) | (r[1] & 255);
        }
    }
    f = {}; f.data[0] = cfg.unit; f.data[1] = 0x10;
    f.data[2] = start >> 8; f.data[3] = start & 255;
    f.data[4] = 0; f.data[5] = count; f.data[6] = count * 2; f.size = 7;
    for (size_t i = 0; i < count; ++i) { f.data[f.size++] = r[i] >> 8; f.data[f.size++] = r[i] & 255; }
    append_crc(f); return true;
}
bool matches(const Snapshot &s, const Command &c) {
    if (c.kind == Kind::State || c.kind == Kind::PowerOn) return int(s.mode()) == c.value;
    if (c.kind == Kind::Preset) return s.preset() == c.value;
    return s.target() == c.value;
}
void Engine::feed(uint8_t b, Time now) {
    last_byte_ = now; window_ = false;
    // Only the exact configured trailing poll may complete this same cycle's
    // window. Noise, another request, partial/corrupt frames or a late tail
    // cancel it. The original R241 deadline is never extended.
    if (tail_candidate_) {
        if (now - window_at_ > cfg_.window_ms || tail_bytes_ >= tail_request_.size ||
            b != tail_request_.data[tail_bytes_]) tail_candidate_ = false;
        else ++tail_bytes_;
    }
    parser_.feed(b, now);
}
void Engine::receive(void *self, const Frame &f, Time now) { static_cast<Engine *>(self)->on_frame(f, now); }
void Engine::on_frame(const Frame &f, Time now) {
    const auto *p = f.data.data();
    if (phase_ == Phase::Settling && now-phase_at_ >= 100 && p[1] == 3 && f.size == 8) {
        // Continued master polling means isolation did not take effect. Abort
        // before TX even when the surviving request addresses another unit.
        io_.reconnect(); diag_.result = Result::Rejected; cancel_queue();
        phase_ = Phase::Confirming; confirm_at_ = now;
        confirm_generation_ = snapshot_.generation; expected_block_ = -1;
        return;
    }
    if (p[0] != cfg_.unit) {
        if (tail_candidate_ && tail_bytes_ == tail_request_.size && f.size == tail_request_.size &&
            std::equal(p,p+f.size,tail_request_.data.begin()) && phase_ == Phase::Listening &&
            now-window_at_ <= cfg_.window_ms) window_ = true;
        tail_candidate_ = false;
        expected_block_ = -1; return;
    }
    if (phase_ == Phase::AwaitAck) {
        if (p[1] == 0x10 && f.size == 8 && std::equal(p + 2, p + 6, outgoing_.data.begin() + 2)) ack_ = true;
        if (p[1] == 0x90) { phase_ = Phase::Restoring; phase_at_ = now; diag_.result = Result::Rejected; }
        return;
    }
    if (phase_ == Phase::Settling) return;
    if (phase_ == Phase::Restoring) return;
    if (p[1] == 3 && f.size == 8 && p[2] == 0) {
        expected_block_ = -1;
        for (size_t i = 0; i < 4; ++i) if (word(p + 2) == starts[i] && word(p + 4) == counts[i]) expected_block_ = int(i);
        request_at_ = now; return;
    }
    if (p[1] != 3) { expected_block_ = -1; return; }
    if (expected_block_ < 0 || now - request_at_ > 500) return;
    const size_t b = size_t(expected_block_); expected_block_ = -1;
    if (p[2] != counts[b] * 2 || f.size != size_t(p[2]) + 5) return;
    for (size_t i = 0; i < counts[b]; ++i) snapshot_.blocks[b][i] = word(p + 3 + 2 * i);
    snapshot_.valid |= 1u << b; snapshot_.at[b] = now; ++snapshot_.generation;
    cycle_mask_ |= 1u << b;
    if (b == 3 && cycle_mask_ == 15) { if (cycles_ < 2) ++cycles_; cycle_mask_ = 0; }
    if (b == 3 && cycles_ >= 2 && snapshot_.complete(now, cfg_.fresh_ms) && phase_ == Phase::Listening) {
        window_ = true; window_at_ = now;
        tail_request_ = {}; tail_request_.size = 6;
        tail_request_.data = {cfg_.tail_unit,3,uint8_t(cfg_.tail_register >> 8),uint8_t(cfg_.tail_register),0,1};
        append_crc(tail_request_);
        tail_bytes_ = 0; tail_candidate_ = cfg_.tail_unit && cfg_.tail_unit != cfg_.unit;
    }
    if (b == 0 && phase_ == Phase::Listening) {
        // Do not overwrite a setpoint intentionally queued by the user.
        const Kind k = snapshot_.mode() == Mode::Heat ? Kind::HeatSetpoint : Kind::CoolSetpoint;
        bool pending_target = false;
        for (size_t i = 0; i < queued_; ++i)
            if (queue_[i].kind == k || (queue_[i].kind == Kind::State && queue_[i].value == int(snapshot_.mode()))) pending_target = true;
        if (!pending_target && snapshot_.mode() == Mode::Heat) targets_[0] = snapshot_.target();
        if (!pending_target && snapshot_.mode() == Mode::Cool) targets_[1] = snapshot_.target();
        // Off codes 4 and 2 retain the pump's heating/cooling selection. Seed an
        // unknown Matter setpoint from that observed value at boot, but do not
        // replace an inactive setpoint the user has already stored in RAM.
        const auto low=snapshot_.blocks[0][0]&255;
        if (low==4 && !targets_[0]) targets_[0]=snapshot_.target();
        if (low==2 && !targets_[1]) targets_[1]=snapshot_.target();
    }
    if (phase_ == Phase::Confirming && b == (active_.kind == Kind::Preset ? 2u : 0u) && snapshot_.generation > confirm_generation_) {
        if (!matches(snapshot_, active_)) { finish(Result::Mismatch); return; }
        const Command done = active_;
        const bool followup_allowed = !cancel_active_ && diag_.result == Result::Pending;
        const size_t idx = done.value == int(Mode::Heat) ? 0 : 1;
        const int16_t destination = targets_[idx];
        finish(Result::Confirmed);
        if (followup_allowed && done.kind == Kind::State && done.value != int(Mode::Off) && destination && destination != snapshot_.target() && connected_ && enabled_) {
            if (queued_ < queue_.size()) {
                std::move_backward(queue_.begin(), queue_.begin() + queued_, queue_.begin() + queued_ + 1);
                queue_[0] = {idx == 0 ? Kind::HeatSetpoint : Kind::CoolSetpoint, destination, done.queued}; ++queued_;
            }
        }
    }
}
void Engine::cancel_queue() { queued_ = 0; window_ = false; tail_candidate_ = false; }
void Engine::pop() { std::move(queue_.begin() + 1, queue_.begin() + queued_, queue_.begin()); --queued_; }
void Engine::reset_observation() { snapshot_ = {}; cycle_mask_ = cycles_ = 0; expected_block_ = -1; parser_.reset(); window_ = false; tail_candidate_ = false; }
void Engine::set_connected(bool c) {
    connected_ = c;
    if (!c) { cancel_queue(); if (phase_ != Phase::Listening) cancel_active_ = true; }
}
void Engine::set_enabled(bool e) {
    enabled_ = e;
    if (!e) { cancel_queue(); if (phase_ != Phase::Listening) cancel_active_ = true; }
}
bool Engine::writable(Time now) const {
    return enabled_ && connected_ && snapshot_.complete(now, cfg_.fresh_ms) && cycles_ >= 2 && snapshot_.mode() != Mode::Unknown;
}
bool Engine::submit(Kind k, int16_t value, Time now) {
    if (!writable(now) || phase_ == Phase::Confirming) return false;
    if (k == Kind::PowerOn) return false; // Internal step, never a public control.
    if (k == Kind::State && value != 0 && value != 3 && value != 4) return false;
    if (k == Kind::Preset && (value < 0 || value > 2)) return false;
    if ((k == Kind::HeatSetpoint || k == Kind::CoolSetpoint) && (value < cfg_.min_centi || value > cfg_.max_centi || value % 50)) return false;
    Command c{k, value, now};
    for (size_t i = 0; i < queued_; ++i) if (queue_[i].kind == k) { queue_[i] = c; return true; }
    if (queued_ == queue_.size()) return false;
    queue_[queued_++] = c; return true;
}
void Engine::finish(Result r) {
    cancel_active_ = false;
    diag_.result = r;
    if (r == Result::Confirmed) ++diag_.confirmed;
    else { ++diag_.failed; cancel_queue(); }
    phase_ = Phase::Listening; window_ = false; tail_candidate_ = false;
    // An intermediate successful power-on must not erase the requested
    // destination setpoint before the queued State transaction applies it.
    if (active_.kind != Kind::PowerOn || r != Result::Confirmed) {
        if (snapshot_.mode() == Mode::Heat) targets_[0] = snapshot_.target();
        if (snapshot_.mode() == Mode::Cool) targets_[1] = snapshot_.target();
    }
}
void Engine::tick(Time now) {
    if (phase_ == Phase::Settling || phase_ == Phase::AwaitAck || phase_ == Phase::Restoring) {
        if (!io_.isolated() || now - isolated_at_ >= cfg_.isolation_ms || !connected_ || !enabled_ || cancel_active_) {
            io_.reconnect(); parser_.reset(); expected_block_ = -1; diag_.result = Result::Deadline;
            phase_ = Phase::Confirming; confirm_at_ = now; confirm_generation_ = snapshot_.generation; cancel_queue(); return;
        }
    }
    if (phase_ == Phase::Settling && now - phase_at_ >= cfg_.settle_ms) {
        io_.clear_rx(); parser_.reset(); expected_block_ = -1;
        const bool sent = io_.transmit(outgoing_); ++diag_.sent;
        phase_ = sent ? Phase::AwaitAck : Phase::Restoring; phase_at_ = now;
        if (!sent) diag_.result = Result::Uncertain;
        return;
    }
    if (phase_ == Phase::AwaitAck && (ack_ || now - phase_at_ >= cfg_.ack_ms)) {
        if (!ack_) { diag_.result = Result::Uncertain; cancel_queue(); }
        phase_ = Phase::Restoring; phase_at_ = now; return;
    }
    if (phase_ == Phase::Restoring && now - phase_at_ >= cfg_.restore_ms) {
        io_.reconnect(); parser_.reset(); expected_block_ = -1;
        phase_ = Phase::Confirming; confirm_at_ = now; confirm_generation_ = snapshot_.generation; return;
    }
    if (phase_ == Phase::Confirming) {
        if (now - confirm_at_ >= cfg_.confirm_ms) { finish(Result::BusLost); reset_observation(); }
        return;
    }
    if (phase_ != Phase::Listening) return;
    if (snapshot_.valid == 15 && !snapshot_.complete(now, cfg_.fresh_ms)) { cycles_ = cycle_mask_ = 0; window_ = false; tail_candidate_ = false; }
    while (queued_) {
        if (now - queue_[0].queued >= cfg_.command_ms) { pop(); ++diag_.expired; diag_.result = Result::Expired; continue; }
        Command c = queue_[0];
        if (c.kind == Kind::HeatSetpoint || c.kind == Kind::CoolSetpoint) {
            const size_t idx = c.kind == Kind::HeatSetpoint ? 0 : 1;
            if (snapshot_.mode() != (idx == 0 ? Mode::Heat : Mode::Cool)) { targets_[idx] = c.value; pop(); continue; }
        }
        if (!writable(now) || !window_ || now - window_at_ > cfg_.window_ms || now - last_byte_ < cfg_.quiet_ms) return;
        window_ = false; tail_candidate_ = false;
        const bool power_on = c.kind == Kind::State && c.value != int(Mode::Off) && snapshot_.mode() == Mode::Off;
        if (power_on) {
            const auto low = snapshot_.blocks[0][0] & 255;
            c.kind = Kind::PowerOn; c.value = low == 4 ? int(Mode::Heat) : int(Mode::Cool);
        }
        if (!encode(snapshot_, c, cfg_, outgoing_)) { finish(Result::Rejected); return; }
        // Keep the original requested State queued during the power-on step.
        // Confirmation permits the next separately isolated transaction; any
        // error, uncertainty, expiry or disconnect cancels the continuation.
        active_ = c; if (!power_on) pop();
        if (!io_.isolate(cfg_.isolation_ms)) { finish(Result::Rejected); return; }
        isolated_at_ = phase_at_ = now; ack_ = false;
        cancel_active_ = false;
        phase_ = Phase::Settling; diag_.result = Result::Pending; return;
    }
}
} // namespace haier
