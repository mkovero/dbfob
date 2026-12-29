// PDM -> A-weighted energy. Portable C: the same file builds for the CH32V003 and for the host
// test (test/test_dsp.py), so what is tested is what ships.
#pragma once
#include <stdint.h>

// Full scale: an all-ones PDM stream decimates to +DSP_FS (and all-zeros to -DSP_FS). 2^18, the
// CIC's top 19 bits: the quiet-room signal is only a few LSB, so the low bits matter.
#define DSP_FS (1L << 18)
// A sample straight after the CIC at or above this counts as clipped (dsp_t.clip_n)
#define DSP_CLIP ((DSP_FS * 9) / 10)

typedef struct {
	// CIC order 4: integrators run at the bit rate (8 bits per call of the byte step), or with
	// DSP_CIC_2STAGE at the byte rate, after a stage-1 FIR (dsp.c)
	uint32_t i1, i2, i3, i4;
	uint32_t d1, d2, d3, d4;      // comb delays
	uint8_t phase;                // bytes into the current output sample (0..7)
#ifdef DSP_CIC_2STAGE
	uint8_t p1, p2, p3;           // the last three bytes, for stage 1 (dsp.c)
#endif
	// A-weighting: four first-order high-pass sections, then one correction biquad
	int32_t hx[4], hy[4], he[4];  // he: fed-back quantisation remainders (dsp.c)
	int32_t bx1, bx2, by1, by2;
#ifdef DSP_CWEIGHT
	uint8_t cw;                   // this measurement's weighting (DSP_W_*): dsp_weight_c at dsp_reset
#endif
	// results
	uint32_t skip;                // output samples still to discard (mic start-up, filter settling)
	uint32_t n;                   // samples accumulated
	uint64_t energy;              // sum of y^2
	int32_t peak;                 // largest |y| seen while accumulating
	int32_t pcm_peak;             // largest |x| straight after the CIC (before weighting)
	uint32_t clip_n;              // samples with |x| >= DSP_CLIP
#ifdef DSP_FEAT
	// Feature frames (make FEAT=1): every DSP_FEAT_N samples, dsp_frame() gets the frame's sums
	uint64_t f_a, f_d, f_x;       // A-weighted y^2, (x - x_prev)^2, x^2
	int32_t f_prev;
	uint32_t f_n, f_clip;
#endif
#ifdef DSP_DIAG
	// Diagnostic build (make DIAG=1): where the quiet-room floor lives. Set r128 after
	// dsp_reset for a 3 MHz PDM clock (R = 128, same output rate).
	uint8_t r128;
	int32_t dc;                   // DC estimate for the unweighted level, Q10
	int32_t lp[3][4];             // low-pass biquads on the weighted signal: x1 x2 y1 y2
	uint64_t e_lp8, e_lp2, e_z;   // energy of A below 8 kHz, A below 2 kHz, unweighted (> 20 Hz)
	int16_t *raw;                 // if set: the next raw_max CIC outputs (centred, before weighting)
	uint16_t raw_n, raw_max;
#endif
} dsp_t;

#define DSP_MS_FRAC 8             // fraction bits of the mean square in the level calculation

void dsp_reset(dsp_t *d, uint32_t skip_samples);
#ifdef DSP_CWEIGHT
// B1: the weighting of the measurements that start from now on (dsp_reset takes it), DSP_W_*.
// C keeps the two 20.6 Hz high-pass sections and swaps the correction biquad (filters.h).
// A measurement keeps the weighting it started with, so this may change at any time.
// TREBLE is no weighting but the hunter's band: a high-pass at 4 kHz (filters.h), up to about 11 kHz.
enum { DSP_W_A, DSP_W_C, DSP_W_TREBLE };
extern volatile uint8_t dsp_weight_c;
#endif
// Feed PDM bytes, MSB first in time. Any length; state carries across calls.
void dsp_feed(dsp_t *d, const uint8_t *buf, uint32_t len);
#ifdef DSP_FEAT
#define DSP_FEAT_N 64             // samples per feature frame: 2.7 ms
void dsp_frame(uint64_t a, uint64_t d, uint64_t x, uint32_t clip);   // the application's
#endif
#ifdef DSP_PCM
// Audio out (make PCM=1): every sample after the settling skip, after the A-weighting's four
// high-pass sections (before its correction biquad), +-DSP_FS, from the DMA ISR. The application's.
void dsp_pcm(int32_t x);
#endif
// A-weighted level relative to a full-scale sine (amplitude DSP_FS), in dB Q8: a full-scale
// 1 kHz sine reads 0. Returns INT32_MIN if nothing was accumulated.
int32_t dsp_level_dbfs_q8(const dsp_t *d);

// Mean square of the weighted signal, with DSP_MS_FRAC fraction bits (0 if nothing accumulated),
// and its level in dBFS Q8. Mean squares can be averaged (the dosimeter) before taking the level.
#define DSP_MS_FS (1ULL << (35 + DSP_MS_FRAC))   // a full-scale sine's mean square
uint64_t dsp_mean_square(const dsp_t *d);
int32_t dsp_ms_dbfs_q8(uint64_t ms);

#ifdef DSP_CWEIGHT
// B1's weighted and treble hunters: the level of what was accumulated since the last call (or dsp_reset), in
// dBFS Q8 (INT32_MIN if nothing), then the accumulators (n, energy, peak) start again while the
// filters keep running. Call it with the DMA interrupt masked, or from the interrupt itself.
int32_t dsp_take_dbfs_q8(dsp_t *d);
#endif

#ifdef DSP_DIAG
enum { DSP_DIAG_LP8, DSP_DIAG_LP2, DSP_DIAG_Z };
int32_t dsp_diag_dbfs_q8(const dsp_t *d, int which);
#endif

// Exposed for the test: 10*log10(x) in Q8 for x >= 1
int32_t dsp_db10_q8(uint64_t x);
