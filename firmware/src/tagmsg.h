// The B1 fob's NFC tag message and the settings record, without the hardware: parsing what a
// phone wrote, rebuilding the fob's own layout, and the settings record's coding. Portable C:
// the same file builds for the CH32L103 and for the host tests (../test/test_tagmsg.py).
// The contract with the page (docs/index.html) is in docs/nfc-config.md.
#ifndef TAGMSG_H
#define TAGMSG_H
#include <stdint.h>

// The message area the fob uses: tag blocks 1..0x36. Block 0x37 holds the settings (TAGCFG_N
// bytes), outside the message, where phones do not look.
#define TAGMSG_MAX        864
// The fob's own layout: TLV 03 FF len16, one URI record in long form (C1 01 len32 'U'), prefix 04
// ("https://"), then the address (TAG_URL, ending in '#'), then the part after '#'.
#define TAGMSG_HDR(url_n) (12 + (url_n))

// Where things are in a message read from the tag; offsets into it, -1 for none.
typedef struct {
	int32_t hash_at;              // the first byte after the address's '#', in our URI record
	uint32_t hash_n;              // its length
	int32_t cfg_at;               // the settings record's payload (TAGCFG_N bytes)
} tagmsg_t;

// Parse the NDEF message at m[0] (its TLV), n bytes of tag. Looks for a URI record holding
// "https://" + url (with prefix code 04, or 00 and the scheme written out), and for an external
// record of type TAGCFG_TYPE with a TAGCFG_N-byte payload. Returns 1 if the TLV and its records
// parsed whole within n, 0 if not (out then says what was found before the fault).
int tagmsg_parse(const uint8_t *m, uint32_t n, const char *url, tagmsg_t *out);

// Rewrite m in place as the fob's own layout for the part after '#' that is now at m[hash_at],
// hash_n long: header, address, the part (padded with '.' to min_n), terminator FE. Returns the
// message's length including FE, 0 if it does not fit in cap.
uint32_t tagmsg_canon(uint8_t *m, uint32_t cap, const char *url, int32_t hash_at, uint32_t hash_n, uint32_t min_n);

// ---- the settings record: NDEF external type, TNF 4, short record, little-endian payload ----
#define TAGCFG_TYPE       "mui.fi:c"
#define TAGCFG_N          13
#define TAGCFG_VERSION    1
#define TAGCFG_F_TIME     1           // flags: the time is valid
#define TAGCFG_F_SET      2           // flags: the settings are valid
#define TAGCFG_M_C        1           // modes: the meter weights C (else A)
#define TAGCFG_M_HUNT_W   2           // modes: the hunter follows the meter's weighting (else ultrasound)
// Seconds since 2026-01-01 00:00 UTC below this are refused, and an RTC counting less is
// "clock not set": 2^24 s is 194 days, mid-2026, and a run counted from 0 never gets there.
#define TAGCFG_TIME_MIN   (1UL << 24)

typedef struct {
	uint8_t flags;
	uint32_t time;                // seconds since 2026-01-01 00:00 UTC
	uint8_t period10;             // 1..63, in 10 s
	uint8_t max_h;                // 1..24
	int8_t trim;                  // 0.1 dB, added to the calibration
	uint8_t plug_db;              // 0..30
	uint8_t modes;
} tagcfg_t;

// CRC-16/CCITT-FALSE: poly 1021, init FFFF, no reflection, no final xor ("123456789" -> 29B1)
uint16_t tagcfg_crc(const uint8_t *p, uint32_t n);
// 1 if p is a valid record (version, CRC, flags, and the ranges of whatever the flags say is valid)
int tagcfg_decode(const uint8_t *p, tagcfg_t *c);
void tagcfg_encode(const tagcfg_t *c, uint8_t *p);
#endif
