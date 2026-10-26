#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace firmware {
constexpr size_t budget=1677721, prefix_size=288;
inline bool valid_size(size_t bytes,size_t slot_size) { return bytes>=prefix_size && bytes<=budget && bytes<=slot_size; }
inline bool valid_prefix(const uint8_t *data,size_t size) {
    // ESP image header (24), first segment header (8), app descriptor (256).
    // chip_id=5 is ESP32-C3; project_name starts 48 bytes into the descriptor.
    return size>=prefix_size && data[0]==0xe9 && data[12]==5 && data[13]==0 && data[23]==1 &&
        data[32]==0x32 && data[33]==0x54 && data[34]==0xcd && data[35]==0xab &&
        std::memcmp(data+80,"HaierSAC3\0",10)==0;
}
}
