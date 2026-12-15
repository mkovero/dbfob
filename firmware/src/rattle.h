// Key-rattle filter for the dosimeter (B1): keys knocking on the case make the case and board ring
// at 0.3-5 kHz, so the fob hears them far louder than its wearer does. This finds those events and
// takes their excess energy off the dose. Designed on recordings through the fob
// (tools/rattle_fw.py, which this file follows step for step; firmware/README.md has the numbers).
//
// Two halves:
//   rattle_isr()  per sample, from the DSP in the DMA interrupt (dsp.c, DSP_RATTLE): keeps the
//                 last RATTLE_RING samples of x and each 64-sample frame's A-weighted energy.
//   rattle_poll() in the main loop: follows the frames a few behind, tracks a reference level,
//                 and judges each event once, from the band shares of a 512-sample window. The
//                 energy it takes off adds up in rattle.removed, in the DSP's energy units.
// The filtering runs outside the interrupt: at 12 MHz the DSP already takes 61 % of the CPU.
#pragma once
#include <stdint.h>

#define RATTLE_RING 1024          // samples, a power of two: 16 frames
#define RATTLE_FQ   32            // frame energies queued, a power of two
#define RATTLE_F    64            // samples per frame: 2.7 ms

typedef struct {
	// written by the interrupt
	int32_t x[RATTLE_RING];       // x as the DSP has it after its high-pass sections, +-2^18
	uint64_t fe[RATTLE_FQ];       // frame energies
	uint64_t acc;                 // the current frame's energy so far
	volatile uint32_t ns, nf;     // samples and frames written
	// the main loop's
	uint32_t f;                   // the next frame to look at
	int32_t ref_q8;               // reference level, dB Q8 of a frame energy
	uint32_t ev_start, ev_left;   // the current event: first frame, frames it may still run
	int32_t ev_ref_q8;            // the reference held during it
	uint8_t in_ev, ev_rattle;
	uint64_t removed;             // energy taken off since rattle_take()
	uint32_t events, rattles, lost, late;   // late: events the ring had moved past, not judged   // counts, for the log line
} rattle_t;

extern rattle_t rattle;

void rattle_reset(void);
// Judge the frames that are ready; returns how many it looked at.
uint32_t rattle_poll(void);
// The energy taken off since the last call (and clear it).
uint64_t rattle_take(void);
// The judgement alone (also for the model and the host test): band shares of RATTLE_WIN samples
// of x, the score (Q16) and the verdict.
int rattle_judge(const int32_t *win, int32_t *share_q8, int32_t *score_q16);
// 10^(q8 / 2560): a level in dB Q8 back to an energy
uint64_t rattle_undb(int32_t q8);

static inline void rattle_isr(int32_t x, uint64_t e)
{
	rattle_t *r = &rattle;
	r->x[r->ns & (RATTLE_RING - 1)] = x;
	r->acc += e;
	if (!(++r->ns & (RATTLE_F - 1))) {
		r->fe[r->nf & (RATTLE_FQ - 1)] = r->acc;
		r->acc = 0;
		r->nf++;
	}
}
