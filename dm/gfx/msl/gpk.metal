// gpk on Apple GPUs: gpk_fast.comp in Metal Shading Language. The bitstream is the one gpk.h defines, bit for bit; this
// file only finds a faster way to write it. One thread a pixel, all three planes in one threadgroup, the row and the row
// above staged in threadgroup memory. A group of 32 pixels is exactly one simdgroup (Apple's simdgroups are 32 wide), so
// the group's sums and prefix sums are plain simdgroup operations. A threadgroup is 256 pixels of one row; its bits are
// contiguous in each plane's part of the stream and are assembled in threadgroup memory before they go out.
//
// Five kernels, dispatched in this order, each seeing the previous one's writes (a barrier between them):
//   gpk_a (A): per pixel: residual; per group: the best k and its bits      grid ceil(W / 256) x H threadgroups of 256
//   gpk_r (R): per row: each group's offset in the row (exclusive scan),    grid H threadgroups of 256
//              and the row's bits in rowoff[y]
//   gpk_b (B): the rows' offsets (exclusive scan of rowoff), the frame's    grid 1 threadgroup of 256
//              bits in rowoff[H]
//   gpk_z (Z): per row: the words its bits land in, zeroed                  grid H threadgroups of 256
//   gpk_c (C): per pixel: codes into threadgroup memory at their offsets,   grid ceil(W / 256) x H threadgroups of 256
//              then the threadgroup's words to the frame
// The threadgroup must be 256 threads, laid out in one dimension; every index below assumes it.
//
// Buffers (bound at the same indices for every kernel; only the ones a kernel uses are declared):
//   texture(0)  the picture, texture2d<float, access::read>
//   buffer(0)   gpk_params: W, H (the size encoded) and x0, y0 (where that crop starts in the texture)
//   buffer(1)   gbuf, 3 * NG uints, NG = H * 3 * ceil(W / 32): [0, NG) each group's bits, [NG, 2NG) its k,
//               [2NG, 3NG) its offset in the row; group (y, p, g) is at (y * 3 + p) * ceil(W / 32) + g
//   buffer(2)   rowoff, H + 1 uints: after B, where each row's bits start, and rowoff[H] the frame's bits
//   buffer(3)   words, at least gpk_bound_words(W, H) uints (gpk.h): the stream, ceil(rowoff[H] / 32) words of it
// No buffer needs to be cleared first: every value a kernel reads was written by an earlier kernel of the same frame.
//
// The texture: read() returns .r .g .b in their logical order for both BGRA8Unorm and RGBA8Unorm, so the kernels do not
// look at the format. An sRGB texture (BGRA8Unorm_sRGB and the like) must be given as a view in the matching non-sRGB
// format, made by the caller with newTextureViewWithPixelFormat: (the texture needs MTLTextureUsagePixelFormatView);
// read() on the sRGB format itself converts to linear light, and the stream would no longer be the stored bytes. The
// crop must lie inside the texture: reads outside it are not checked here.
//
// If a simdgroup is not the 32 lanes these kernels assume, A and C cannot form groups from it, and they write no wrong
// stream: A marks its groups with an impossible k (8), and C, seeing that or a wrong width itself, writes no words and
// sets rowoff[H] to GPK_BAD (0xFFFFFFFF), which the caller must take as "no frame". On Apple GPUs this does not happen.
#include <metal_stdlib>
using namespace metal;

struct gpk_params { uint W, H, x0, y0; };
constant uint GPK_BAD = 0xFFFFFFFFu;
constant uint GPK_KBAD = 8u;

// The pixel as 0x00RRGGBB. The texture holds 8-bit values, which read() gives as v / 255; rounding recovers v exactly.
static uint gpk_pixel(texture2d<float, access::read> tex, constant gpk_params &pc, uint x, uint y) {
    float4 c = tex.read(uint2(pc.x0 + x, pc.y0 + y));
    uint r = uint(round(c.r * 255.0f)), g = uint(round(c.g * 255.0f)), b = uint(round(c.b * 255.0f));
    return b | (g << 8) | (r << 16);
}
// The planes G, R - G, B - G, each mod 256 (gpk.h, gpk_plane with rct on).
static int gpk_plane(uint v, uint p) {
    uint b = v & 255u, g = (v >> 8) & 255u, r = (v >> 16) & 255u;
    return int(p == 0u ? g : p == 1u ? ((r - g) & 255u) : ((b - g) & 255u));
}
static int gpk_pred(int a, int b, int c, uint x, uint y) {
    if (y == 0u) return x == 0u ? 0 : a;
    if (x == 0u) return b;
    int mx = max(a, b), mn = min(a, b);
    if (c >= mx) return mn;
    if (c <= mn) return mx;
    return a + b - c;
}
static uint gpk_zig(int r) { int s = r & 255; if (s >= 128) s -= 256; return s >= 0 ? uint(2 * s) : uint(-2 * s - 1); }
static uint gpk_clen(uint u, uint k) { uint q = u >> k; return q < 24u ? q + 1u + k : 32u; }
static uint gpk_code(uint u, uint k) {
    uint q = u >> k;
    if (q >= 24u) return 0xFFFFFFu | (u << 24);
    return ((1u << q) - 1u) | ((u & ((1u << k) - 1u)) << (q + 1u));
}

// The row's and the row above's pixels, x0 - 1 .. x0 + 255, into cur and up: cur[t + 1] is pixel x0 + t. Pixels past
// the crop's right edge, and the row above the first row, read as 0 and are never used.
static void gpk_stage(texture2d<float, access::read> tex, constant gpk_params &pc, uint t, uint x0, uint y,
                      threadgroup uint *cur, threadgroup uint *up) {
    uint x = x0 + t;
    bool in = x < pc.W;
    cur[t + 1u] = in ? gpk_pixel(tex, pc, x, y) : 0u;
    up[t + 1u] = (in && y > 0u) ? gpk_pixel(tex, pc, x, y - 1u) : 0u;
    if (t == 0u) {
        cur[0] = x0 > 0u ? gpk_pixel(tex, pc, x0 - 1u, y) : 0u;
        up[0] = (x0 > 0u && y > 0u) ? gpk_pixel(tex, pc, x0 - 1u, y - 1u) : 0u;
    }
}
// Pixel x's residual in plane p, zigzagged; t is its thread, so cur[t + 1] is the pixel and cur[t] its left neighbour.
static uint gpk_resid(threadgroup const uint *cur, threadgroup const uint *up, uint t, uint x, uint y, uint p) {
    int v = gpk_plane(cur[t + 1u], p);
    int a = x > 0u ? gpk_plane(cur[t], p) : 0;
    int b = y > 0u ? gpk_plane(up[t + 1u], p) : 0;
    int c = (x > 0u && y > 0u) ? gpk_plane(up[t], p) : 0;
    return gpk_zig(v - gpk_pred(a, b, c, x, y));
}

kernel void gpk_a(texture2d<float, access::read> tex [[texture(0)]], constant gpk_params &pc [[buffer(0)]],
                  device uint *gbuf [[buffer(1)]], uint2 tg [[threadgroup_position_in_grid]],
                  uint t [[thread_index_in_threadgroup]], uint lane [[thread_index_in_simdgroup]],
                  uint simdw [[threads_per_simdgroup]]) {
    threadgroup uint cur[257], up[257];
    threadgroup atomic_uint bad;
    uint ngr = (pc.W + 31u) / 32u, NG = pc.H * 3u * ngr, y = tg.y, x0 = tg.x * 256u, x = x0 + t, gi = x / 32u;
    bool in = x < pc.W;
    if (t == 0u) atomic_store_explicit(&bad, 0u, memory_order_relaxed);
    gpk_stage(tex, pc, t, x0, y, cur, up);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    // A group is a simdgroup only when simdgroups are 32 lanes and hold threads 32s .. 32s + 31; anything else marks
    // the whole threadgroup's groups as unusable rather than summing the wrong lanes.
    if (simdw != 32u || lane != (t & 31u)) atomic_store_explicit(&bad, 1u, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (atomic_load_explicit(&bad, memory_order_relaxed)) {
        if (in && (x & 31u) == 0u)
            for (uint p = 0u; p < 3u; p++) { uint gidx = (y * 3u + p) * ngr + gi; gbuf[gidx] = 3u; gbuf[NG + gidx] = GPK_KBAD; }
        return;
    }
    for (uint p = 0u; p < 3u; p++) {
        uint u = in ? gpk_resid(cur, up, t, x, y, p) : 0u, best = 0u, bl = 0xFFFFFFFFu;
        // The k that gives the fewest bits, the smaller on a tie (gpk.h); lanes past the edge add nothing.
        for (uint k = 0u; k < 8u; k++) {
            uint l = simd_sum(in ? gpk_clen(u, k) : 0u);
            if (l < bl) { bl = l; best = k; }
        }
        uint gidx = (y * 3u + p) * ngr + gi;
        if (lane == 0u && in) { gbuf[gidx] = bl + 3u; gbuf[NG + gidx] = best; }
    }
}

// Rows are split over the 256 threads in even slices; each thread sums its slice, the slices' sums are scanned in
// threadgroup memory, and each thread then writes its groups' offsets.
kernel void gpk_r(constant gpk_params &pc [[buffer(0)]], device uint *gbuf [[buffer(1)]], device uint *rowoff [[buffer(2)]],
                  uint y [[threadgroup_position_in_grid]], uint t [[thread_index_in_threadgroup]]) {
    threadgroup uint s[256];
    uint ngr = (pc.W + 31u) / 32u, NG = pc.H * 3u * ngr, G = 3u * ngr, j0 = t * G / 256u, j1 = (t + 1u) * G / 256u;
    uint base = y * G, sum = 0u;
    for (uint j = j0; j < j1; j++) sum += gbuf[base + j];
    s[t] = sum;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    for (uint o = 1u; o < 256u; o <<= 1) {
        uint v = t >= o ? s[t - o] : 0u;
        threadgroup_barrier(mem_flags::mem_threadgroup);
        s[t] += v;
        threadgroup_barrier(mem_flags::mem_threadgroup);
    }
    uint off = s[t] - sum;
    for (uint j = j0; j < j1; j++) { gbuf[2u * NG + base + j] = off; off += gbuf[base + j]; }
    if (t == 255u) rowoff[y] = s[255];
}

kernel void gpk_b(constant gpk_params &pc [[buffer(0)]], device uint *rowoff [[buffer(2)]],
                  uint t [[thread_index_in_threadgroup]]) {
    threadgroup uint s[256];
    uint r0 = t * pc.H / 256u, r1 = (t + 1u) * pc.H / 256u, sum = 0u;
    for (uint r = r0; r < r1; r++) sum += rowoff[r];
    s[t] = sum;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    for (uint o = 1u; o < 256u; o <<= 1) {
        uint v = t >= o ? s[t - o] : 0u;
        threadgroup_barrier(mem_flags::mem_threadgroup);
        s[t] += v;
        threadgroup_barrier(mem_flags::mem_threadgroup);
    }
    uint base = s[t] - sum;
    for (uint r = r0; r < r1; r++) { uint n = rowoff[r]; rowoff[r] = base; base += n; }
    if (t == 255u) rowoff[pc.H] = s[255];
}

// The words a row's bits touch, zeroed, so that C can OR into the words it shares with its neighbours.
kernel void gpk_z(device const uint *rowoff [[buffer(2)]], device uint *words [[buffer(3)]],
                  uint y [[threadgroup_position_in_grid]], uint t [[thread_index_in_threadgroup]]) {
    uint w0 = rowoff[y] >> 5, w1 = (rowoff[y + 1u] + 31u) >> 5;
    for (uint w = w0 + t; w < w1; w += 256u) words[w] = 0u;
}

kernel void gpk_c(texture2d<float, access::read> tex [[texture(0)]], constant gpk_params &pc [[buffer(0)]],
                  device const uint *gbuf [[buffer(1)]], device uint *rowoff [[buffer(2)]],
                  device atomic_uint *words [[buffer(3)]], uint2 tg [[threadgroup_position_in_grid]],
                  uint t [[thread_index_in_threadgroup]], uint lane [[thread_index_in_simdgroup]],
                  uint simdw [[threads_per_simdgroup]]) {
    // Each plane's words for this threadgroup: 8 groups of at most 3 + 32 * 32 bits is 257 words, one more when the
    // span does not start on a word.
    threadgroup uint cur[257], up[257];
    threadgroup atomic_uint sw[3][260];
    threadgroup atomic_uint bad;
    uint ngr = (pc.W + 31u) / 32u, NG = pc.H * 3u * ngr, y = tg.y, x0 = tg.x * 256u, x = x0 + t, gi = x / 32u;
    bool in = x < pc.W;
    if (t == 0u) atomic_store_explicit(&bad, 0u, memory_order_relaxed);
    gpk_stage(tex, pc, t, x0, y, cur, up);
    // This threadgroup's groups are gx0 .. glast; in each plane their bits run from S to E, in the words ws .. ws + nw.
    uint gx0 = tg.x * 8u, glast = min(gx0 + 8u, ngr) - 1u, ws[3], nw[3];
    for (uint p = 0u; p < 3u; p++) {
        uint gf = (y * 3u + p) * ngr + gx0, gL = (y * 3u + p) * ngr + glast;
        uint S = rowoff[y] + gbuf[2u * NG + gf], E = rowoff[y] + gbuf[2u * NG + gL] + gbuf[gL];
        ws[p] = S >> 5; nw[p] = ((E + 31u) >> 5) - ws[p];
        for (uint w = t; w < min(nw[p], 260u); w += 256u) atomic_store_explicit(&sw[p][w], 0u, memory_order_relaxed);
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint kk[3];
    for (uint p = 0u; p < 3u; p++) kk[p] = in ? gbuf[NG + (y * 3u + p) * ngr + gi] : 0u;
    // A wrong simdgroup width here, a group A could not size, or a span too large for sw (which a correct A never
    // gives) all leave the frame marked bad instead of written wrong.
    if (simdw != 32u || lane != (t & 31u) || kk[0] > 7u || kk[1] > 7u || kk[2] > 7u || nw[0] > 260u || nw[1] > 260u ||
        nw[2] > 260u)
        atomic_store_explicit(&bad, 1u, memory_order_relaxed);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (atomic_load_explicit(&bad, memory_order_relaxed)) {
        if (t == 0u) rowoff[pc.H] = GPK_BAD;
        return;
    }
    for (uint p = 0u; p < 3u; p++) {
        uint k = kk[p], u = in ? gpk_resid(cur, up, t, x, y, p) : 0u, n = in ? gpk_clen(u, k) : 0u;
        // The group is the simdgroup, so the exclusive prefix sum is each code's offset within its group.
        uint ing = simd_prefix_exclusive_sum(n);
        if (in) {
            uint gs = rowoff[y] + gbuf[2u * NG + (y * 3u + p) * ngr + gi] - (ws[p] << 5);
            if (lane == 0u) {  // the group's 3 bits of k, which can straddle a word
                atomic_fetch_or_explicit(&sw[p][gs >> 5], k << (gs & 31u), memory_order_relaxed);
                if ((gs & 31u) > 29u)
                    atomic_fetch_or_explicit(&sw[p][(gs >> 5) + 1u], k >> (32u - (gs & 31u)), memory_order_relaxed);
            }
            uint pos = gs + 3u + ing, o = pos & 31u, v = gpk_code(u, k);
            atomic_fetch_or_explicit(&sw[p][pos >> 5], v << o, memory_order_relaxed);
            if (o + n > 32u) atomic_fetch_or_explicit(&sw[p][(pos >> 5) + 1u], v >> (32u - o), memory_order_relaxed);
        }
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    // The first and last word of each span can hold a neighbour's bits (the threadgroup before or after in the row, or
    // another plane or row), so they are ORed in; the words between belong to this threadgroup alone and are stored.
    for (uint p = 0u; p < 3u; p++)
        for (uint w = t; w < nw[p]; w += 256u) {
            uint v = atomic_load_explicit(&sw[p][w], memory_order_relaxed);
            if (w == 0u || w == nw[p] - 1u) atomic_fetch_or_explicit(&words[ws[p] + w], v, memory_order_relaxed);
            else atomic_store_explicit(&words[ws[p] + w], v, memory_order_relaxed);
        }
}
