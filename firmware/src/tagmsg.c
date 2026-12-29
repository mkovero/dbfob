// See tagmsg.h. No libc beyond what the firmware has: no memcmp/memmove from a library.
#include "tagmsg.h"

static uint32_t str_n(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }

static int same(const uint8_t *a, const char *b, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++) if (a[i] != (uint8_t)b[i]) return 0;
	return 1;
}

int tagmsg_parse(const uint8_t *m, uint32_t n, const char *url, tagmsg_t *out)
{
	out->hash_at = -1; out->hash_n = 0; out->cfg_at = -1;
	uint32_t url_n = str_n(url), i = 0, len;
	// TLVs before the message: NULL (one byte), lock and memory control (with a length)
	for (;;) {
		if (i >= n) return 0;
		if (m[i] == 0x00) { i++; continue; }
		if (m[i] == 0x03) break;
		if (m[i] != 0x01 && m[i] != 0x02 && m[i] != 0xFD) return 0;
		if (i + 1 >= n || m[i + 1] == 0xFF) return 0;
		i += 2 + m[i + 1];
	}
	if (i + 1 >= n) return 0;
	if (m[i + 1] == 0xFF) {
		if (i + 3 >= n) return 0;
		len = (uint32_t)m[i + 2] << 8 | m[i + 3];
		i += 4;
	} else { len = m[i + 1]; i += 2; }
	uint32_t end = i + len;
	if (end > n || !len) return 0;
	for (uint32_t p = i; p < end;) {
		uint8_t h = m[p];
		uint32_t tnf = h & 7, sr = h & 0x10, il = h & 0x08, me = h & 0x40, q = p + 1;
		if (h & 0x20) return 0;                                   // chunked: never written by us or the page
		if (q >= end) return 0;
		uint32_t type_n = m[q++], pay_n, id_n = 0;
		if (sr) { if (q >= end) return 0; pay_n = m[q++]; }
		else {
			if (q + 4 > end) return 0;
			if (m[q] || m[q + 1]) return 0;                          // over 64 KB
			pay_n = (uint32_t)m[q + 2] << 8 | m[q + 3];
			q += 4;
		}
		if (il) { if (q >= end) return 0; id_n = m[q++]; }
		uint32_t type_at = q, pay_at = q + type_n + id_n;
		if (pay_at > end || pay_n > end - pay_at) return 0;
		const uint8_t *pl = m + pay_at;
		if (out->hash_at < 0 && tnf == 1 && type_n == 1 && m[type_at] == 'U') {
			uint32_t skip = 0;
			if (pay_n >= 1 && pl[0] == 0x04) skip = 1;
			else if (pay_n >= 9 && pl[0] == 0x00 && same(pl + 1, "https://", 8)) skip = 9;
			if (skip && pay_n >= skip + url_n && same(pl + skip, url, url_n)) {
				out->hash_at = (int32_t)(pay_at + skip + url_n);
				out->hash_n = pay_n - skip - url_n;
			}
		}
		if (out->cfg_at < 0 && tnf == 4 && type_n == sizeof TAGCFG_TYPE - 1 && same(m + type_at, TAGCFG_TYPE, type_n) &&
		    pay_n >= 1 && pay_n == TAGCFG_LEN(pl[0]))
			out->cfg_at = (int32_t)pay_at;
		p = pay_at + pay_n;
		if (me) return p == end;
	}
	return 0;                                                     // no record marked as the last
}

uint32_t tagmsg_canon(uint8_t *m, uint32_t cap, const char *url, int32_t hash_at, uint32_t hash_n, uint32_t min_n)
{
	uint32_t url_n = str_n(url), hdr = TAGMSG_HDR(url_n), body = hash_n < min_n ? min_n : hash_n;
	if (hash_at < 0 || hdr + body + 1 > cap) return 0;
	uint8_t *dst = m + hdr;
	const uint8_t *src = m + hash_at;
	if (dst < src) for (uint32_t k = 0; k < hash_n; k++) dst[k] = src[k];
	else if (dst > src) for (uint32_t k = hash_n; k--;) dst[k] = src[k];
	for (uint32_t k = hash_n; k < body; k++) dst[k] = '.';
	uint32_t payload = 1 + url_n + body, rec = 7 + payload;
	const uint8_t head[12] = { 0x03, 0xFF, (uint8_t)(rec >> 8), (uint8_t)rec, 0xC1, 1, 0, 0,
	                           (uint8_t)(payload >> 8), (uint8_t)payload, 'U', 0x04 };
	for (uint32_t k = 0; k < 12; k++) m[k] = head[k];
	for (uint32_t k = 0; k < url_n; k++) m[12 + k] = (uint8_t)url[k];
	m[hdr + body] = 0xFE;
	return hdr + body + 1;
}

uint16_t tagcfg_crc(const uint8_t *p, uint32_t n)
{
	uint16_t c = 0xFFFF;
	while (n--) {
		c ^= (uint16_t)(*p++ << 8);
		for (int b = 0; b < 8; b++) c = c & 0x8000 ? (uint16_t)(c << 1 ^ 0x1021) : (uint16_t)(c << 1);
	}
	return c;
}

int tagcfg_decode(const uint8_t *p, tagcfg_t *c)
{
	uint32_t n = TAGCFG_LEN(p[0]);
	if (!n) return 0;
	if (tagcfg_crc(p, n - 2) != (uint16_t)(p[n - 2] | p[n - 1] << 8)) return 0;
	c->flags = p[1];
	c->time = (uint32_t)p[2] | (uint32_t)p[3] << 8 | (uint32_t)p[4] << 16 | (uint32_t)p[5] << 24;
	c->period10 = p[6]; c->max_h = p[7]; c->trim = (int8_t)p[8]; c->plug_db = p[9]; c->modes = p[10];
	c->hunt_lo = n > 13 ? p[11] : TAGCFG_HUNT_LO; c->hunt_hi = n > 13 ? p[12] : TAGCFG_HUNT_HI;
	if (!(c->flags & (TAGCFG_F_TIME | TAGCFG_F_SET)) || c->flags & ~(TAGCFG_F_TIME | TAGCFG_F_SET)) return 0;
	if (c->flags & TAGCFG_F_TIME && c->time < TAGCFG_TIME_MIN) return 0;
	if (c->flags & TAGCFG_F_SET) {
		if (c->period10 < 1 || c->period10 > 63 || c->max_h < 1 || c->max_h > 24 || c->plug_db > 30) return 0;
		if (c->modes & ~(TAGCFG_M_C | TAGCFG_M_HUNT_W | TAGCFG_M_HUNT_T)) return 0;
		if (c->modes & TAGCFG_M_HUNT_W && c->modes & TAGCFG_M_HUNT_T) return 0;
		if (c->hunt_lo < 30 || c->hunt_lo > 110 || c->hunt_hi < c->hunt_lo + 12 || c->hunt_hi > 130) return 0;
	}
	return 1;
}

void tagcfg_encode(const tagcfg_t *c, uint8_t *p)
{
	p[0] = TAGCFG_VERSION; p[1] = c->flags;
	p[2] = (uint8_t)c->time; p[3] = (uint8_t)(c->time >> 8); p[4] = (uint8_t)(c->time >> 16); p[5] = (uint8_t)(c->time >> 24);
	p[6] = c->period10; p[7] = c->max_h; p[8] = (uint8_t)c->trim; p[9] = c->plug_db; p[10] = c->modes;
	p[11] = c->hunt_lo; p[12] = c->hunt_hi;
	uint16_t crc = tagcfg_crc(p, TAGCFG_N - 2);
	p[13] = (uint8_t)crc; p[14] = (uint8_t)(crc >> 8);
}
