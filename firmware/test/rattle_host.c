// Host side of test_rattle.py: feeds rattle.c samples and their A-weighted energies, as dsp.c's
// sample() would, and polls it once a frame, as the firmware's main loop at least does.
#include <stdint.h>
#include "rattle.h"

void feed(const int32_t *x, const uint64_t *e, uint32_t n, uint64_t *removed, uint32_t *counts)
{
	rattle_reset();
	uint64_t rm = 0;
	for (uint32_t i = 0; i < n; i++) {
		rattle_isr(x[i], e[i]);
		if (!(i & 63)) { rattle_poll(); rm += rattle_take(); }
	}
	rattle_poll();
	rm += rattle_take();
	*removed = rm;
	counts[0] = rattle.events; counts[1] = rattle.rattles; counts[2] = rattle.lost;
}

int judge(const int32_t *w, int32_t *share, int32_t *score) { return rattle_judge(w, share, score); }
uint64_t undb(int32_t q8) { return rattle_undb(q8); }
