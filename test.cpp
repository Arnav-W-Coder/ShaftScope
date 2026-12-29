#include "stream.hpp"
#include "spectrum.hpp"
#include <cassert>
#include <iostream>

struct FakeBus {
    std::array<uint8_t, 256> registers{};
    void exchange(uint8_t* msg, unsigned size) {
        if (msg[0]==0xf2) {
            assert(size==7);
            uint8_t bytes[]{0xff,0xff,0x00,0x01,0x00,0xf0};
            std::copy_n(bytes,6,msg+1);
        } else if (msg[0]&0x80) {
            msg[1] = registers[msg[0]&63];
        } else {
            registers[msg[0]] = msg[1];
        }
    }
};

void rejects(auto action) {
    try { action(); }
    catch (const std::runtime_error&) { return; }
    throw std::logic_error("Expected rejection");
}

int main() {
    Ring<2> ring;
    Sample s{};
    assert(ring.push({1,0,0}) && ring.push({2,0,0}));
    rejects([&]{ ring.push({}); });
    assert(ring.pop(s) && s[0]==1);
    assert(ring.push({3,0,0}));
    ring.close();
    assert(ring.pop(s) && s[0]==2);
    assert(ring.pop(s) && s[0]==3);
    assert(!ring.pop(s) && !ring.push({}));
    FakeBus bus;
    Accelerometer<FakeBus> sensor(bus);
    rejects([&]{ sensor.start(); });
    bus.registers[0]=0xe5;
    sensor.start();
    assert(bus.registers[0x2c]==0x0d && bus.registers[0x31]==11);
    assert(bus.registers[0x38]==128 && bus.registers[0x2d]==8);
    bus.registers[0x39]=32;
    rejects([&]{ sensor.pending(); });
    bus.registers[0x39]=5;
    assert(sensor.pending()==5);
    auto axes = sensor.next();
    assert(axes[0]==-.0039 && axes[1]==256*.0039 && axes[2]==-4096*.0039);
    sensor.stop();
    assert(!bus.registers[0x2d]);
    rejects([]{ analyze({}); });
    std::vector<Sample> signal(block*2, {0,0,1});
    assert(band(analyze(signal),0,400)==0);
    for (unsigned i=0; i<signal.size(); ++i) {
        signal[i][0] = .3*sin(tau*50*i/rate);
        signal[i][1] = .4*cos(tau*50*i/rate);
    }
    auto p = analyze(signal);
    assert(fabs(band(p,50)-.5/sqrt(2.))<1e-9);
    assert(band(p,100)<1e-10);
    std::cout << "Sensor and spectral tests passed\n";
}
