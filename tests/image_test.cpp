#include "image_policy.hpp"
#include <array>
#include <cassert>
#include <cstdio>
int main() {
    std::array<uint8_t,288> data{};
    data[0]=0xe9; data[12]=5; data[23]=1;
    data[32]=0x32; data[33]=0x54; data[34]=0xcd; data[35]=0xab;
    std::memcpy(data.data()+80,"HaierSAC3",10);
    assert(firmware::valid_prefix(data.data(),data.size()));
    assert(!firmware::valid_prefix(data.data(),287));
    data[12]=13; assert(!firmware::valid_prefix(data.data(),data.size())); // C6
    data[12]=5; data[80]='X'; assert(!firmware::valid_prefix(data.data(),data.size()));
    data[80]='H'; data[23]=0; assert(!firmware::valid_prefix(data.data(),data.size()));
    assert(firmware::valid_size(288,0x1f0000)); assert(firmware::valid_size(firmware::budget,0x1f0000));
    assert(!firmware::valid_size(firmware::budget+1,0x1f0000));
    assert(!firmware::valid_size(1024,512)); assert(!firmware::valid_size(287,0x1f0000));
    std::puts("OTA C3/project/hash-prefix and application/slot size policy passed");
}
