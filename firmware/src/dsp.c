// See dsp.h. Written for the CH32V003 (RV32EC, no multiplier): every multiply in the per-sample
// path is by a compile-time constant, which GCC turns into shifts and adds, except the one
// runtime multiply that squares each sample.
// -O2, not the project's -Os: at -Os GCC calls the software __mulsi3 for every multiply by a
// constant (9 per sample, ~half the CPU); at -O2 it emits shifts and adds. -O3 unrolls and is
// worse again. Checked by tools/check_hotpath.sh on the linked firmware.
#pragma GCC optimize("O2")
#include "dsp.h"
#include "filters.h"
#ifdef DSP_RATTLE
#include "rattle.h"
#endif

// Closed form of four integrators stepped over 8 input bits x0..x7 (x0 first):
//   i4 += 8 i3 + 36 i2 + 120 i1 + W4[b]
//   i3 += 8 i2 + 36 i1 + W3[b]
//   i2 += 8 i1 + W2[b]
//   i1 += W1[b]
// Wk[b] counts the paths from each set bit to the end of the byte through k integrators; the
// tables are generated (const, in flash) by tools/design_filters.py.
#include "cic_tables.h"

#ifdef DSP_CWEIGHT
volatile uint8_t dsp_weight_c;
#endif

void dsp_reset(dsp_t *d, uint32_t skip_samples)
{
	uint8_t *p = (uint8_t *)d;
	for (uint32_t k = 0; k < sizeof(*d); k++) p[k] = 0;
	d->skip = skip_samples;
#ifdef DSP_CWEIGHT
	d->cw = dsp_weight_c;
#endif
}

// One first-order high-pass section: zero at DC, pole P (Q13), as y = y1 + (x - x1) - y1 (1 - P):
// the product y1 * (8192 - P) is small (k = 45..1470), so it fits 32 bits at the 2^18 scale.
// Error feedback: the shift's remainder is carried into the next sample. A plain shift left a
// -0.5 LSB bias per section (a DC of ~-3 LSB at the output, 4 dB of the quiet-room floor) and its
// noise is amplified ~90x by the 20.6 Hz poles; rounding instead gets stuck at +-1 LSB on idle input.
#define HP(k, P) do { \
	int32_t t_ = d->hy[k] * (8192 - (P)) + d->he[k]; \
	d->he[k] = t_ & ((1 << FILT_Q) - 1); \
	int32_t y_ = d->hy[k] + x - d->hx[k] - (t_ >> FILT_Q); \
	d->hx[k] = x; d->hy[k] = y_; x = y_; } while (0)

#ifdef DSP_TEST_HOOK
void dsp_test_cic(uint32_t cic);          // host test: sees every raw CIC output
void dsp_test_sample(dsp_t *d, uint32_t cic);   // host test: one CIC output straight into the filters
#endif

// s^2 for s < 2^16 without a multiplier: s = 256 a + b, 2ab = ((a + b)^2 - (a - b)^2) / 2.
// Four table reads instead of ~130 instructions of software __mulsi3.
static inline uint32_t square(uint32_t s)
{
#ifdef __riscv_mul
	return s * s;                              // B1's L103 has the multiplier: 6 % of the DSP's time
#endif
	uint32_t a = s >> 8, b = s & 255;
	uint32_t m = a > b ? a - b : b - a;
	return (SQ[a] << 16) + ((SQ[a + b] - SQ[m]) << 7) + SQ[b];
}

// Add v^2 to an energy sum: exact below 2^16 (everything up to ~-12 dBFS), then |v| / 4 or
// |v| / 16 squared (rounded); |v| is clamped below 2^20.
static inline void add_sq(uint64_t *e, int32_t v)
{
	uint32_t a = v < 0 ? -v : v;
	if (a < (1 << 16)) *e += square(a);
	else if (a < (1 << 18)) *e += (uint64_t)square((a + 2) >> 2) << 4;
	else *e += (uint64_t)square(a < (1 << 20) ? (a + 8) >> 4 : 0xFFFF) << 8;
}

#ifdef DSP_DIAG
// Butterworth low-pass biquad, Q12, direct form I, plain shift as for the main biquad. s: x1 x2 y1 y2.
static inline int32_t lp_bq(int32_t *s, int32_t x, int32_t b0, int32_t b1, int32_t b2, int32_t a1, int32_t a2)
{
	// Saturate input and output so the true result always fits 32 bits. Without this the mic's
	// start-up transient overflowed the filters on board 1 and they never recovered (131.6 dBA).
	x = x > (1 << 18) ? (1 << 18) : x < -(1 << 18) ? -(1 << 18) : x;
	uint32_t acc = (uint32_t)x * b0 + (uint32_t)s[0] * b1 + (uint32_t)s[1] * b2
	             - (uint32_t)s[2] * a1 - (uint32_t)s[3] * a2;
	int32_t y = (int32_t)acc >> 12;
	y = y > (1 << 18) ? (1 << 18) : y < -(1 << 18) ? -(1 << 18) : y;
	s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = y;
	return y;
}
#endif

static inline void sample(dsp_t *d, uint32_t cic)
{
#ifdef DSP_TEST_HOOK
	dsp_test_cic(cic);
#endif
	// CIC output is 0..2^24 for 0..100 % ones; centre and scale to +-DSP_FS (2^18). The quiet-room
	// signal is only a few LSB at this scale, so every bit kept here counts (>> 7 cost ~5 dB of floor).
#ifdef DSP_DIAG
	int32_t x = d->r128 ? ((int32_t)cic - (1L << 27)) >> 9 : ((int32_t)cic - (1L << 23)) >> 5;
#else
	int32_t x = ((int32_t)cic - (1L << 23)) >> 5;
#endif
	int32_t ax = x < 0 ? -x : x;
#ifdef DSP_DIAG
	// unweighted: x minus a DC estimate (Q10), fast (~60 Hz) while settling, then slow (~4 Hz).
	// Not the HP sections' output: their truncation leaves ~90 LSB of DC that the later sections
	// remove, which would read as -54 dBFS here.
	d->dc += (x * 1024 - d->dc) >> (d->skip ? 6 : 10);
	int32_t z = x - (d->dc >> 10);
#endif
	HP(0, HP_P0);
	HP(1, HP_P1);
	// Correction biquad, direct form I, Q12. Products can exceed 31 bits, but the true result
	// (y << BQ_Q, |y| < 2^19) fits: unsigned wrap-around makes the intermediate overflow harmless.
	// A plain shift here, no error feedback: its poles sit near z = -0.86, where feedback's noise
	// zero at DC doubles the noise instead, and it held a +-1 LSB Nyquist limit cycle on constant
	// input. The shift's bias is only -0.2 LSB through this section.
	uint32_t acc;
#ifdef DSP_CWEIGHT
	// C: no 107.7 and 737.9 Hz sections, and its own biquad (DC gain about 1, so the same headroom)
	if (d->cw == DSP_W_TREBLE) {
		// The hunter's treble band: two high-pass biquads. The first keeps its state (x1 x2 y1 y2)
		// where A has its third and fourth sections. Both round: the band's quiet floor is about an LSB.
		uint32_t t = (uint32_t)x * T1_B0 + (uint32_t)d->hx[2] * T1_B1 + (uint32_t)d->hx[3] * T1_B2
		           - (uint32_t)d->hy[2] * T1_A1 - (uint32_t)d->hy[3] * T1_A2 + (1u << (BQ_Q - 1));
		d->hx[3] = d->hx[2]; d->hx[2] = x;
		x = (int32_t)t >> BQ_Q;
		d->hy[3] = d->hy[2]; d->hy[2] = x;
		acc = (uint32_t)x * T2_B0 + (uint32_t)d->bx1 * T2_B1 + (uint32_t)d->bx2 * T2_B2
		    - (uint32_t)d->by1 * T2_A1 - (uint32_t)d->by2 * T2_A2 + (1u << (BQ_Q - 1));
	} else if (d->cw)
		acc = (uint32_t)x * CBQ_B0 + (uint32_t)d->bx1 * CBQ_B1 + (uint32_t)d->bx2 * CBQ_B2
		    - (uint32_t)d->by1 * CBQ_A1 - (uint32_t)d->by2 * CBQ_A2;
	else
#endif
	{
		HP(2, HP_P2);
		HP(3, HP_P3);
		acc = (uint32_t)x * BQ_B0 + (uint32_t)d->bx1 * BQ_B1 + (uint32_t)d->bx2 * BQ_B2
		    - (uint32_t)d->by1 * BQ_A1 - (uint32_t)d->by2 * BQ_A2;
	}
	int32_t y = (int32_t)acc >> BQ_Q;
	d->bx2 = d->bx1; d->bx1 = x;
	d->by2 = d->by1; d->by1 = y;
#ifdef DSP_DIAG
	// 4th-order Butterworth at 8 kHz, 2nd-order at 2 kHz (fs 23,437.5, scipy butter, Q12)
	int32_t y8 = lp_bq(d->lp[0], y, 1039, 2078, 1039, 2504, 517);
	y8 = lp_bq(d->lp[1], y8, 4096, 8192, 4096, 3366, 2104);
	int32_t y2 = lp_bq(d->lp[2], y, 211, 422, 211, -5174, 1922);
#endif
	if (d->skip) { d->skip--; return; }
#ifdef DSP_PCM
	dsp_pcm(x);
#endif
#ifdef DSP_DIAG
	if (d->raw && d->raw_n < d->raw_max)
		d->raw[d->raw_n++] = (int16_t)(z > 32767 ? 32767 : z < -32767 ? -32767 : z);
	add_sq(&d->e_lp8, y8);
	add_sq(&d->e_lp2, y2);
	add_sq(&d->e_z, z);
#endif
	if (ax > d->pcm_peak) d->pcm_peak = ax;
	if (ax >= DSP_CLIP) d->clip_n++;
#ifdef DSP_FEAT
	{
		int32_t dx = x - d->f_prev;
		d->f_prev = x;
		add_sq(&d->f_d, dx);
		add_sq(&d->f_x, x);
		add_sq(&d->f_a, y);
		if (ax >= DSP_CLIP) d->f_clip++;
		if (++d->f_n == DSP_FEAT_N) {
			dsp_frame(d->f_a, d->f_d, d->f_x, d->f_clip);
			d->f_a = d->f_d = d->f_x = 0; d->f_n = d->f_clip = 0;
		}
	}
#endif
	int32_t a = y < 0 ? -y : y;
	if (a > d->peak) d->peak = a;
	// Exact squares up to ~-12 dBFS (see add_sq): squaring |y| >> 2 everywhere put the quiet-room
	// floor at about -92 dBFS.
#ifdef DSP_RATTLE
	uint64_t e0 = d->energy;
	add_sq(&d->energy, y);
	rattle_isr(x, d->energy - e0);       // x as PCM=1 streams it: after the high-pass sections
#else
	add_sq(&d->energy, y);
#endif
	d->n++;
}

#ifdef DSP_TEST_HOOK
void dsp_test_sample(dsp_t *d, uint32_t cic) { sample(d, cic); }
#endif

#ifdef DSP_CIC_2STAGE
// Two stages, the same output to the bit: H64(z) = H8(z) H8(z^8), where Hr is the order-4 CIC
// (1 - z^-r)^4 / (1 - z^-1)^4. Stage 1, H8 over the bits, is a 29-tap FIR whose output once per
// byte depends on the last four bytes: four table reads (Ck, generated by tools/design_filters.py,
// 2 KB of flash). Stage 2, H8(z^8), is the order-4 CIC at the byte rate: the four integrators
// below, and comb() once per output sample, as before. Integer arithmetic, so the output is the
// same to the bit (test/test_dsp.py). On board 1 at 24 MHz, with the fast path unrolled: 2480
// cycles per 64-byte block, against 3405 for the closed form (both with the hardware multiply).
// p1..p3 hold the last three bytes as table offsets (b << 1), so each byte is shifted once.
#define CT(t, o) (*(const uint16_t *)((const uint8_t *)(t) + (o)))
#define CIC_BYTE(b) do { \
	uint32_t o_ = (uint32_t)(b) << 1; \
	i1 += CT(C0, o_) + CT(C1, p1) + CT(C2, p2) + CT(C3, p3); \
	p3 = p2; p2 = p1; p1 = o_; \
	i2 += i1; i3 += i2; i4 += i3; } while (0)
#else
// One byte of the order-4 CIC in closed form (see the tables above).
#define CIC_BYTE(b) do { \
	i4 += (i3 << 3) + (i2 << 5) + (i2 << 2) + (i1 << 7) - (i1 << 3) + W4[b]; \
	i3 += (i2 << 3) + (i1 << 5) + (i1 << 2) + W3[b]; \
	i2 += (i1 << 3) + W2[b]; \
	i1 += W1[b]; } while (0)
#endif

static inline uint32_t comb(dsp_t *d, uint32_t i4)
{
	uint32_t c1 = i4 - d->d1; d->d1 = i4;
	uint32_t c2 = c1 - d->d2; d->d2 = c1;
	uint32_t c3 = c2 - d->d3; d->d3 = c2;
	uint32_t c4 = c3 - d->d4; d->d4 = c3;
	return c4;
}

void dsp_feed(dsp_t *d, const uint8_t *buf, uint32_t len)
{
	uint32_t i1 = d->i1, i2 = d->i2, i3 = d->i3, i4 = d->i4;
	uint8_t phase = d->phase;
#ifdef DSP_CIC_2STAGE
	uint32_t p1 = (uint32_t)d->p1 << 1, p2 = (uint32_t)d->p2 << 1, p3 = (uint32_t)d->p3 << 1;
#endif
	const uint8_t *end = buf + len;
#ifdef DSP_DIAG
	const int bps = d->r128 ? 16 : 8;        // bytes per output sample
#else
	const int bps = 8;
#endif
	// Fast path, which is every call from the DMA ISR (64-byte halves): whole output samples of
	// 8 bytes each, no per-byte phase bookkeeping.
	if (!phase) {
		while (end - buf >= bps) {
#if defined DSP_CIC_2STAGE && !defined DSP_DIAG
			// unrolled: the history rotation p3 <- p2 <- p1 becomes register renaming
#pragma GCC unroll 8
#endif
			for (int k = 0; k < bps; k++) { uint8_t b = buf[k]; CIC_BYTE(b); }
			buf += bps;
			sample(d, comb(d, i4));
		}
	}
	for (; buf < end; buf++) {               // anything else, byte by byte
		uint8_t b = *buf;
		CIC_BYTE(b);
		if (++phase == bps) { phase = 0; sample(d, comb(d, i4)); }
	}
	d->i1 = i1; d->i2 = i2; d->i3 = i3; d->i4 = i4;
	d->phase = phase;
#ifdef DSP_CIC_2STAGE
	d->p1 = (uint8_t)(p1 >> 1); d->p2 = (uint8_t)(p2 >> 1); d->p3 = (uint8_t)(p3 >> 1);
#endif
}

// 10*log10(x) in Q8, integer only. log2 by leading-bit position plus 12 rounds of
// square-and-compare on a Q15 mantissa; 10*log10(2) = 3.0103.
int32_t dsp_db10_q8(uint64_t x)
{
	if (!x) return INT32_MIN;
	int32_t e = 63;
	while (!(x >> e)) e--;
	// mantissa m in [1, 2) as Q15
	uint32_t m = e >= 15 ? (uint32_t)(x >> (e - 15)) : (uint32_t)(x << (15 - e));
	int32_t frac = 0;                          // Q12 fraction of log2
	for (int bit = 11; bit >= 0; bit--) {
		m = (m * m + (1u << 14)) >> 15;        // square (rounded): log2 doubles
		if (m >= (2u << 15)) { m >>= 1; frac |= 1 << bit; }
	}
	int32_t log2_q8 = (e << 8) + ((frac + 8) >> 4);
	return (int32_t)(((int64_t)log2_q8 * 197283 + 32768) >> 16);   // * 3.0103 (197283 / 2^16)
}

uint64_t dsp_mean_square(const dsp_t *d)
{
	// With DSP_MS_FRAC fraction bits: without them a mean square under 2 LSB^2, a quiet room,
	// was pinned at -81.3 dBFS. energy < 2^55 over 3 s (|y| < 2^20), so << 8 fits.
	return d->n ? (d->energy << DSP_MS_FRAC) / d->n : 0;
}

int32_t dsp_ms_dbfs_q8(uint64_t ms)
{
	// against a full-scale sine's mean square: amplitude DSP_FS = 2^18, mean square 2^35
	return dsp_db10_q8(ms ? ms : 1) - dsp_db10_q8(DSP_MS_FS);
}

int32_t dsp_level_dbfs_q8(const dsp_t *d)
{
	if (!d->n) return INT32_MIN;
	return dsp_ms_dbfs_q8(dsp_mean_square(d));
}

#ifdef DSP_CWEIGHT
int32_t dsp_take_dbfs_q8(dsp_t *d)
{
	int32_t db = dsp_level_dbfs_q8(d);
	d->n = 0; d->energy = 0; d->peak = 0;
	return db;
}
#endif

#ifdef DSP_DIAG
int32_t dsp_diag_dbfs_q8(const dsp_t *d, int which)
{
	if (!d->n) return INT32_MIN;
	if (which == DSP_DIAG_Z) return dsp_ms_dbfs_q8((d->e_z << DSP_MS_FRAC) / d->n);
	uint64_t e = which == DSP_DIAG_LP8 ? d->e_lp8 : d->e_lp2;
	return dsp_ms_dbfs_q8((e << DSP_MS_FRAC) / d->n);
}
#endif
