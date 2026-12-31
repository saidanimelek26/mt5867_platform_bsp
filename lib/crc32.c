#include "libc.h"

static const uint32_t crc32_nib[16] = {
    0x00000000U, 0x1DB71064U, 0x3B6E20C8U, 0x26D930ACU,
    0x76DC4190U, 0x6B6B51F4U, 0x4DB26158U, 0x5005713CU,
    0xEDB88320U, 0xF00F9344U, 0xD6D6A3E8U, 0xCB61B38CU,
    0x9B64C2B0U, 0x86D3D2D4U, 0xA00AE278U, 0xBDBDF21CU,
};

uint32_t crc32_calc(uint32_t seed, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = seed ^ 0xFFFFFFFFU;
    size_t i;

    for (i = 0U; i < len; ++i) {
        crc = crc32_nib[(crc ^ p[i]) & 0x0FU] ^ (crc >> 4);
        crc = crc32_nib[(crc ^ (p[i] >> 4)) & 0x0FU] ^ (crc >> 4);
    }
    return crc ^ 0xFFFFFFFFU;
}
