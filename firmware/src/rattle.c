// See rattle.h. Step for step the model in tools/rattle_fw.py (run, feats).
#include "rattle.h"
#include "rattle_coef.h"
#include "dsp.h"

rattle_t rattle;

void rattle_reset(void)
{
	uint8_t *p = (uint8_t *)&rattle;
	for (uint32_t k = 0; k < sizeof rattle; k++) p[k] = 0;
}

uint64_t rattle_take(void)
{
	uint64_t e = rattle.removed;
	rattle.removed = 0;
	return e;
}

// 2^(l / 65536) by whole doublings and a quadratic on the fraction (within 0.3 %)
uint64_t rattle_undb(int32_t q8)
{
	if (q8 < 0) return 0;                                     // under one unit of energy
	uint32_t l = (uint32_t)(((uint64_t)q8 * 21771) >> 8);     // log2 in Q16: q8 / (256 * 3.0103) * 65536
	uint32_t ip = l >> 16, fr = l & 0xFFFF;
	// 2^f ~ 1 + f (0.6565 + 0.3435 f), Q16
	uint32_t m = 65536 + (uint32_t)(((uint64_t)fr * (43025 + (uint32_t)(((uint64_t)fr * 22511) >> 16))) >> 16);
	if (ip >= 47) return UINT64_MAX;
	return ((uint64_t)m << ip) >> 16;
}

// One band: its 2nd-order section over the window from rest. Direct form I in Q14: the products
// can pass 31 bits, but the true sum (y << 14, |y| < 2^16) fits, so unsigned wrap-around is
// harmless, as in dsp.c's biquad. Rounded, not truncated: the 700 Hz low-pass has a DC gain of
// 32, so truncation's -0.5 LSB bias became a -16 LSB offset that outweighed a quiet window.
static uint64_t band_energy(const int16_t *w, const int32_t *c)
{
	int32_t x1 = 0, x2 = 0, y1 = 0, y2 = 0;
	uint64_t e = 0;
	for (uint32_t i = 0; i < RATTLE_WIN; i++) {
		int32_t x = w[i];
		uint32_t acc = (uint32_t)x * c[0] + (uint32_t)x1 * c[1] + (uint32_t)x2 * c[2]
		             - (uint32_t)y1 * c[3] - (uint32_t)y2 * c[4];
		int32_t y = (int32_t)(acc + (1u << (RATTLE_SOS_Q - 1))) >> RATTLE_SOS_Q;
		x2 = x1; x1 = x; y2 = y1; y1 = y;
		e += (uint32_t)y * (uint32_t)y;
	}
	return e + 1;
}

// The window scaled to its peak, so that its loudest sample takes 14-15 bits: a quiet onset
// keeps its resolution (x / 8 left one a few LSB, where the filters' rounding decided), and the
// band shares do not depend on the scale.
// buf[(s0 + i) & mask] for i < RATTLE_WIN: the ring itself, or a plain window (mask all ones)
static int judge(const int32_t *buf, uint32_t s0, uint32_t mask, int32_t *share_q8, int32_t *score_q16)
{
	static int16_t w[RATTLE_WIN];
	uint32_t peak = 0;
	for (uint32_t i = 0; i < RATTLE_WIN; i++) {
		int32_t v = buf[(s0 + i) & mask];
		uint32_t a = v < 0 ? -(uint32_t)v : (uint32_t)v;
		if (a > peak) peak = a;
	}
	int sh = 0, up = 0;
	while ((peak >> sh) > 32767) sh++;
	while (peak && (peak << (up + 1)) <= 32767) up++;
	for (uint32_t i = 0; i < RATTLE_WIN; i++) {
		int32_t v = buf[(s0 + i) & mask];
		w[i] = (int16_t)(sh ? v >> sh : v * (1 << up));
	}
	uint64_t e[RATTLE_NB], sum = 0;
	for (int b = 0; b < RATTLE_NB; b++) { e[b] = band_energy(w, rattle_sos[b]); sum += e[b]; }
	int32_t ds = dsp_db10_q8(sum), s = 0;
	for (int b = 0; b < RATTLE_NB; b++) {
		int32_t sh = dsp_db10_q8(e[b]) - ds;
		if (share_q8) share_q8[b] = sh;
		s += rattle_w[b] * sh;
	}
	if (score_q16) *score_q16 = s;
	return s > RATTLE_C_Q16;
}

int rattle_judge(const int32_t *win, int32_t *share_q8, int32_t *score_q16)
{
	return judge(win, 0, ~0u, share_q8, score_q16);
}

// The window for an event starting at frame f, straight out of the ring
static int rattle_event(uint32_t f)
{
	return judge(rattle.x, (f - RATTLE_PRE) * RATTLE_F, RATTLE_RING - 1, 0, 0);
}

static int32_t level_q8(uint64_t e) { return e ? dsp_db10_q8(e) : 0; }

uint32_t rattle_poll(void)
{
	rattle_t *r = &rattle;
	uint32_t done = 0;
	const uint32_t ahead = RATTLE_WIN / RATTLE_F - RATTLE_PRE;   // frames after f the window needs
	for (;;) {
		uint32_t nf = r->nf;
		if (nf - r->f > RATTLE_FQ - 2) {
			// Fallen so far behind that the frame energies have moved on (the period's own work
			// holds the main loop up): skip ahead, those frames count as they are (`lost`).
			r->lost += nf - ahead - r->f;
			r->f = nf - ahead;
			r->in_ev = 0;
		}
		if (nf - r->f < ahead) break;
		uint32_t f = r->f;
		uint64_t e = r->fe[f & (RATTLE_FQ - 1)];
		int32_t la = level_q8(e);
		if (f == 0) { r->ref_q8 = la; r->f++; done++; continue; }
		if (r->in_ev) {
			if (r->ev_left && la > r->ev_ref_q8 + 3 * 256) {
				r->ev_left--;
				if (r->ev_rattle) {
					uint64_t re = rattle_undb(r->ev_ref_q8);
					if (e > re) r->removed += e - re;
				}
				r->f++; done++;
				continue;
			}
			r->in_ev = 0;                                     // the event is over: this frame afresh
		}
		if (f >= 8 && la > r->ref_q8 + RATTLE_THR_Q8) {
			r->in_ev = 1;
			r->ev_start = f;
			r->ev_left = RATTLE_MAX_EV;
			r->ev_ref_q8 = r->ref_q8;
			// The window is frames f - PRE .. f + 6 of the samples; the ring holds the last 15 whole
			// frames, and the interrupt goes on writing while the window is read: with a margin
			// of 2. A judgement takes about 20 ms (7 frames) at 12 MHz, so events that come close
			// together find the main loop behind; those too late are counted as real.
			if (nf - f <= RATTLE_RING / RATTLE_F - RATTLE_PRE - 3) r->ev_rattle = (uint8_t)rattle_event(f);
			else { r->ev_rattle = 0; r->late++; }
			r->events++;
			r->rattles += r->ev_rattle;
			continue;                                         // the onset frame is the event's first
		}
		r->ref_q8 += la > r->ref_q8 ? RATTLE_STEP_Q8 : -RATTLE_STEP_Q8;
		r->f++; done++;
	}
	return done;
}
