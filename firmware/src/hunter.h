// Hunter mode's ultrasound level: one block of PDM at 4.5 MHz -> dBFS in about 22-62 kHz.
// Portable C, host-tested by test/test_hunter.py against tools/design_hunter.py.
#pragma once
#include <stdint.h>

// Level of the block's 22-62 kHz band relative to a full-scale sine, in dB Q8, from the PDM
// bytes (MSB first in time). The first `skip` output samples (281,250 S/s) are left out while
// the filters settle. INT32_MIN if nothing is left.
int32_t hunter_level_q8(const uint8_t *pdm, uint32_t n_bytes, uint32_t skip);
