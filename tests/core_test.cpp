#include "haier/core.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include "real_bus_capture.hpp"
#include "haier/api.hpp"
using namespace haier;
struct IO : Transport {
    bool relay = false; size_t writes = 0; Frame last{};
    bool isolate(Time max) override { assert(max == 2000); relay = true; return true; }
    void reconnect() override { relay = false; }
    bool isolated() const override { return relay; }
    void clear_rx() override {}
    bool transmit(const Frame &f) override { assert(relay); ++writes; last = f; return true; }
};
Frame request(size_t block) {
    Frame f; f.size = 6; f.data = {17, 3, 0, uint8_t(starts[block]), 0, uint8_t(counts[block])}; append_crc(f); return f;
}
Frame response(size_t block, const Snapshot &s) {
    Frame f; f.data[0] = 17; f.data[1] = 3; f.data[2] = counts[block] * 2; f.size = 3;
    for (size_t i = 0; i < counts[block]; ++i) { f.data[f.size++] = s.blocks[block][i] >> 8; f.data[f.size++] = s.blocks[block][i] & 255; }
    append_crc(f); return f;
}
Snapshot sample() {
    Snapshot s; s.valid = 15;
    s.blocks[0] = {0xaa05, 0x3d7f, 0x1234, 0xabcd, 0xef12, 0x5678};
    s.blocks[1][5] = 0x0011; s.blocks[1][6] = 0x2345;
    s.blocks[2][0] = 1; return s;
}
struct Rig {
    IO io; Engine engine{io}; Snapshot s = sample(); Time now = 100;
    Rig() { engine.set_connected(true); engine.set_enabled(true); }
    void feed(const Frame &f) { now += 6; for (size_t i = 0; i < f.size; ++i) engine.feed(f.data[i], ++now); }
    void poll(size_t b) { feed(request(b)); feed(response(b, s)); }
    void cycle() { for (size_t i = 0; i < 4; ++i) poll(i); }
    void ready() { cycle(); cycle(); assert(engine.writable(now)); }
    void start(Kind k, int16_t v) { assert(engine.submit(k, v, now)); now += 30; engine.tick(now); assert(io.relay); }
    void send() { now += 1000; engine.tick(now); assert(io.writes == 1); }
    void ack() { Frame f; f.size = 6; std::copy_n(io.last.data.begin(), 6, f.data.begin()); append_crc(f); feed(f); engine.tick(now); }
    void restore() { now += 50; engine.tick(now); assert(!io.relay); assert(engine.phase() == Phase::Confirming); }
};
void encoding() {
    const auto s = sample(); Frame f;
    assert(crc16(reinterpret_cast<const uint8_t *>("123456789"), 9) == 0x4b37);
    assert(encode(s, {Kind::HeatSetpoint, 3150, 0}, {}, f));
    const std::array<uint8_t, 19> expected{17,16,0,101,0,6,12, 4,5,63,127,18,52,0,13,0,18,86,120};
    assert(std::equal(expected.begin(), expected.end(), f.data.begin())); assert(valid_crc(f.data.data(), f.size));
    assert(encode(s, {Kind::State, 0, 0}, {}, f)); assert(f.data[7] == 1 && f.data[8] == 4);
    assert(encode(s, {Kind::State, 3, 0}, {}, f)); assert(f.data[7] == 0x86 && f.data[8] == 3);
    assert(encode(s, {Kind::State, 4, 0}, {}, f)); assert(f.data[7] == 0x86 && f.data[8] == 5);
    for (int16_t p = 0; p < 3; ++p) { assert(encode(s, {Kind::Preset,p,0},{},f)); assert(f.data[7] == 1 && f.data[8] == p); }
    assert(!encode(s, {Kind::HeatSetpoint, 3175,0},{},f));
    assert(!encode(s, {Kind::HeatSetpoint, 6500,0},{},f));
    Snapshot tank = s; tank.blocks[0][0] = 0x85; assert(!encode(tank, {Kind::State,0,0},{},f));
    assert(s.inlet() == 2910 && s.outlet() == 3250); assert(s.preset() == 1);
    Snapshot adv = s;
    adv.blocks[1][3] = 0x1000; assert(!adv.water_pump_on());
    adv.blocks[1][3] = 0x0100; assert(adv.water_pump_on());
    adv.blocks[3][2] = 0x0024; adv.blocks[3][3] = 0x2200;
    assert(adv.compressor_set_hz() == 36 && adv.compressor_actual_hz() == 34);
    Snapshot invalid = s; invalid.blocks[1][5] = 0x00ff;
    assert(invalid.inlet() == INT16_MIN && invalid.outlet() == INT16_MIN);
}
void parsing() {
    size_t found = 0;
    Parser p{17, [](void *v, const Frame &, Time) { ++*static_cast<size_t *>(v); }, &found};
    Time now = 100; auto f = response(0, sample());
    p.feed(0xff, ++now); for (size_t i=0;i<f.size;++i) p.feed(f.data[i],++now);
    assert(found == 1);
    f.data[5] ^= 1; now += 60; for (size_t i=0;i<f.size;++i) p.feed(f.data[i],++now); assert(found == 1);
    now += 60; auto q = request(3); for (size_t i=0;i<4;++i) p.feed(q.data[i],++now);
    now += 60; for (size_t i=0;i<q.size;++i) p.feed(q.data[i],++now); assert(found == 2);
    for (int i=0;i<1000;++i) p.feed(uint8_t(i*71),++now);
    now += 60; q = request(0); for (size_t i=0;i<q.size;++i) p.feed(q.data[i],++now); assert(found == 3);
}
void transactions() {
    { Rig r; assert(!r.engine.submit(Kind::State,0,r.now)); r.feed(response(0,r.s)); assert(r.engine.snapshot().valid == 0); }
    { Rig r; r.ready(); r.start(Kind::HeatSetpoint,3150); r.send(); r.ack(); r.restore(); r.s.blocks[0][1] = 0x3f7f; r.poll(0);
      assert(r.engine.diagnostics().result == Result::Confirmed); assert(r.engine.snapshot().target() == 3150); }
    { Rig r; r.ready(); r.start(Kind::Preset,2); r.send(); r.now += 300; r.engine.tick(r.now);
      assert(r.engine.diagnostics().result == Result::Uncertain); r.restore();
      assert(!r.engine.submit(Kind::State,0,r.now)); r.s.blocks[2][0] = 2; r.poll(2); assert(r.engine.diagnostics().result == Result::Confirmed); assert(r.io.writes == 1); }
    { Rig r; r.ready(); r.start(Kind::State,0); r.io.relay = false; r.engine.tick(++r.now);
      assert(r.engine.phase() == Phase::Confirming && r.io.writes == 0); }
    { Rig r; r.ready(); r.start(Kind::State,0); r.now += 2000; r.engine.tick(r.now); assert(!r.io.relay && !r.io.writes); }
    { Rig r; r.ready(); r.start(Kind::State,0); r.engine.set_connected(false); r.engine.tick(++r.now); assert(!r.io.relay && !r.io.writes); }
    { Rig r; r.ready(); r.start(Kind::State,0); r.engine.set_connected(false); r.engine.set_connected(true);
      r.now += 1000; r.engine.tick(r.now); assert(!r.io.relay && !r.io.writes); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,0,r.now)); r.feed(request(0)); r.now += 30; r.engine.tick(r.now);
      assert(!r.io.relay && !r.io.writes); }
    { Rig r; r.ready(); auto invalid = response(0,r.s); invalid.data[5] ^= 1; r.feed(request(0)); r.feed(invalid);
      assert(r.engine.snapshot().blocks[0][1] == r.s.blocks[0][1]); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::HeatSetpoint,3100,r.now)); assert(r.engine.submit(Kind::HeatSetpoint,3200,r.now));
      r.now += 30; r.engine.tick(r.now); r.send(); assert(r.io.last.data[9] == 64); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,0,r.now)); r.now += 101; r.engine.tick(r.now); assert(!r.io.relay);
      r.now += 10000; r.engine.tick(r.now); assert(r.engine.diagnostics().expired == 1 && !r.io.writes); }
    { Rig r; r.ready(); r.start(Kind::State,0); r.send(); r.ack(); r.restore(); r.poll(0); assert(r.engine.diagnostics().result == Result::Mismatch); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::CoolSetpoint,2000,r.now)); r.engine.tick(r.now); assert(!r.io.writes && r.engine.cool_target() == 2000);
      r.poll(3); r.start(Kind::State,3); r.send(); r.ack(); r.restore(); r.s.blocks[0][0] = 3; r.poll(0);
      r.poll(3); r.now += 30; r.engine.tick(r.now); assert(r.io.relay); r.now += 1000; r.engine.tick(r.now); assert(r.io.writes == 2 && r.io.last.data[9] == 40); }
    { Rig r; r.ready(); r.start(Kind::State,0); r.send(); r.ack(); r.restore(); r.now += 10000; r.engine.tick(r.now);
      assert(r.engine.diagnostics().result == Result::BusLost && !r.engine.writable(r.now)); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::CoolSetpoint,2000,r.now)); r.engine.tick(r.now);
      r.poll(3); r.start(Kind::State,3); r.send(); r.ack(); r.restore();
      r.engine.set_connected(false); r.engine.set_connected(true); r.s.blocks[0][0] = 3; r.poll(0);
      r.poll(3); r.now += 30; r.engine.tick(r.now); assert(!r.io.relay && r.io.writes == 1); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::CoolSetpoint,2000,r.now)); r.engine.tick(r.now);
      r.poll(3); r.start(Kind::State,3); r.send(); r.now += 300; r.engine.tick(r.now); r.restore();
      r.s.blocks[0][0] = 3; r.poll(0); r.poll(3); r.now += 30; r.engine.tick(r.now);
      assert(!r.io.relay && r.io.writes == 1); }
}
void real_bus_capture() {
    IO io; Engine engine(io); engine.set_connected(true); engine.set_enabled(false);
    for (size_t i=0;i<sizeof(captured_bytes);++i) { engine.feed(captured_bytes[i],captured_ms[i]); engine.tick(captured_ms[i]); }
    const auto &s=engine.snapshot();
    assert(s.complete(captured_ms[sizeof(captured_bytes)-1],10000));
    assert(s.mode()==Mode::Off && s.target()==3100 && s.preset()==1);
    assert(engine.heat_target()==3100 && engine.cool_target()==0);
    assert(s.inlet()==2110 && s.outlet()==2220);
    assert(engine.crc_errors()==0 && engine.valid_frames()>40 && engine.ignored_frames()>=5);
    assert(!io.writes && !io.relay);
    Rig r; r.ready(); assert(r.engine.submit(Kind::State,0,r.now));
    Frame other; other.data={16,3,16,205,0,1,18,116}; other.size=8;
    other.data[3] ^= 1; other.size=6; append_crc(other);
    r.feed(other); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay && !r.io.writes);
    // A target response may coincidentally have a valid 8-byte prefix CRC.
    // Its byte-count length still wins; it must not be truncated as a request.
    Frame ambiguous; ambiguous.data={17,3,12,1,0,1}; ambiguous.size=6; append_crc(ambiguous);
    ambiguous.size=15; append_crc(ambiguous);
    size_t received=0;
    Parser parser{17,[](void *p,const Frame &f,Time) { assert(f.size==17); ++*static_cast<size_t *>(p); },&received};
    for (size_t i=0;i<ambiguous.size;++i) parser.feed(ambiguous.data[i],100+i);
    assert(received==1 && parser.errors()==0);
}
void direct_api() {
    Command command; Config config;
    assert(api_command("mode","heat",false,0,config,command) && command.kind==Kind::State && command.value==4);
    assert(api_command("preset","turbo",false,0,config,command) && command.kind==Kind::Preset && command.value==2);
    assert(api_command("heat_setpoint",nullptr,true,31.5,config,command) && command.value==3150);
    assert(api_command("cool_setpoint",nullptr,true,5,config,command) && command.kind==Kind::CoolSetpoint);
    assert(!api_command("mode","auto",false,0,config,command));
    assert(!api_command("mode",nullptr,true,4,config,command));
    assert(!api_command("heat_setpoint",nullptr,true,31.25,config,command));
    assert(!api_command("heat_setpoint",nullptr,true,61,config,command));
    assert(!api_command("heat_setpoint",nullptr,true,NAN,config,command));
    assert(!api_command("writes_enable",nullptr,true,1,config,command));
}
void power_on_sequence() {
    { Rig r; r.s.blocks[0][0]=4; r.ready();
      assert(r.engine.submit(Kind::HeatSetpoint,3150,r.now)); r.engine.tick(r.now);
      assert(r.engine.heat_target()==3150);
      r.start(Kind::State,4); r.send(); r.ack(); r.restore(); r.s.blocks[0][0]=5; r.poll(0);
      assert(r.engine.heat_target()==3150); r.poll(0); assert(r.engine.heat_target()==3150);
      r.poll(3); r.now+=30; r.engine.tick(r.now); r.now+=1000; r.engine.tick(r.now);
      r.ack(); r.restore(); r.poll(0);
      r.poll(3); r.now+=30; r.engine.tick(r.now); r.now+=1000; r.engine.tick(r.now);
      assert(r.io.writes==3 && r.io.last.data[7]==4 && r.io.last.data[9]==63); }
    for (uint16_t off : {2,4}) {
      Snapshot s=sample(); s.blocks[0][0]=0xdd00|off; Frame f;
      const auto selected=off==4 ? Mode::Heat : Mode::Cool;
      assert(encode(s,{Kind::PowerOn,int16_t(selected),0},{},f));
      assert(f.data[7]==1 && f.data[8]==off+1 && f.data[9]==0x3d && f.data[10]==0x7f);
      assert(!encode(sample(),{Kind::PowerOn,int16_t(selected),0},{},f));
      Rig r; r.s=s; r.ready(); assert(!r.engine.submit(Kind::PowerOn,int16_t(selected),r.now));
      r.start(Kind::State,4); r.send(); assert(r.io.last.data[7]==1 && r.io.last.data[8]==off+1);
      r.ack(); r.restore(); r.s.blocks[0][0]=off+1; r.poll(0);
      assert(r.engine.diagnostics().result==Result::Confirmed);
      r.poll(3); r.now+=30; r.engine.tick(r.now); assert(r.io.relay);
      r.now+=1000; r.engine.tick(r.now); assert(r.io.writes==2);
      assert(r.io.last.data[7]==0x86 && r.io.last.data[8]==5);
      r.ack(); r.restore(); r.s.blocks[0][0]=5; r.poll(0);
      assert(r.engine.diagnostics().confirmed==2 && r.engine.snapshot().mode()==Mode::Heat);
    }
    // Lost ACK reconciles the observed power state but never continues mode selection.
    { Rig r; r.s.blocks[0][0]=4; r.ready(); r.start(Kind::State,4); r.send();
      r.now+=300; r.engine.tick(r.now); r.restore(); r.s.blocks[0][0]=5; r.poll(0);
      r.poll(3); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay && r.io.writes==1); }
    // A failed power-on cannot advance to the mode command.
    { Rig r; r.s.blocks[0][0]=4; r.ready(); r.start(Kind::State,4); r.send(); r.ack(); r.restore(); r.poll(0);
      r.poll(3); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay && r.io.writes==1 && r.engine.diagnostics().result==Result::Mismatch); }
    { Rig r; r.s.blocks[0][0]=4; r.ready(); r.start(Kind::State,4); r.send(); r.ack(); r.restore();
      r.engine.set_connected(false); r.engine.set_connected(true); r.s.blocks[0][0]=5; r.poll(0);
      r.poll(3); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay && r.io.writes==1); }
}
void trailing_poll_window() {
    Frame tail; tail.data={16,3,16,205,0,1,18,116}; tail.size=8;
    { Rig r; r.ready(); r.start(Kind::State,4); r.now+=100; r.feed(request(0));
      assert(!r.io.relay && !r.io.writes && r.engine.phase()==Phase::Confirming);
      r.now+=1000; r.engine.tick(r.now); assert(!r.io.writes); }
    { Rig r; r.ready(); r.start(Kind::State,4); r.now+=100; r.feed(tail);
      assert(!r.io.relay && !r.io.writes && r.engine.phase()==Phase::Confirming); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,4,r.now));
      r.feed(tail); r.now+=29; r.engine.tick(r.now); assert(!r.io.relay);
      ++r.now; r.engine.tick(r.now); assert(r.io.relay && !r.io.writes);
      r.send(); r.ack(); r.restore(); r.s.blocks[0][0]=5; r.poll(0);
      assert(r.engine.diagnostics().result==Result::Confirmed); }
    // No prior correlated complete cycles, no new opportunity.
    { Rig r; r.feed(tail); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay); }
    // A partial or corrupt tail can never reopen the window.
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,4,r.now));
      for (size_t i=0;i<7;++i) r.engine.feed(tail.data[i],++r.now);
      r.now+=30; r.engine.tick(r.now); assert(!r.io.relay); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,4,r.now));
      auto bad=tail; bad.data[7]^=1; r.feed(bad); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay); }
    // Noise, another request or a repeated tail cancels eligibility.
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,4,r.now));
      r.engine.feed(0xff,++r.now); r.feed(tail); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,4,r.now));
      r.feed(tail); r.feed(request(0)); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,4,r.now));
      r.feed(tail); r.feed(tail); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay); }
    // The tail never extends the original 100ms R241 opportunity.
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,4,r.now));
      r.now+=70; r.feed(tail); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay); }
    { Rig r; r.ready(); assert(r.engine.submit(Kind::State,4,r.now));
      r.now+=101; r.feed(tail); r.now+=30; r.engine.tick(r.now); assert(!r.io.relay); }
    // Replay real task-drain timestamps with ticks during idle gaps. Queue once
    // complete polling is established. No transmission precedes isolation/settle.
    { IO io; Engine engine(io); engine.set_connected(true); engine.set_enabled(true);
      Time clock=captured_ms[0]; bool queued=false, isolated=false;
      for (size_t i=0;i<sizeof(captured_bytes) && !isolated;++i) {
          while (clock<captured_ms[i]) { engine.tick(++clock); if (io.relay) { isolated=true; break; } }
          if (isolated) break;
          engine.feed(captured_bytes[i],captured_ms[i]);
          if (!queued && engine.writable(clock)) { assert(engine.submit(Kind::State,4,clock)); queued=true; }
      }
      assert(queued && isolated && io.writes==0 && engine.phase()==Phase::Settling);
    }
}
int main() { encoding(); parsing(); transactions(); real_bus_capture(); direct_api(); trailing_poll_window(); power_on_sequence(); std::puts("All protocol, encoding, transaction, captured-bus and direct API scenarios passed"); }
