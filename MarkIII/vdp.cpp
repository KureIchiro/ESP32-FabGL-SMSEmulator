// ============================================================================
//  vdp.cpp - Mark III / Master System の VDP(vdp.h)
//  2026-12-23 描画を作り直した:
//   ・MODE4 のパターンは、VRAM に書かれたときに 1 ドット 4 ビットに並べ直しておく(chunky_)。描くときは 2 ドットずつ
//     色の表(pair_)を引いて、FabGL の並びのまま行バッファに置く
//   ・スプライトは、ラインごとの表(sprMask_)から出るものだけを、8 ドット単位の演算で重ねる
//   ・SG-1000 のモードも、画面(ビューポート)に直接描く(前は PSRAM のラスタに描いて、コア1が写していた)
//  2026-12-24 SG-1000 のモード: 色 0(透明)のところと画面オフのときに周辺色(R#7 の下位 4 ビット)を出す(実機と同じ。前は黒だった)
// ============================================================================
#pragma GCC optimize("O3")
#include "vdp.h"
#include <string.h>
#include <esp_attr.h>

#define ALWAYS_INLINE inline __attribute__((always_inline))

static const uint8_t tms9918a_fixed_palette[16] = {
	0x00,
	0x00,
	0x08,
	0x0C,
	0x20,
	0x30,
	0x02,
	0x3C,
	0x03,
	0x17,
	0x0A,
	0x1F,
	0x04,
	0x33,
	0x2A,
	0x3F
};

static DRAM_ATTR uint32_t s_spread[256];
static DRAM_ATTR uint32_t s_nibMask[16];
static DRAM_ATTR uint32_t s_line[2 + 64 + 2];

void VDP::init(uint8_t **rows, uint8_t syncBits) {
	rows_ = rows;
	sync_ = (uint32_t)(syncBits & 0xC0) * 0x01010101u;
	noSpriteLimit = false;
	for (int v = 0; v < 256; v++) {
		uint32_t w = 0;
		for (int b = 0; b < 8; b++) if ((v >> b) & 1) w |= 1u << (4 * b);
		s_spread[v] = w;
	}
	for (int n = 0; n < 16; n++)
		s_nibMask[n] = ((n & 8) ? 0x00FF0000u : 0) | ((n & 4) ? 0xFF000000u : 0) | ((n & 2) ? 0x000000FFu : 0) | ((n & 1) ? 0x0000FF00u : 0);
	reset();
}

void VDP::reset() {
	memset(vram, 0, sizeof(vram));
	memset(cram, 0, sizeof(cram));
	memset(reg_, 0, sizeof(reg_));
	vaddr_ = 0;
	vcode_ = 0;
	vlatch_ = 0;
	vcmd_ = false;
	rbuf_ = 0;
	status_ = 0;
	vscroll_ = 0;
	linecnt_ = 0xFF;
	read_mode = 0;
	vint_pending_ = false;
	hint_pending_ = false;
	memcpy(cram, tms9918a_fixed_palette, 16);
	rebuildAll();
}

void VDP::rebuildAll() {
	for (int i = 0; i < 4096; i++)
		chunky_[i] = s_spread[vram[i * 4]] | (s_spread[vram[i * 4 + 1]] << 1) | (s_spread[vram[i * 4 + 2]] << 2) | (s_spread[vram[i * 4 + 3]] << 3);
	for (int p = 0; p < 2; p++)
		for (int n = 0; n < 256; n++)
			pair_[p][n] = (uint16_t)((sync_ & 0xFFFF) | (cram[p * 16 + (n >> 4)] & 0x3F) | ((cram[p * 16 + (n & 15)] & 0x3F) << 8));
	sat_ = (uint16_t)((reg_[5] & 0x7E) << 7);
	sprDirty_ = true;
	sprBuilds_ = 0;
}

void IRAM_ATTR __attribute__((noinline)) VDP::setCram(unsigned i, uint32_t v) {
	if (cram[i] == (uint8_t)v) return;
	cram[i] = (uint8_t)v;
	uint8_t *const t = (uint8_t *)pair_[i >> 4];
	const unsigned n = i & 15;
	const uint8_t c = (uint8_t)((sync_ & 0xC0) | (v & 0x3F));
	uint8_t *l = t + n * 32, *r = t + n * 2 + 1;
	for (int k = 0; k < 4; k++, l += 8, r += 128) {
		l[0] = l[2] = l[4] = l[6] = c;
		r[0] = r[32] = r[64] = r[96] = c;
	}
}

void IRAM_ATTR VDP::writeData(uint32_t v) {
	const unsigned a = vaddr_;
	vcmd_ = false;
	rbuf_ = (uint8_t)v;
	vaddr_ = (uint16_t)((a + 1) & 0x3FFF);
	if (vcode_ == 3) { setCram(a & 0x1F, v); return; }
	uint8_t *const d = &vram[a];
	if (*d == v) return;
	*d = (uint8_t)v;
	const unsigned p = a & 3;
	uint32_t *const c = &chunky_[a >> 2];
	*c = (*c & ~(0x11111111u << p)) | (s_spread[v] << p);
	if (a - sat_ < 64) sprDirty_ = true;
}

uint32_t IRAM_ATTR VDP::readData() {
	const unsigned a = vaddr_;
	const uint32_t ret = rbuf_;
	vcmd_ = false;
	rbuf_ = vram[a];
	vaddr_ = (uint16_t)((a + 1) & 0x3FFF);
	return ret;
}

void IRAM_ATTR VDP::writeControl(uint32_t v) {
	if (!vcmd_) {
		vlatch_ = (uint8_t)v;
		vaddr_ = (uint16_t)((vaddr_ & 0x3F00) | v);
		vcmd_ = true;
		return;
	}
	vcmd_ = false;
	const unsigned code = v >> 6, a = ((v & 0x3F) << 8) | vlatch_;
	vcode_ = (uint8_t)code;
	vaddr_ = (uint16_t)a;
	if (code == 0) {
		rbuf_ = vram[a];
		vaddr_ = (uint16_t)((a + 1) & 0x3FFF);
	} else if (code == 2) {
		const unsigned rn = v & 0x0F;
		if (rn < 11) {
			const uint8_t x = vlatch_, old = reg_[rn];
			reg_[rn] = x;
			if (rn == 5) { sat_ = (uint16_t)((x & 0x7E) << 7); if ((x ^ old) & 0x7E) sprDirty_ = true; }
			else if (rn == 1 && ((x ^ old) & 0x02)) sprDirty_ = true;
		}
	}
}

uint32_t IRAM_ATTR VDP::readControl() {
	const uint32_t ret = status_;
	status_ = 0;
	vint_pending_ = false;
	hint_pending_ = false;
	return ret;
}

struct BgSpan {
	const uint32_t *chunky;
	const uint16_t *pal;
	uint32_t *pri;
};

#ifdef __XTENSA__
#define PUT_EVEN(o0, o1, o2, o3, p, S1, S2) \
	"extui %[x], %[c], 24, 8\n extui %[y], %[c], 16, 8\n addx2 %[x], %[x], " p "\n addx2 %[y], %[y], " p "\n" \
	"l16ui %[x], %[x], 0\n l16ui %[y], %[y], 0\n extui %[z], %[c], 8, 8\n extui %[t], %[c], 0, 8\n" \
	"s16i %[x], %[w], " #o0 "\n s16i %[y], %[w], " #o1 "\n addx2 %[z], %[z], " p "\n addx2 %[t], %[t], " p "\n" \
	"l16ui %[z], %[z], 0\n l16ui %[t], %[t], 0\n" S1 S2 "s16i %[z], %[w], " #o2 "\n s16i %[t], %[w], " #o3 "\n"
#define PUT_ODD(l, o0, o1, o2, r, p, S1, S2) \
	"extui %[x], %[c], 28, 4\n extui %[y], %[c], 20, 8\n addx2 %[x], %[x], " p "\n addx2 %[y], %[y], " p "\n" \
	"l8ui %[x], %[x], 1\n l16ui %[y], %[y], 0\n extui %[z], %[c], 12, 8\n addx2 %[z], %[z], " p "\n" \
	"s8i %[x], %[w], " #l "\n s16i %[y], %[w], " #o0 "\n l16ui %[z], %[z], 0\n extui %[x], %[c], 4, 8\n extui %[y], %[c], 0, 4\n" \
	"addx2 %[x], %[x], " p "\n addx2 %[y], %[y], " p "\n l16ui %[x], %[x], 0\n l8ui %[y], %[y], 1\n" \
	"s16i %[z], %[w], " #o1 "\n" S1 S2 "s16i %[x], %[w], " #o2 "\n s8i %[y], %[w], " #r "\n"
#define PUT0(p, S1, S2) PUT_EVEN(2, 0, 6, 4, p, S1, S2)
#define PUT2(p, S1, S2) PUT_EVEN(0, 6, 4, 10, p, S1, S2)
#define PUT1(p, S1, S2) PUT_ODD(3, 0, 6, 4, 10, p, S1, S2)
#define PUT3(p, S1, S2) PUT_ODD(1, 6, 4, 10, 8, p, S1, S2)
#define NEXT1 "l16ui %[e], %[np], 2\n"
#define NEXT2 "addi.n %[np], %[np], 2\n"
#define BG_LOOP(PUT) asm volatile( \
	"l16ui %[e], %[np], 0\n" \
	"loop %[n], 9f\n" \
	"extui %[t], %[e], 0, 9\n extui %[e], %[e], 9, 4\n slli %[t], %[t], 5\n add.n %[t], %[t], %[cb]\n l32i.n %[c], %[t], 0\n" \
	"bnez %[e], 5f\n" \
	PUT("%[pal]", NEXT1, NEXT2) \
	"8: addi.n %[w], %[w], 8\n" \
	"9: j 7f\n" \
	"5: bbci %[e], 1, 51f\n add.n %[t], %[t], %[vf]\n l32i.n %[c], %[t], 0\n"                                   \
	"51: bbci %[e], 0, 52f\n ssai 8\n srli %[t], %[c], 16\n src %[t], %[t], %[c]\n src %[t], %[t], %[t]\n src %[c], %[c], %[t]\n"    \
	"srli %[t], %[c], 4\n and %[t], %[t], %[m]\n and %[c], %[c], %[m]\n slli %[c], %[c], 4\n or %[c], %[c], %[t]\n"        \
	"52: bbci %[e], 3, 53f\n s32i.n %[w], %[pri], 0\n s32i.n %[c], %[pri], 4\n addi.n %[pri], %[pri], 8\n"          \
	"53: extui %[t], %[e], 2, 1\n slli %[t], %[t], 9\n add.n %[e], %[pal], %[t]\n"                               \
	PUT("%[e]", "", "") \
	NEXT1 NEXT2 "j 8b\n" \
	"7:\n" \
	: [w] "+&a" (w), [np] "+&a" (np), [pri] "+&a" (pri), [e] "=&a" (e), [c] "=&a" (c), [x] "=&a" (x), [y] "=&a" (y), [z] "=&a" (z), [t] "=&a" (t) \
	: [n] "a" (n), [cb] "a" (cb), [pal] "a" (s->pal), [vf] "a" ((7 - 2 * ty) * 4), [m] "a" (0x0F0F0F0Fu) : "memory")

template <int V> static uint8_t *IRAM_ATTR __attribute__((noinline)) bgTiles(BgSpan *s, const uint16_t *np, int n, int ty, uint8_t *d) {
	uint8_t *w = d - V;
	uint32_t *pri = s->pri;
	const uint32_t *const cb = s->chunky + ty;
	uint32_t e, c, x, y, z, t;
	if (V == 0) BG_LOOP(PUT0);
	else if (V == 1) BG_LOOP(PUT1);
	else if (V == 2) BG_LOOP(PUT2);
	else BG_LOOP(PUT3);
	s->pri = pri;
	return w + V;
}
#else
template <int V> static ALWAYS_INLINE void put8(uint8_t *w, uint32_t c, const uint16_t *pal) {
	#define PAIR(at, s) *(uint16_t *)(void *)(w + (at)) = pal[(c >> (s)) & 0xFF]
	#define DOT(at, s) w[at] = (uint8_t)(pal[(c >> (s)) & 15] >> 8)
	if (V == 0)      { PAIR(2, 24); PAIR(0, 16); PAIR(6, 8); PAIR(4, 0); }
	else if (V == 2) { PAIR(0, 24); PAIR(6, 16); PAIR(4, 8); PAIR(10, 0); }
	else if (V == 1) { DOT(3, 28); PAIR(0, 20); PAIR(6, 12); PAIR(4, 4); DOT(10, 0); }
	else             { DOT(1, 28); PAIR(6, 20); PAIR(4, 12); PAIR(10, 4); DOT(8, 0); }
	#undef PAIR
	#undef DOT
}
template <int V> static uint8_t *bgTiles(BgSpan *s, const uint16_t *np, int n, int ty, uint8_t *d) {
	const uint32_t *const cb = s->chunky + ty;
	uint8_t *w = d - V;
	for (; n; n--, w += 8) {
		const uint32_t e = *np++;
		const uint32_t *const cp = cb + ((e & 0x1FF) << 3);
		uint32_t c = *cp;
		if (e & 0x0400) c = cp[7 - 2 * ty];
		if (e & 0x0200) {
			c = (c >> 16) | (c << 16);
			c = ((c >> 8) & 0x00FF00FFu) | ((c & 0x00FF00FFu) << 8);
			c = ((c >> 4) & 0x0F0F0F0Fu) | ((c & 0x0F0F0F0Fu) << 4);
		}
		if (e & 0x1000) { *s->pri++ = (uint32_t)(uintptr_t)w; *s->pri++ = c; }
		put8<V>(w, c, s->pal + ((e & 0x0800) >> 3));
	}
	return w + V;
}
#endif
typedef uint8_t *(*BgFn)(BgSpan *, const uint16_t *, int, int, uint8_t *);
static DRAM_ATTR BgFn const s_bgFn[4] = { bgTiles<0>, bgTiles<1>, bgTiles<2>, bgTiles<3> };

static ALWAYS_INLINE void copyRow(uint32_t *d, const uint32_t *s) {
#ifdef __XTENSA__
	uint32_t a, b, c, e;
	asm volatile(
		"loop %[n], 1f\n"
		"l32i.n %[a], %[s], 0\n l32i.n %[b], %[s], 4\n l32i.n %[c], %[s], 8\n l32i.n %[e], %[s], 12\n"
		"s32i.n %[a], %[d], 0\n s32i.n %[b], %[d], 4\n s32i.n %[c], %[d], 8\n s32i.n %[e], %[d], 12\n"
		"l32i.n %[a], %[s], 16\n l32i.n %[b], %[s], 20\n l32i.n %[c], %[s], 24\n l32i.n %[e], %[s], 28\n"
		"s32i.n %[a], %[d], 16\n s32i.n %[b], %[d], 20\n s32i.n %[c], %[d], 24\n s32i.n %[e], %[d], 28\n"
		"addi %[s], %[s], 32\n addi %[d], %[d], 32\n"
		"1:\n"
		: [s] "+&a" (s), [d] "+&a" (d), [a] "=&a" (a), [b] "=&a" (b), [c] "=&a" (c), [e] "=&a" (e) : [n] "a" (8) : "memory");
#else
	memcpy(d, s, 256);
#endif
}
static ALWAYS_INLINE void fillRow(uint32_t *d, uint32_t w) {
#ifdef __XTENSA__
	asm volatile("loop %[n], 1f\n s32i.n %[w], %[d], 0\n s32i.n %[w], %[d], 4\n s32i.n %[w], %[d], 8\n s32i.n %[w], %[d], 12\n addi %[d], %[d], 16\n 1:\n" : [d] "+&a" (d) : [w] "a" (w), [n] "a" (16) : "memory");
#else
	for (int k = 0; k < 64; k++) d[k] = w;
#endif
}

void IRAM_ATTR __attribute__((noinline)) VDP::buildSprites() {
	uint32_t *m = sprMask_[0];
	for (int i = 0; i < 192; i++, m += 2) m[0] = m[1] = 0;
	const uint8_t *const st = &vram[sat_];
	const int sph = (reg_[1] & 0x02) ? 16 : 8;
	for (int w = 0; w < 2; w++) {
		uint32_t bit = 0x80000000u;
		for (int s = 0; s < 32; s++, bit >>= 1) {
			const unsigned sy = st[w * 32 + s];
			if (sy == 0xD0) return;
			unsigned y = (sy + 1) & 0xFF;
			for (int n = sph; n; n--) {
				if (y < 192) sprMask_[y][w] |= bit;
				y = (y + 1) & 0xFF;
			}
		}
	}
}

void IRAM_ATTR __attribute__((noinline)) VDP::scanSprites(int y, uint32_t *m) const {
	const uint8_t *const st = &vram[sat_];
	const unsigned sph = (reg_[1] & 0x02) ? 16 : 8;
	m[0] = m[1] = 0;
	for (unsigned s = 0; s < 64; s++) {
		const unsigned sy = st[s];
		if (sy == 0xD0) break;
		if (((unsigned)(y - (int)sy - 1) & 0xFF) < sph) m[s >> 5] |= 0x80000000u >> (s & 31);
	}
}

static ALWAYS_INLINE uint32_t opaque(uint32_t c) {
	c |= c >> 2;
	c |= c >> 1;
	c &= 0x11111111u;
	return (c << 4) - c;
}

void IRAM_ATTR __attribute__((noinline)) VDP::drawSprites(int y, uint32_t m0, uint32_t m1, uint8_t *px, const uint32_t *pri, const uint32_t *priEnd, unsigned fine) {
	uint32_t occ[34], col[34];
	uint32_t used = 0, coll = 0;
	const uint8_t *const st = &vram[sat_];
	const uint32_t *const pat = chunky_ + ((reg_[6] & 0x04) ? 2048 : 0);
	const bool tall = (reg_[1] & 0x02) != 0;
	const int left = (reg_[0] & 0x08) ? 0 : 8;
	int room = noSpriteLimit ? 64 : 8;
	unsigned base = 0;
	for (;;) {
		if (!m0) {
			if (base) break;
			m0 = m1; base = 32;
			if (!m0) break;
		}
		const unsigned k = (unsigned)__builtin_clz(m0);
		m0 &= ~(0x80000000u >> k);
		if (--room < 0) { status_ |= 0x40; break; }
		const unsigned s = base + k;
		const unsigned line = (unsigned)(y - (int)st[s] - 1) & 0xFF;
		const unsigned at = *(const uint16_t *)(const void *)&st[128 + s * 2];
		unsigned tile = at >> 8;
		if (tall) tile &= 0xFE;
		const uint32_t c = pat[tile * 8 + line];
		if (!c) continue;
		const uint32_t o = opaque(c);
		const unsigned x = (at & 0xFF) + (unsigned)left, g = x >> 3, sh = (x & 7) * 4;
		if (g) {
			const uint32_t b = 1u << (32 - g), w = o >> sh, v = c >> sh;
			if (used & b) { const uint32_t q = occ[g]; coll |= q & w; col[g] |= v & ~q; occ[g] = q | w; }
			else { used |= b; occ[g] = w; col[g] = v; }
		}
		if (sh && g < 32) {
			const uint32_t b = 1u << (31 - g), w = o << (32 - sh), v = c << (32 - sh);
			if (used & b) { const uint32_t q = occ[g + 1]; coll |= q & w; col[g + 1] |= v & ~q; occ[g + 1] = q | w; }
			else { used |= b; occ[g + 1] = w; col[g + 1] = v; }
		}
	}
	if (coll) status_ |= 0x20;
	if (!used) return;
	for (; pri != priEnd; pri += 2) {
		const uint32_t o = opaque(pri[1]);
		const unsigned x = (unsigned)((uint8_t *)(uintptr_t)pri[0] - px) + 8 + (fine & 3), g = x >> 3, sh = (x & 7) * 4;
		occ[g] &= ~(o >> sh);
		if (sh) occ[g + 1] &= ~(o << (32 - sh));
	}
	const uint16_t *const pal = pair_[1];
	do {
		const unsigned g = (unsigned)__builtin_clz(used) + 1;
		used &= ~(0x80000000u >> (g - 1));
		const uint32_t o = occ[g], c = col[g];
		uint8_t *const d = px + (g - 1) * 8;
		#define PUT2(sh, at) { const uint32_t e = (o >> (sh)) & 0xFF; if (e) { const uint32_t q = pal[(c >> (sh)) & 0xFF]; \
			if (e == 0xFF) *(uint16_t *)(void *)(d + (at)) = (uint16_t)q; else if (e == 0xF0) d[at] = (uint8_t)q; else d[(at) + 1] = (uint8_t)(q >> 8); } }
		PUT2(24, 2) PUT2(16, 0) PUT2(8, 6) PUT2(0, 4)
		#undef PUT2
	} while (used);
}

void IRAM_ATTR VDP::renderLine(int y) {
	uint32_t *const row = (uint32_t *)(void *)rows_[y];
	if (y == 0) sprBuilds_ = 0;
	const unsigned r0 = reg_[0];
	if (__builtin_expect(!(reg_[1] & 0x40), 0)) {
		const uint32_t w = sync_ | (cram[16 + (reg_[7] & 0x0F)] & 0x3F) * 0x01010101u;
		fillRow(row, w);
		return;
	}

	const unsigned bg0 = ((r0 & 0x40) && y < 16) ? 0 : (256u - reg_[8]) & 255;
	const unsigned fine = bg0 & 7, col0 = bg0 >> 3;
	uint32_t priList[33 * 2];
	BgSpan bg = { chunky_, pair_[0], priList };
	uint8_t *const px = (uint8_t *)&s_line[2];
	uint8_t *d = px - fine;
	const BgFn draw = s_bgFn[(0u - fine) & 3];

	unsigned ey = (unsigned)y + (vscroll_ >= 224 ? vscroll_ - 224u : vscroll_);
	if (ey >= 224) ey -= 224;
	const unsigned rowMask = (reg_[2] & 0x01) ? 0x1F : 0x0F;
	const uint8_t *const nt = &vram[(reg_[2] & 0x0E) << 10];
	unsigned tc = 0;
	const unsigned total = fine ? 33 : 32;
	unsigned stop = (r0 & 0x80) ? (fine ? 25 : 24) : total;
	for (;;) {
		const uint16_t *const line = (const uint16_t *)(const void *)(nt + ((ey >> 3) & rowMask) * 64);
		do {
			const unsigned c = (col0 + tc) & 31;
			unsigned n = 32 - c;
			if (n > stop - tc) n = stop - tc;
			d = draw(&bg, line + c, (int)n, (int)(ey & 7), d);
			tc += n;
		} while (tc < stop);
		if (stop == total) break;
		stop = total;
		ey = (unsigned)y;
	}

	uint32_t m0, m1;
	if (__builtin_expect(sprDirty_, 0)) {
		if (sprBuilds_ < 6) { sprBuilds_++; sprDirty_ = false; buildSprites(); m0 = sprMask_[y][0]; m1 = sprMask_[y][1]; }
		else { uint32_t m[2]; scanSprites(y, m); m0 = m[0]; m1 = m[1]; }
	} else { m0 = sprMask_[y][0]; m1 = sprMask_[y][1]; }
	if (m0 | m1) drawSprites(y, m0, m1, px, priList, bg.pri, 0u - fine);

	if (r0 & 0x20) s_line[2] = s_line[3] = sync_;
	copyRow(row, &s_line[2]);
}

void IRAM_ATTR VDP::tmsWrite(uint32_t addr, uint32_t val) {
	if (addr == 0) {
		const unsigned a = vaddr_;
		vram[a] = (uint8_t)val;
		vaddr_ = (uint16_t)((a + 1) & 0x3FFF);
		vcmd_ = false;
		return;
	}
	if (!vcmd_) {
		vlatch_ = (uint8_t)val;
		vcmd_ = true;
		return;
	}
	vcmd_ = false;
	const unsigned a = ((val & 0x3F) << 8) | vlatch_;
	switch (val & 0xC0) {
		case 0x00:
			read_mode = 1;
			rbuf_ = vram[a];
			vaddr_ = (uint16_t)((a + 1) & 0x3FFF);
			break;
		case 0x40:
			vaddr_ = (uint16_t)a;
			read_mode = 0;
			break;
		case 0x80:
			reg_[val & 0x07] = vlatch_;
			break;
	}
}

uint32_t IRAM_ATTR VDP::tmsRead(uint32_t addr) {
	uint32_t r;
	if (addr == 0) {
		const unsigned a = vaddr_;
		r = rbuf_;
		rbuf_ = vram[a];
		vaddr_ = (uint16_t)((a + 1) & 0x3FFF);
	} else {
		r = status_;
		status_ = 0;
	}
	return r;
}

static ALWAYS_INLINE void tmsPrepareSprites(const uint8_t *sat, unsigned r1, uint32_t *mask) {
	memset(mask, 0, 192 * 4);
	const int h = ((r1 & 0x02) ? 16 : 8) << (r1 & 1);
	for (unsigned i = 0; i < 32; i++) {
		int y = sat[i * 4];
		if (y == 0xD0) break;
		if (y > 0xE0) y -= 256;
		y++;
		int e = y + h;
		if (y < 0) y = 0;
		if (e > 192) e = 192;
		for (; y < e; y++) mask[y] |= 0x80000000u >> i;
	}
}

static IRAM_ATTR __attribute__((noinline)) uint8_t tmsSpriteLine(const uint8_t *vram, const uint8_t *reg, uint8_t status, int y, uint32_t m, uint32_t *line, const uint32_t *col32) {
	const uint8_t *const sat = vram + ((reg[5] & 0x7F) << 7);
	const uint8_t *const gen = vram + ((reg[6] & 0x07) << 11);
	const unsigned r1 = reg[1], mag = r1 & 1;
	const bool big = (r1 & 2) != 0;
	uint32_t dots[4];
	uint16_t xs[4];
	uint8_t cs[4];
	int n = 0;
	while (m) {
		const unsigned i = (unsigned)__builtin_clz(m);
		m &= ~(0x80000000u >> i);
		if (n == 4) {
			if (!(status & 0x40)) status = (uint8_t)((status & 0xA0) | 0x40 | i);
			break;
		}
		const uint8_t *const a = sat + i * 4;
		int row = a[0];
		if (row > 0xE0) row -= 0x100;
		row = (y - row - 1) >> mag;
		const uint8_t *const p = gen + (big ? a[2] & 0xFC : a[2]) * 8 + row;
		uint32_t b = big ? (uint32_t)((p[0] << 8) | p[16]) : (uint32_t)(p[0] << 8);
		if (!mag) b <<= 16;
		else {
			b = (b | (b << 8)) & 0x00FF00FFu;
			b = (b | (b << 4)) & 0x0F0F0F0Fu;
			b = (b | (b << 2)) & 0x33333333u;
			b = (b | (b << 1)) & 0x55555555u;
			b |= b << 1;
		}
		int x = a[1] - ((a[3] & 0x80) ? 32 : 0);
		if (x < 0) { b = (x <= -32) ? 0 : (b << -x); x = 0; }
		else if (x > 224) b &= ~(0xFFFFFFFFu >> (256 - x));
		dots[n] = b;
		xs[n] = (uint16_t)x;
		cs[n] = a[3] & 0x0F;
		n++;
	}
	if (n > 1 && !(status & 0x20)) {
		uint32_t occ[9] = { 0 };
		for (int k = 0; k < n; k++) {
			const unsigned w = xs[k] >> 5, s = xs[k] & 31;
			const uint32_t p0 = dots[k] >> s, p1 = s ? dots[k] << (32 - s) : 0;
			if ((p0 & occ[w]) | (p1 & occ[w + 1])) { status |= 0x20; break; }
			occ[w] |= p0;
			occ[w + 1] |= p1;
		}
	}
	while (--n >= 0) {
		uint32_t b = dots[n];
		if (!cs[n] || !b) continue;
		const uint32_t c = col32[cs[n]];
		uint32_t *d = line + (xs[n] >> 2);
		const unsigned s = xs[n] & 3;
		if (s) {
			const uint32_t e = s_nibMask[b >> (28 + s)];
			*d = (*d & ~e) | (c & e);
			d++;
			b <<= 4 - s;
		}
		for (; b; b <<= 4, d++) {
			const uint32_t e = s_nibMask[b >> 28];
			*d = (*d & ~e) | (c & e);
		}
	}
	return status;
}

void IRAM_ATTR __attribute__((noinline)) VDP::tmsRenderFrame() {
	const unsigned r0 = reg_[0], r1 = reg_[1];
	status_ |= 0x80;
	uint32_t col32[16];
	for (int i = 0; i < 16; i++) col32[i] = sync_ | (cram[i] & 0x3F) * 0x01010101u;
	const unsigned mode = ((r1 >> 2) & 0x06) | ((r0 & 0x02) >> 1);
	const uint32_t back = col32[reg_[7] & 0x0F];
	col32[0] = back;
	if (!(r1 & 0x40)) {
		for (int y = 0; y < 192; y++) fillRow((uint32_t *)(void *)rows_[y], back);
		return;
	}
	if (mode != 0 && mode != 1 && mode != 2 && mode != 4) return;
	uint32_t *const mask = &sprMask_[0][0];
	tmsPrepareSprites(vram + ((reg_[5] & 0x7F) << 7), r1, mask);
	uint32_t *const line = &s_line[2];
	const uint8_t *const names = vram + ((reg_[2] & 0x0F) << 10);
	for (int y = 0; y < 192; y++) {
		const int cr = y >> 3, sl = y & 7;
		uint32_t *d = line;
		if (mode <= 1) {
			const uint8_t *np = names + cr * 32, *pat, *colr;
			int csh;
			if (mode == 0) {
				pat = vram + ((reg_[4] & 0x07) << 11) + sl;
				colr = vram + (reg_[3] << 6);
				csh = 3;
			} else {
				pat = vram + ((reg_[4] & 0x04) << 11) + sl;
				colr = vram + ((reg_[3] & 0x80) << 6) + sl;
				if (cr >= 16) { if (reg_[4] & 0x02) pat += 0x1000; if (reg_[3] & 0x40) colr += 0x1000; }
				else if (cr >= 8) { if (reg_[4] & 0x01) pat += 0x0800; if (reg_[3] & 0x20) colr += 0x0800; }
				csh = 0;
			}
			for (int x = 0; x < 32; x++, d += 2) {
				const unsigned code = *np++;
				const unsigned b = pat[code << 3], c = csh ? colr[code >> 3] : colr[code << 3];
				const uint32_t bg = col32[c & 15], t = col32[c >> 4] ^ bg;
				d[0] = bg ^ (t & s_nibMask[b >> 4]);
				d[1] = bg ^ (t & s_nibMask[b & 15]);
			}
		} else if (mode == 2) {
			const uint8_t *np = names + cr * 32, *const pat = vram + ((reg_[4] & 0x07) << 11) + ((cr & 3) << 1) + (sl >> 2);
			for (int x = 0; x < 32; x++, d += 2) {
				const unsigned c = pat[*np++ << 3];
				d[0] = col32[c >> 4];
				d[1] = col32[c & 15];
			}
		} else {
			const uint8_t *np = names + cr * 40, *const pat = vram + ((reg_[4] & 0x07) << 11) + sl;
			const uint32_t t = col32[reg_[7] >> 4] ^ back;
			d[0] = d[1] = back;
			d += 2;
			for (int x = 0; x < 20; x++, d += 3, np += 2) {
				const unsigned b = ((pat[np[0] << 3] & 0xFC) << 4) | (pat[np[1] << 3] >> 2);
				d[0] = back ^ (t & s_nibMask[b >> 8]);
				d[1] = back ^ (t & s_nibMask[(b >> 4) & 15]);
				d[2] = back ^ (t & s_nibMask[b & 15]);
			}
			d[0] = d[1] = back;
		}
		if (mask[y] && mode != 4) status_ = tmsSpriteLine(vram, reg_, status_, y, mask[y], line, col32);
		if (r0 & 0x20) line[0] = line[1] = back;
		copyRow((uint32_t *)(void *)rows_[y], line);
	}
}

void VDP::saveState(VDPState &s) const {
	memcpy(s.vram,  vram,  16384);
	memcpy(s.reg,   reg_,  16);
	memcpy(s.cram,  cram,  32);
	s.vaddr        = vaddr_;
	s.vcode        = vcode_;
	s.vlatch       = vlatch_;
	s.vcmd         = vcmd_;
	s.rbuf         = rbuf_;
	s.linecnt      = linecnt_;
	s.status       = status_;
	s.vint_pending = vint_pending_;
	s.hint_pending = hint_pending_;
	s.read_mode    = read_mode;
}

void VDP::loadState(const VDPState &s) {
	memcpy(vram,   s.vram,  16384);
	memcpy(reg_,   s.reg,   16);
	memcpy(cram,   s.cram,  32);
	vaddr_        = s.vaddr & 0x3FFF;
	vcode_        = s.vcode & 3;
	vlatch_       = s.vlatch;
	vcmd_         = s.vcmd;
	rbuf_         = s.rbuf;
	linecnt_      = s.linecnt;
	status_       = s.status;
	vscroll_      = reg_[9];
	vint_pending_ = s.vint_pending;
	hint_pending_ = s.hint_pending;
	read_mode     = s.read_mode;
	rebuildAll();
}
