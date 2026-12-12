// gpk: a lossless RGB frame codec shaped for a GPU, the CPU reference (encode, decode). Prototype for record mode's
// in-memory compression (Nakawari docs/plans/2026-12-11-replay-buffer.md).
//
// Format (with the options at their defaults):
// - planes: G, R-G, B-G, each mod 256 (a reversible colour transform);
// - each plane is predicted per pixel: MED (LOCO-I's median of left, top, left+top-topleft); the first row from the
//   left, the first column from the top, the first pixel from 0. The residual mod 256, as a signed byte, zigzagged to
//   u in 0..255;
// - groups of GROUP consecutive pixels of one row of one plane (the row's last group may be shorter); stream order:
//   for each row, for each plane, for each group;
// - a group: 3 bits k (0..7, the one that gives the fewest bits, the smaller on a tie), then each value: q = u >> k;
//   when q < 24, q one bits, a zero bit, then the k low bits of u; otherwise 24 one bits then the 8 bits of u. So no
//   code is longer than 32 bits;
// - bits are packed LSB first into 32-bit little-endian words.
#pragma once
// A segment file (seg-NNNNN.gpk) is frames back to back, each a 16-byte header of little-endian 32-bit words, GPK_MAGIC
// ("GPK1"), width, height and the frame's bits, then ceil(bits / 32) words of its bitstream.
#define GPK_MAGIC 0x314B5047u
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct gpk_opt { int rct, med, group; };
static const struct gpk_opt GPK_DEFAULT = {1, 1, 32};

static inline int gpk_code_len(unsigned u, int k) { unsigned q = u >> k; return q < 24 ? (int)q + 1 + k : 32; }
static inline uint32_t gpk_code(unsigned u, int k) {
    unsigned q = u >> k;
    if (q >= 24) return 0xFFFFFFu | (u << 24);
    return ((1u << q) - 1) | ((u & ((1u << k) - 1)) << (q + 1));
}

// plane value of pixel (x, y) from BGRA
static inline uint8_t gpk_plane(const uint8_t *bgra, int W, int x, int y, int p, int rct) {
    const uint8_t *s = bgra + ((size_t)y * W + x) * 4;
    uint8_t r = s[2], g = s[1], b = s[0];
    if (!rct) return p == 0 ? r : p == 1 ? g : b;
    return p == 0 ? g : p == 1 ? (uint8_t)(r - g) : (uint8_t)(b - g);
}
static inline int gpk_pred(int a, int b, int c, int x, int y, int med) {
    if (y == 0) return x == 0 ? 0 : a;
    if (x == 0) return b;
    if (!med) return a;
    int mx = a > b ? a : b, mn = a < b ? a : b;
    if (c >= mx) return mn;
    if (c <= mn) return mx;
    return a + b - c;
}
static inline unsigned gpk_zig(int r) { int s = (int8_t)(uint8_t)r; return s >= 0 ? (unsigned)(2 * s) : (unsigned)(-2 * s - 1); }
static inline int gpk_unzig(unsigned u) { return (u & 1) ? -(int)((u + 1) >> 1) : (int)(u >> 1); }

struct gpk_bw { uint32_t *w; uint64_t pos; };
static inline void gpk_put(struct gpk_bw *b, uint32_t v, int n) {
    if (!n) return;
    uint64_t p = b->pos; uint32_t i = (uint32_t)(p >> 5), o = (uint32_t)(p & 31);
    b->w[i] |= v << o;
    if (o + (uint32_t)n > 32) b->w[i + 1] |= v >> (32 - o);
    b->pos += (uint64_t)n;
}

// Encodes one frame into out (zeroed, at least gpk_bound words); returns the bits written.
static inline size_t gpk_bound_words(int W, int H) { return (size_t)W * H * 3 + (size_t)H * 3 * (W / 2 + 1) / 32 + 16; }
static uint64_t gpk_encode(const uint8_t *bgra, int W, int H, struct gpk_opt o, uint32_t *out) {
    struct gpk_bw b = {out, 0};
    unsigned *u = malloc(sizeof *u * (size_t)W);
    for (int y = 0; y < H; y++)
        for (int p = 0; p < 3; p++) {
            for (int x = 0; x < W; x++) {
                int v = gpk_plane(bgra, W, x, y, p, o.rct);
                int a = x ? gpk_plane(bgra, W, x - 1, y, p, o.rct) : 0, bb = y ? gpk_plane(bgra, W, x, y - 1, p, o.rct) : 0;
                int c = x && y ? gpk_plane(bgra, W, x - 1, y - 1, p, o.rct) : 0;
                u[x] = gpk_zig(v - gpk_pred(a, bb, c, x, y, o.med));
            }
            for (int g0 = 0; g0 < W; g0 += o.group) {
                int g1 = g0 + o.group < W ? g0 + o.group : W, best = 0, bestlen = 1 << 30;
                for (int k = 0; k < 8; k++) {
                    int len = 0; for (int x = g0; x < g1; x++) len += gpk_code_len(u[x], k);
                    if (len < bestlen) { bestlen = len; best = k; }
                }
                gpk_put(&b, (uint32_t)best, 3);
                for (int x = g0; x < g1; x++) gpk_put(&b, gpk_code(u[x], best), gpk_code_len(u[x], best));
            }
        }
    free(u);
    return b.pos;
}

struct gpk_br { const uint32_t *w; uint64_t pos; };
static inline uint32_t gpk_bit(struct gpk_br *b) { uint32_t v = (b->w[b->pos >> 5] >> (b->pos & 31)) & 1; b->pos++; return v; }
static inline uint32_t gpk_bits(struct gpk_br *b, int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v |= gpk_bit(b) << i; return v; }

// Decodes into bgra (alpha 255); returns the bits read.
static uint64_t gpk_decode(const uint32_t *in, int W, int H, struct gpk_opt o, uint8_t *bgra) {
    struct gpk_br b = {in, 0};
    uint8_t *pl[3]; for (int p = 0; p < 3; p++) pl[p] = malloc((size_t)W * H);
    for (int y = 0; y < H; y++)
        for (int p = 0; p < 3; p++) {
            uint8_t *P = pl[p];
            for (int g0 = 0; g0 < W; g0 += o.group) {
                int g1 = g0 + o.group < W ? g0 + o.group : W, k = (int)gpk_bits(&b, 3);
                for (int x = g0; x < g1; x++) {
                    unsigned q = 0; while (q < 24 && gpk_bit(&b)) q++;
                    unsigned u = q < 24 ? (q << k) | gpk_bits(&b, k) : gpk_bits(&b, 8);
                    int a = x ? P[(size_t)y * W + x - 1] : 0, bb = y ? P[(size_t)(y - 1) * W + x] : 0;
                    int c = x && y ? P[(size_t)(y - 1) * W + x - 1] : 0;
                    P[(size_t)y * W + x] = (uint8_t)(gpk_pred(a, bb, c, x, y, o.med) + gpk_unzig(u));
                }
            }
        }
    for (size_t i = 0; i < (size_t)W * H; i++) {
        uint8_t v0 = pl[0][i], v1 = pl[1][i], v2 = pl[2][i], r, g, bl;
        if (o.rct) { g = v0; r = (uint8_t)(v1 + g); bl = (uint8_t)(v2 + g); } else { r = v0; g = v1; bl = v2; }
        bgra[4 * i] = bl; bgra[4 * i + 1] = g; bgra[4 * i + 2] = r; bgra[4 * i + 3] = 255;
    }
    for (int p = 0; p < 3; p++) free(pl[p]);
    return b.pos;
}
