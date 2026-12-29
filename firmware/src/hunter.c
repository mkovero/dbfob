// See hunter.h. Runs on a captured block, not in the DMA interrupt: at 72 MHz a block of 8 KB
// (14.6 ms of sound) takes a few milliseconds more than that to process, which is fine for an
// indicator that updates a few times a second.
#pragma GCC optimize("O2")
#include "hunter.h"
#include "hunter_tables.h"
#include "dsp.h"

int32_t hunter_level_q8(const uint8_t *pdm, uint32_t n_bytes, uint32_t skip)
{
	int32_t x1[HUNT_NSOS] = { 0 }, x2[HUNT_NSOS] = { 0 }, y1[HUNT_NSOS] = { 0 }, y2[HUNT_NSOS] = { 0 };
	uint64_t energy = 0;
	uint32_t count = 0;
	for (uint32_t last = HUNT_NB - 1; last < n_bytes; last += 2) {
		// CIC: the output whose window ends with byte `last`
		int32_t y = 0;
		for (int m = 0; m < HUNT_NB; m++) y += hunt_cic[m][pdm[last - m]];
		int32_t x = 2 * y - (1 << 24);
		for (int s = 0; s < HUNT_NSOS; s++) {
			const int32_t *c = hunt_sos[s];
			int64_t acc = (int64_t)c[0] * x + (int64_t)c[1] * x1[s] + (int64_t)c[2] * x2[s] -
			              (int64_t)c[3] * y1[s] - (int64_t)c[4] * y2[s];
			int32_t o = (int32_t)(acc >> HUNT_Q);
			x2[s] = x1[s]; x1[s] = x; y2[s] = y1[s]; y1[s] = o;
			x = o;
		}
		if (skip) { skip--; continue; }
		energy += (uint64_t)((int64_t)x * x);
		count++;
	}
	if (!count || !energy) return INT32_MIN;
	// mean square over a full-scale sine's (2^48 / 2)
	return dsp_db10_q8(energy) - dsp_db10_q8(count) - dsp_db10_q8(1ULL << 47);
}
