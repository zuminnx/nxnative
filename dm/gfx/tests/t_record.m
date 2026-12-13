// Recording (DM_RECORD, nvn_record.inc): real presents through present snapshots, real Metal copies, and the files read back. Expected values come from what a recording
// must hold, worked out here from the pictures presented: every presented frame's shown pixels, in order, cut into segments; the crop and nothing outside it; a gap, never
// a wait, when the writer is behind; no recording at all with frame generation on; a clean stop when the disk is "full"; and sessions the toggle starts and stops, each its
// own folder holding exactly the frames presented while it ran, numbered from 0. Ring mode (the ring_ cases) is checked the same way, against gpk.h, the format's CPU
// reference, which decodes every saved frame: a clip holds exactly the frames presented in [T - N, T], each decoded bit for bit to the picture presented. Bursts in
// memory (DM_BURST_MODE=gpk, the burst_ cases) hold the presents of their first DM_BURST_S seconds, at any frame rate, decoded the same way.
#include <dirent.h>
#define nvn_game_fps nvn_game_fps_mtl_default
#include "../nvn/nvn_mtl.m"
#undef nvn_game_fps
#define g_ft g_ft_hle
#include "../nvn/hle_nvn.c"
#undef g_ft
void *front_metal_layer(void) { return NULL; }
module_t *module_of(const void *p) { (void)p; return NULL; }
module_t *g_mod; int g_nmod;
void svc_thread_dump(void) {}
uint64_t now_ns(void) { return bp_now(); }
static int checks, failed;
#define CHECK(name, ok) do { int pass = !!(ok); checks++; failed += !pass; printf("%s: %s\n", name, pass ? "PASS" : "FAIL"); } while (0)
enum { N = 8 };
// Frame i's texel (x, y): every texel of every frame differs from its neighbours and from the same texel of other frames
static void texel(unsigned i, int x, int y, uint8_t px[4]) { px[0] = (uint8_t)(x + N * y); px[1] = (uint8_t)(10 + i); px[2] = (uint8_t)(200 - x - y); px[3] = 255; }
static tex_t source(unsigned i) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:N height:N mipmapped:NO];
    d.storageMode = MTLStorageModeShared; d.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> mt = [g_dev newTextureWithDescriptor:d]; uint8_t bytes[N * N * 4];
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) texel(i, x, y, bytes + 4 * (y * N + x));
    [mt replaceRegion:MTLRegionMake2D(0, 0, N, N) mipmapLevel:0 withBytes:bytes bytesPerRow:N * 4];
    tex_t t = {.magic=MAGIC('T','E','X',0), .serial=91001+i};
    t.d.width = t.d.height = N; t.d.depth = t.d.levels = t.d.samples = 1;
    t.d.target = NVN_TEXTURE_TARGET_2D; t.d.format = NVN_FORMAT_RGBA8;
    serial_put(t.serial, mt); res_add(mt); res_commit(); return t;
}
static uint64_t present(const tex_t *t, const int crop[4]) {   // returns how long the present took, ns
    uint64_t t0 = now_ns();
    present_enqueue(t, 1. / 60, crop, 0, 0, NULL);
    uint64_t dt = now_ns() - t0;
    mtl_present_flush(); snap_commit_wait(g_snap_v);
    [g_snap_ev waitUntilSignaledValue:g_snap_v timeoutMS:2000];
    return dt;
}
static uint64_t writer_count(void) { __block uint64_t n = 0; dispatch_sync(g_drec_q, ^{ n = g_drec_written + g_drec_gaps; }); return n; }
static int settle(uint64_t want) {   // the writer has handled `want` frames (written or gaps), within 2 s
    for (int i = 0; i < 400; i++) { if (writer_count() >= want) return 1; usleep(5000); }
    return 0;
}
static char g_dir[512]; static const char *g_sess = "rec-001";
static long file_size(const char *name) { char p[1024]; snprintf(p, sizeof p, "%s/%s/%s", g_dir, g_sess, name); struct stat st; return stat(p, &st) ? -1 : (long)st.st_size; }
static int read_file(const char *name, uint8_t *out, size_t n) {
    char p[1024]; snprintf(p, sizeof p, "%s/%s/%s", g_dir, g_sess, name); FILE *f = fopen(p, "rb"); if (!f) return 0;
    size_t got = fread(out, 1, n, f); fclose(f); return got == n;
}
static int lines(const char *name, char out[][256], int max) {   // the data lines (the header skipped)
    char p[1024]; snprintf(p, sizeof p, "%s/%s/%s", g_dir, g_sess, name); FILE *f = fopen(p, "r"); if (!f) return -1;
    char l[256]; int n = 0; if (!fgets(l, sizeof l, f)) { fclose(f); return 0; }
    while (n < max && fgets(out[n], 256, f)) n++;
    fclose(f); return n;
}
static int frame_matches(const uint8_t *got, unsigned i, int x0, int y0, int w, int h) {
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint8_t want[4]; texel(i, x0 + x, y0 + y, want);
        if (memcmp(got + 4 * (y * w + x), want, 4)) return 0;
    }
    return 1;
}
// Seven frames, segments of three: three segments of 3, 3 and 1, every frame's pixels in its place
static void frames_case(void) {
    tex_t t[7]; for (unsigned i = 0; i < 7; i++) t[i] = source(i);
    for (unsigned i = 0; i < 7; i++) present(&t[i], NULL);
    CHECK("the writer took all seven frames", settle(7));
    drec_exit();
    char p[1024]; snprintf(p, sizeof p, "%s/rec-002", g_dir); struct stat st;
    CHECK("one session folder, rec-001", file_size("frames.tsv") > 0 && stat(p, &st) != 0);
    char seg[8][256]; int ns = lines("segments.tsv", seg, 8);
    CHECK("three segments", ns == 3);
    if (ns == 3) {
        CHECK("segment 0: 8x8 rgba8 top_down from frame 0", !strcmp(seg[0], "0\t8\t8\trgba8\ttop_down\t0\n"));
        CHECK("segment 1 from frame 3", !strcmp(seg[1], "1\t8\t8\trgba8\ttop_down\t3\n"));
        CHECK("segment 2 from frame 6", !strcmp(seg[2], "2\t8\t8\trgba8\ttop_down\t6\n"));
    }
    CHECK("segment sizes 3, 3 and 1 frames", file_size("seg-00000.raw") == 3 * N * N * 4 && file_size("seg-00001.raw") == 3 * N * N * 4 && file_size("seg-00002.raw") == N * N * 4);
    CHECK("no segment left as .part", file_size("seg-00000.part") < 0 && file_size("seg-00002.part") < 0);
    uint8_t buf[3 * N * N * 4]; int all = 1;
    for (unsigned i = 0; i < 7; i++) {
        char name[32]; snprintf(name, sizeof name, "seg-%05u.raw", i / 3);
        long n = (i / 3 < 2 ? 3 : 1) * N * N * 4;
        all &= read_file(name, buf, (size_t)n) && frame_matches(buf + (i % 3) * N * N * 4, i, 0, 0, N, N);
    }
    CHECK("every frame's pixels, in order", all);
    char fr[16][256]; int nf = lines("frames.tsv", fr, 16), ok = nf == 8 && strstr(fr[7], "ended: the game quit") != NULL;
    for (int i = 0; ok && i < 7; i++) {
        unsigned long long f, gf, ns2; long sg; unsigned long long ix; char gap[64] = "";
        ok = sscanf(fr[i], "%llu\t%llu\t%llu\t%ld\t%llu\t%63[^\n]", &f, &gf, &ns2, &sg, &ix, gap) == 5 && f == (unsigned)i && sg == i / 3 && ix == (unsigned)(i % 3);
    }
    CHECK("frames.tsv: seven frames, numbered, with segment and index, no gap, then why the session ended", ok);
}
// The crop the screen shows (x 2, y 1, 4x3) and nothing outside it
static void crop_case(void) {
    tex_t t = source(5); int crop[4] = {2, 1, 4, 3};
    present(&t, crop);
    CHECK("the writer took the frame", settle(1));
    drec_exit();
    uint8_t buf[4 * 3 * 4];
    CHECK("segment holds exactly 4x3 pixels", file_size("seg-00000.raw") == 4 * 3 * 4);
    CHECK("they are the crop's pixels", read_file("seg-00000.raw", buf, sizeof buf) && frame_matches(buf, 5, 2, 1, 4, 3));
    char seg[2][256];
    CHECK("segments.tsv records 4x3", lines("segments.tsv", seg, 2) == 1 && !strncmp(seg[0], "0\t4\t3\t", 6));
}
// The writer held: the ring's buffers fill, the next four presents are gaps, and no present waits for the writer
static void gap_case(void) {
    enum { NP = DREC_RING + 4 };
    tex_t t[NP]; for (unsigned i = 0; i < NP; i++) t[i] = source(i);
    dispatch_semaphore_t hold = dispatch_semaphore_create(0);
    dispatch_async(g_drec_q, ^{ dispatch_semaphore_wait(hold, DISPATCH_TIME_FOREVER); });
    uint64_t longest = 0;
    for (unsigned i = 0; i < NP; i++) { uint64_t dt = present(&t[i], NULL); if (dt > longest) longest = dt; }
    CHECK("no present waited for the held writer", longest < 50000000ull);
    dispatch_semaphore_signal(hold);
    CHECK("the writer handled every frame", settle(NP));
    __block uint64_t w = 0, g = 0; dispatch_sync(g_drec_q, ^{ w = g_drec_written; g = g_drec_gaps; });
    CHECK("a ring's worth written, four gaps", w == DREC_RING && g == NP - DREC_RING);
    drec_exit();
    char fr[64][256]; int nf = lines("frames.tsv", fr, 64), gaps = 0;
    for (int i = 0; i < nf; i++) gaps += strstr(fr[i], "the writer is behind") != NULL;
    CHECK("frames.tsv names the four gaps and their reason", nf == NP + 1 && gaps == NP - DREC_RING);
    CHECK("the frames written fill one segment", file_size("seg-00000.raw") == DREC_RING * N * N * 4);
}
// Frame generation on: nothing is recorded, not even a folder
static void framegen_case(void) {
    CHECK("recording refuses with frame generation on", !drec_on());
    DIR *d = opendir(g_dir); int any = 0; struct dirent *e;
    if (d) { while ((e = readdir(d))) any |= !strncmp(e->d_name, "rec-", 4); closedir(d); }
    CHECK("no session folder made", !any);
}
// Less free space than asked for: the first segment never opens, the stop is written, and presents go on
static void full_case(void) {
    tex_t t = source(1);
    uint64_t dt = present(&t, NULL);
    __block int st = 0;
    for (int i = 0; i < 400 && st != 3; i++) { dispatch_sync(g_drec_q, ^{ st = g_drec; }); if (st != 3) usleep(5000); }
    CHECK("recording stopped at the first segment, shown as not recording", st == 3 && writer_count() == 0 && dm_gfx_record_state() == 0);
    char fr[4][256]; int nf = lines("frames.tsv", fr, 4);
    CHECK("frames.tsv says why", nf == 1 && strstr(fr[0], "stopped: less than") != NULL);
    CHECK("no segment written", file_size("seg-00000.part") < 0 && file_size("seg-00000.raw") < 0);
    CHECK("the present did not wait", dt < 50000000ull);
    CHECK("a later present still works", present(&t, NULL) < 50000000ull);
}
static int state_is(int want) { for (int i = 0; i < 400; i++) { if (dm_gfx_record_state() == want) return 1; usleep(5000); } return 0; }
static void drec_ctl_flush(void) { dispatch_sync(g_drec_ctl, ^{}); }
static int session_matches(const char *sess, unsigned first, unsigned n) {   // the session holds frames first .. first + n - 1, numbered from 0, then why it ended
    g_sess = sess; uint8_t buf[N * N * 4]; char fr[16][256]; int nf = lines("frames.tsv", fr, 16), ok = nf == (int)n + 1 && file_size("seg-00000.raw") == (long)n * N * N * 4;
    for (unsigned i = 0; ok && i < n; i++) {
        unsigned long long f; ok = sscanf(fr[i], "%llu", &f) == 1 && f == i;
        char name[] = "seg-00000.raw"; FILE *fp = NULL; char p[1024]; snprintf(p, sizeof p, "%s/%s/%s", g_dir, sess, name);
        ok = ok && (fp = fopen(p, "rb")) && !fseek(fp, (long)i * N * N * 4, SEEK_SET) && fread(buf, 1, sizeof buf, fp) == sizeof buf && frame_matches(buf, first + i, 0, 0, N, N);
        if (fp) fclose(fp);
    }
    ok = ok && strstr(fr[n], "ended: the player stopped it") != NULL;
    g_sess = "rec-001"; return ok;
}
// Paused at launch; the toggle records 4 frames, pauses over 2, records 3: two sessions, each with exactly its frames, numbered from 0
static void toggle_case(void) {
    tex_t t[12]; for (unsigned i = 0; i < 12; i++) t[i] = source(i);
    CHECK("paused at launch", dm_gfx_record_state() == 0);
    for (unsigned i = 0; i < 3; i++) present(&t[i], NULL);
    CHECK("nothing recorded while paused", file_size("frames.tsv") < 0);
    CHECK("the toggle asks for a start", dm_gfx_record_toggle() == 1);
    CHECK("a session runs", state_is(1));
    uint64_t longest = 0;
    for (unsigned i = 3; i < 7; i++) { uint64_t dt = present(&t[i], NULL); if (dt > longest) longest = dt; }
    CHECK("the toggle asks for a stop", dm_gfx_record_toggle() == 0);
    drec_ctl_flush();
    CHECK("paused again", dm_gfx_record_state() == 0);
    for (unsigned i = 7; i < 9; i++) present(&t[i], NULL);
    CHECK("the second start", dm_gfx_record_toggle() == 1 && state_is(1));
    for (unsigned i = 9; i < 12; i++) { uint64_t dt = present(&t[i], NULL); if (dt > longest) longest = dt; }
    dm_gfx_record_toggle(); drec_ctl_flush();
    CHECK("no present waited", longest < 50000000ull);
    CHECK("session 1: frames 3 to 6, numbered 0 to 3, closed by the player", session_matches("rec-001", 3, 4));
    CHECK("session 2: frames 9 to 11, numbered 0 to 2, closed by the player", session_matches("rec-002", 9, 3));
    g_sess = "rec-003"; CHECK("no third session", file_size("frames.tsv") < 0); g_sess = "rec-001";
    CHECK("no segment left as .part", file_size("seg-00000.part") < 0);
}
// ---------- Ring mode (DM_RECORD_MODE=ring) ----------
#include "gpk.h"
enum { RW = 64, RH = 16, RK = 4 };   // the ring cases' pictures; the ring of ring_full and ring_local holds RK of them
static uint64_t g_t;   // the host time the ring sees, set by each case (g_drec_clock)
static uint64_t test_clock(void) { return g_t; }
static int test_netfs(const char *path, char *fs, size_t n) { struct stat st; if (stat(path, &st)) return -1; snprintf(fs, n, "smbfs"); return 1; }   // TMPDIR counts as the NAS
// Ring frame i's pixel (RGBA). Planes as gpk sees them: G noise; R - G and B - G noise below 128, plus 12 + i, so that no plane value wraps and every residual but the
// first pixel's is the same in every frame. That one is 12 + i, in a group whose 31 other residuals are 0 (the first 32 pixels of row 0 have R = B = G + 12 + i), so
// it is one of gpk's 32-bit escape codes and every frame compresses to the same size (main checks this against gpk.h). i < 100.
static void rpix(unsigned i, int x, int y, uint8_t px[4]) {
    uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    uint8_t g = (uint8_t)h, d1 = (h >> 8) & 127, d2 = (h >> 16) & 127;
    if (y == 0 && x < 32) d1 = d2 = 0;
    px[0] = (uint8_t)(g + d1 + 12 + i); px[1] = g; px[2] = (uint8_t)(g + d2 + 12 + i); px[3] = 255;
}
static void rpicture(unsigned i, uint8_t *rgba) { for (int y = 0; y < RH; y++) for (int x = 0; x < RW; x++) rpix(i, x, y, rgba + 4 * (y * RW + x)); }
static size_t rsize(unsigned i) {   // frame i's bytes in a segment, by gpk.h: the 16-byte header and its words
    uint8_t rgba[RW * RH * 4], bgra[RW * RH * 4]; rpicture(i, rgba);
    for (int p = 0; p < RW * RH; p++) { bgra[4 * p] = rgba[4 * p + 2]; bgra[4 * p + 1] = rgba[4 * p + 1]; bgra[4 * p + 2] = rgba[4 * p]; bgra[4 * p + 3] = 255; }
    uint32_t *w = calloc(gpk_bound_words(RW, RH), 4); uint64_t bits = gpk_encode(bgra, RW, RH, GPK_DEFAULT, w); free(w);
    return 16 + 4 * (size_t)((bits + 31) / 32);
}
static tex_t rsource(unsigned i) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:RW height:RH mipmapped:NO];
    d.storageMode = MTLStorageModeShared; d.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> mt = [g_dev newTextureWithDescriptor:d]; uint8_t bytes[RW * RH * 4]; rpicture(i, bytes);
    [mt replaceRegion:MTLRegionMake2D(0, 0, RW, RH) mipmapLevel:0 withBytes:bytes bytesPerRow:RW * 4];
    tex_t t = {.magic=MAGIC('T','E','X',0), .serial=92001+i};
    t.d.width = RW; t.d.height = RH; t.d.depth = t.d.levels = t.d.samples = 1;
    t.d.target = NVN_TEXTURE_TARGET_2D; t.d.format = NVN_FORMAT_RGBA8;
    serial_put(t.serial, mt); res_add(mt); res_commit(); return t;
}
static uint64_t g_pause_ns; static unsigned g_pause_after = ~0u;   // a pause in presenting after one frame (ring_timer)
static uint64_t rt(unsigned i) { return 1000000000ull + i * 100000000ull + (i > g_pause_after ? g_pause_ns : 0); }   // frame i's host time: 10 a second from 1 s
static uint64_t g_longest; static unsigned g_longest_at;   // the longest present of a ring case, ns, and its frame
static void ring_idle(void) {   // every frame presented so far is in the ring or a gap, and every trigger is saved (the writer may still be writing)
    for (int i = 0; i < 400; i++) {
        pthread_mutex_lock(&g_dring_mu); int busy = g_dring_npend > 0;
        for (int k = 0; k < DRING_ENC; k++) busy |= atomic_load(&g_dring_enc[k].busy);
        pthread_mutex_unlock(&g_dring_mu);
        if (!busy) break;
        usleep(5000);
    }
    dispatch_sync(g_dring_q, ^{});
}
static void rpresent(const tex_t *t, unsigned i) {   // frame i at its host time, then the test waits for it to reach the ring, so a busy encoder never makes a gap the case did not ask for
    g_t = rt(i); uint64_t dt = present(t, NULL); if (dt > g_longest) { g_longest = dt; g_longest_at = i; }
    ring_idle();
}
static void button(uint64_t T) { g_t = T; CHECK("the button saves a clip", dm_gfx_record_toggle() == 2); ring_idle(); }
static void writer_done(void) { ring_idle(); dispatch_sync(g_dring_wq, ^{}); }
static dispatch_semaphore_t writer_hold(void) { dispatch_semaphore_t h = dispatch_semaphore_create(0); dispatch_async(g_dring_wq, ^{ dispatch_semaphore_wait(h, DISPATCH_TIME_FOREVER); }); return h; }
static char *slurp(const char *clip, const char *name, long *n) {
    char p[1024]; snprintf(p, sizeof p, "%s/%s/%s", g_dir, clip, name); FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = calloc(1, (size_t)len + 1); if (fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); b = NULL; }
    fclose(f); if (n) *n = len; return b;
}
static int has(const char *clip, const char *name, const char *text) { char *b = slurp(clip, name, NULL); int ok = b && strstr(b, text); free(b); return ok; }
// Clip `clip` holds the presents first .. last in order, each at its host time: those from gap_first to gap_last as gaps with reason why, the others as frames, in
// segment 0 in order, each decoding by gpk.h bit for bit to the picture presented. Then the line that ends it, and DONE.
static int ring_clip(const char *clip, unsigned first, unsigned last, unsigned gap_first, unsigned gap_last, const char *why) {
    g_sess = clip; char fr[128][256]; int nf = lines("frames.tsv", fr, 128), n = (int)(last - first + 1), ok = nf == n + 1;
    if (!ok) printf("  %s: %d lines in frames.tsv, not %d\n", clip, nf, n + 1);
    long len = 0; char *seg = slurp(clip, "seg-00000.gpk", &len); long at = 0; unsigned idx = 0;
    for (int j = 0; ok && j < n; j++) {
        unsigned f = first + (unsigned)j; unsigned long long rf, gf, ns; char rest[200] = "";
        ok = sscanf(fr[j], "%llu\t%llu\t%llu\t%199[^\n]", &rf, &gf, &ns, rest) >= 3 && rf == f && ns == rt(f);
        if (f >= gap_first && f <= gap_last) ok = ok && !strcmp(rest, why);   // (the format's tab takes the empty segment and index too)
        else {
            char want[64]; snprintf(want, sizeof want, "0\t%u\t", idx++); ok = ok && !strcmp(rest, want);
            const uint32_t *h = seg && at + 16 <= len ? (const uint32_t *)(seg + at) : NULL;
            ok = ok && h && h[0] == GPK_MAGIC && h[1] == RW && h[2] == RH && at + 16 + 4 * (long)((h[3] + 31) / 32) <= len;
            if (ok) {
                uint8_t bgra[RW * RH * 4], rgba[RW * RH * 4]; rpicture(f, rgba);
                ok = gpk_decode((const uint32_t *)(seg + at + 16), RW, RH, GPK_DEFAULT, bgra) == h[3];
                for (int p = 0; ok && p < RW * RH; p++) ok = bgra[4 * p] == rgba[4 * p + 2] && bgra[4 * p + 1] == rgba[4 * p + 1] && bgra[4 * p + 2] == rgba[4 * p];
                at += 16 + 4 * (long)((h[3] + 31) / 32);
            }
        }
        if (!ok) printf("  %s: frame %u is not as presented: %s", clip, f, fr[j]);
    }
    if (ok && at != len) { printf("  %s: %ld bytes of segment 0 left over\n", clip, len - at); ok = 0; }
    ok = ok && strstr(fr[n], "ended: the clip is complete") && has(clip, "DONE", "end\tcomplete") && has(clip, "segments.tsv", "0\t64\t16\tgpk\ttop_down\t");
    free(seg); g_sess = "rec-001"; return ok;
}
// A button press saves the frames of [T - N, T], both ends included; a second press whose window reaches the clip still being written joins it; a later one starts after
// the last clip's window. N = 1 s, presents every 100 ms.
static void ring_window_case(void) {
    tex_t t[22]; for (unsigned i = 0; i < 22; i++) t[i] = rsource(i);
    CHECK("no ring memory before the first frame", !g_dring_mem);
    for (unsigned i = 0; i <= 15; i++) rpresent(&t[i], i);
    CHECK("the ring made at the first frame", g_dring_mem != NULL);
    dispatch_semaphore_t hold = writer_hold();
    button(rt(15));   // window [rt(5), rt(15)]: frames 5 to 15
    CHECK("the light shows the button's clip while it is written", dm_gfx_record_state() == 1);
    for (unsigned i = 16; i <= 18; i++) rpresent(&t[i], i);
    button(rt(18));   // window [rt(8), rt(18)], which reaches the clip being written: it joins, adding 16 to 18
    dispatch_semaphore_signal(hold); writer_done();
    CHECK("the light off once the clip is written", dm_gfx_record_state() == 0);
    CHECK("rec-001: frames 5 to 18, each as presented", ring_clip("rec-001", 5, 18, ~0u, 0, NULL));
    CHECK("rec-001: both presses, at their host times, selected", has("rec-001", "clip.json", "\"triggers\": [{\"kind\": \"button\", \"host_ns\": 2500000000, ") &&
          has("rec-001", "clip.json", "{\"kind\": \"button\", \"host_ns\": 2800000000, ") && has("rec-001", "clip.json", "\"selected\": true"));
    CHECK("rec-001: 14 frames, no gap, the ring not short, following nothing", has("rec-001", "clip.json", "\"frames\": 14, \"gaps\": 0, \"width\": 64, \"height\": 16") &&
          has("rec-001", "clip.json", "\"ring_short\": false, \"window_cut\": null, \"follows\": null"));
    for (unsigned i = 19; i <= 21; i++) rpresent(&t[i], i);
    button(rt(21));   // window [rt(11), rt(21)]; rec-001's ended at rt(18): frames 19 to 21
    writer_done();
    CHECK("rec-002: frames 19 to 21, after rec-001's window, no frame in both", ring_clip("rec-002", 19, 21, ~0u, 0, NULL));
    CHECK("rec-002 follows rec-001", has("rec-002", "clip.json", "\"window_cut\": \"the previous clip's window ended inside this one's\", \"follows\": \"rec-001\""));
    g_sess = "rec-003"; CHECK("no third clip", file_size("clip.json") < 0); g_sess = "rec-001";
    CHECK("no present waited", g_longest < 50000000ull);
}
// The ring holds RK frames; a press freezes all of them, and while the writer is held every present after it is a gap, never a wait. A later clip lists those gaps.
static void ring_full_case(void) {
    tex_t t[18]; for (unsigned i = 0; i < 18; i++) t[i] = rsource(i);
    for (unsigned i = 0; i <= 9; i++) rpresent(&t[i], i);   // the ring keeps 6 to 9
    dispatch_semaphore_t hold = writer_hold();
    button(rt(9));   // window [rt(-1), rt(9)]: frames 6 to 9 are all the ring has
    for (unsigned i = 10; i <= 15; i++) rpresent(&t[i], i);
    CHECK("no present waited while the ring was frozen", g_longest < 50000000ull);
    dispatch_semaphore_signal(hold); writer_done();
    CHECK("rec-001: frames 6 to 9", ring_clip("rec-001", 6, 9, ~0u, 0, NULL));
    CHECK("rec-001: the ring held less than the window", has("rec-001", "clip.json", "\"frames\": 4, \"gaps\": 0, ") && has("rec-001", "clip.json", "\"ring_short\": true"));
    for (unsigned i = 16; i <= 17; i++) rpresent(&t[i], i);
    button(rt(17));   // window [rt(7), rt(17)], after rec-001's at rt(9): 10 to 15 were gaps, 16 and 17 frames
    writer_done();
    CHECK("rec-002: gaps 10 to 15 with their reason, then frames 16 and 17", ring_clip("rec-002", 10, 17, 10, 15, "the ring is full of frames still being saved"));
    CHECK("rec-002: 2 frames and 6 gaps", has("rec-002", "clip.json", "\"frames\": 2, \"gaps\": 6, "));
    CHECK("no present waited", g_longest < 50000000ull);
}
// The timer: seed 3856, a mean of 0.05 min. Its first gap is 3892327454 ns (Nakawari's tools/burstlayer/test/rectimer.py, the timer written from the plan, not from this
// code). Counted from present to present, at most 1 s a step: 0.1 s steps, but the step after frame 9 is a 5 s pause, which counts 1 s; so 3.8 s at frame 29, 3.9 s at
// frame 30, where it fires: the clip is frames 20 to 30, and nothing lights up.
static void ring_timer_case(void) {
    tex_t t[36]; for (unsigned i = 0; i < 36; i++) t[i] = rsource(i);
    int lit = 0;
    for (unsigned i = 0; i < 36; i++) { rpresent(&t[i], i); lit |= dm_gfx_record_state() != 0; }
    writer_done();
    CHECK("the timer's clip is frames 20 to 30", ring_clip("rec-001", 20, 30, ~0u, 0, NULL));
    char want[200]; snprintf(want, sizeof want, "\"triggers\": [{\"kind\": \"timer\", \"host_ns\": %llu, ", (unsigned long long)rt(30));
    CHECK("one trigger, the timer's, at frame 30's host time", has("rec-001", "clip.json", want) && !has("rec-001", "clip.json", "\"button\""));
    CHECK("the seed and mean in clip.json, not selected", has("rec-001", "clip.json", "\"selected\": false, \"timer\": {\"on\": true, \"mean_min\": 0.05, \"seed\": 3856}"));
    g_sess = "rec-002"; CHECK("no second clip", file_size("clip.json") < 0); g_sess = "rec-001";
    CHECK("the light never showed the timer", !lit);
}
// The folder not on a network disk: the clip is not written, the log says why, its frames are freed (the presents after it reach the ring), and the next clip, with the
// folder now counted as the NAS, holds them
static void ring_local_case(void) {
    char logp[600]; snprintf(logp, sizeof logp, "%s.log", g_dir);
    fflush(stderr); int fd = open(logp, O_WRONLY | O_CREAT | O_TRUNC, 0644), saved = dup(2); dup2(fd, 2); close(fd);
    tex_t t[8]; for (unsigned i = 0; i < 8; i++) t[i] = rsource(i);
    for (unsigned i = 0; i <= 3; i++) rpresent(&t[i], i);
    button(rt(3)); writer_done();
    struct stat st; CHECK("no folder made", stat(g_dir, &st) != 0);
    for (unsigned i = 4; i <= 7; i++) rpresent(&t[i], i);   // a ring of RK: these land only if 0 to 3 were freed
    g_drec_netfs = test_netfs;
    button(rt(7)); writer_done();
    fflush(stderr); dup2(saved, 2); close(saved);
    FILE *f = fopen(logp, "r"); char l[1024]; int said = 0;
    while (f && fgets(l, sizeof l, f)) said |= strstr(l, "DM_RECORD: button save not written: ") && strstr(l, "not a network disk (smbfs, nfs, afpfs or webdav)");
    if (f) fclose(f);
    unlink(logp);
    CHECK("the log says why the clip was not written", said);
    CHECK("the next clip: frames 4 to 7, none a gap", ring_clip("rec-001", 4, 7, ~0u, 0, NULL));
}
// ---------- Bursts compressed in memory (DM_BURST_MODE=gpk) ----------
// A burst holds the presents of its first DM_BURST_S seconds, counted from its first present (the first after the press): present j is in it when t_j - t_0 < S, and
// the first present at or past S ends it without joining. S = 0.1 s: 10 presents at 100 fps, 25 at 250 fps. Frames are numbered from 0, each decodes by gpk.h bit for
// bit to the picture presented, and DONE comes last. A count asked for ("burst 7") is exactly that many presents.
static uint64_t g_bt0, g_bstep;   // the burst cases' host time: present i at g_bt0 + i * g_bstep
static uint64_t bt(unsigned i) { return g_bt0 + i * g_bstep; }
static void burst_idle(void) {   // every present so far is stored (a frame or a gap) and handed to the writer
    for (int i = 0; i < 400; i++) {
        int busy = 0; for (int k = 0; k < DBURST_ENC; k++) busy |= atomic_load(&g_dburst_enc[k].busy);
        if (!busy) break;
        usleep(5000);
    }
    dispatch_sync(g_dring_q, ^{});
}
static void burst_written(void) { burst_idle(); dispatch_sync(g_dburst_wq, ^{}); dispatch_sync(g_dburst_wq, ^{}); }
static uint64_t bpresent(const tex_t *t, unsigned i) { g_t = bt(i); uint64_t dt = present(t, NULL); if (dt > g_longest) { g_longest = dt; g_longest_at = i; } burst_idle(); return dt; }
// Burst `name` holds presents first .. first + n - 1 (pictures pic0 + j), numbered from 0, at their host times; presents gap_first .. gap_last of it (numbered in the
// burst) as gaps with reason why. Then the line that ends it, capture.json and DONE.
static int burst_holds(const char *name, unsigned first, unsigned n, unsigned pic0, unsigned gap_first, unsigned gap_last, const char *why) {
    g_sess = name; char fr[128][256]; int nf = lines("frames.tsv", fr, 128), ok = nf == (int)n + 1;
    if (!ok) printf("  %s: %d lines in frames.tsv, not %u\n", name, nf, n + 1);
    long len = 0; char *seg = slurp(name, "seg-00000.gpk", &len); long at = 0; unsigned idx = 0, frames = 0;
    for (unsigned j = 0; ok && j < n; j++) {
        unsigned long long rf, gf, ns; char rest[200] = "";
        ok = sscanf(fr[j], "%llu\t%llu\t%llu\t%199[^\n]", &rf, &gf, &ns, rest) >= 3 && rf == j && ns == bt(first + j);
        if (j >= gap_first && j <= gap_last) ok = ok && !strcmp(rest, why);
        else {
            char want[64]; snprintf(want, sizeof want, "0\t%u\t", idx++); ok = ok && !strcmp(rest, want); frames++;
            const uint32_t *h = seg && at + 16 <= len ? (const uint32_t *)(seg + at) : NULL;
            ok = ok && h && h[0] == GPK_MAGIC && h[1] == RW && h[2] == RH && at + 16 + 4 * (long)((h[3] + 31) / 32) <= len;
            if (ok) {
                uint8_t bgra[RW * RH * 4], rgba[RW * RH * 4]; rpicture(pic0 + j, rgba);
                ok = gpk_decode((const uint32_t *)(seg + at + 16), RW, RH, GPK_DEFAULT, bgra) == h[3];
                for (int p = 0; ok && p < RW * RH; p++) ok = bgra[4 * p] == rgba[4 * p + 2] && bgra[4 * p + 1] == rgba[4 * p + 1] && bgra[4 * p + 2] == rgba[4 * p];
                at += 16 + 4 * (long)((h[3] + 31) / 32);
            }
        }
        if (!ok) printf("  %s: present %u is not as presented: %s\n", name, j, fr[j]);
    }
    if (ok && at != len) { printf("  %s: %ld bytes of segment 0 left over\n", name, len - at); ok = 0; }
    char cj[160]; snprintf(cj, sizeof cj, "\"presents\": %u, \"frames\": %u, \"gaps\": %u, ", n, frames, n - frames);
    char done[120]; snprintf(done, sizeof done, "frames\t%u\ngaps\t%u\nwidth\t64\nheight\t16\nformat\tgpk\nend\tcomplete\n", frames, n - frames);
    ok = ok && strstr(fr[n], "ended: the burst is complete") && has(name, "capture.json", cj) && has(name, "DONE", done)
         && (!frames || has(name, "segments.tsv", "0\t64\t16\tgpk\ttop_down\t"));
    if (!ok) printf("  %s: its end, capture.json, DONE or segments.tsv is not as expected\n", name);
    free(seg); g_sess = "rec-001"; return ok;
}
static void burst_time_case(void) {
    tex_t t[100]; for (unsigned i = 0; i < 100; i++) t[i] = rsource(i);
    g_bt0 = 1000000000ull; g_bstep = 10000000ull;   // 100 fps
    for (unsigned i = 0; i < 3; i++) bpresent(&t[i], i);
    CHECK("a press starts a burst by time", dm_gfx_burst(0) == 1 && dm_gfx_burst_left() == 1);
    CHECK("a second press while it runs starts nothing", dm_gfx_burst(0) == 0);
    int lit = 1;
    for (unsigned i = 3; i <= 12; i++) { bpresent(&t[i], i); lit &= dm_gfx_burst_left() == 1; }
    CHECK("the light shows the burst through its 10th present", lit);
    bpresent(&t[13], 13);
    CHECK("the present 0.1 s after the first ends it", dm_gfx_burst_left() == 0);
    for (unsigned i = 14; i <= 16; i++) bpresent(&t[i], i);
    burst_written();
    CHECK("burst-001: presents 3 to 12, 10 frames at 100 fps", burst_holds("burst-001", 3, 10, 3, ~0u, 0, NULL));
    CHECK("nothing left to write", dm_gfx_burst_writing() == 0 && atomic_load(&g_dburst_held) == 0);
    g_bt0 = 3000000000ull; g_bstep = 4000000ull;   // 250 fps, pictures 40 to 79
    CHECK("the next press starts burst-002", dm_gfx_burst(0) == 1);
    for (unsigned i = 0; i < 30; i++) bpresent(&t[40 + i], i);
    burst_written();
    CHECK("burst-002: 25 frames at 250 fps, the same 0.1 s", burst_holds("burst-002", 0, 25, 40, ~0u, 0, NULL));
}
static void burst_count_case(void) {
    tex_t t[12]; for (unsigned i = 0; i < 12; i++) t[i] = rsource(i);
    g_bt0 = 1000000000ull; g_bstep = 50000000ull;   // 20 fps: 7 presents span 0.3 s, past DM_BURST_S, which a count overrides
    CHECK("\"burst 7\" starts a burst of 7", dm_gfx_burst(7) == 7);
    for (unsigned i = 0; i < 6; i++) bpresent(&t[i], i);
    CHECK("running after 6", dm_gfx_burst_left() == 1);
    bpresent(&t[6], 6);
    CHECK("ended by its 7th present", dm_gfx_burst_left() == 0);
    for (unsigned i = 7; i < 12; i++) bpresent(&t[i], i);
    burst_written();
    CHECK("burst-001: exactly presents 0 to 6", burst_holds("burst-001", 0, 7, 0, ~0u, 0, NULL));
}
// The writer held, and memory for RK frames and half of another: the next presents are gaps with their reason, never a wait; the burst is written whole once released
static void burst_mem_case(void) {
    tex_t t[12]; for (unsigned i = 0; i < 12; i++) t[i] = rsource(i);
    g_bt0 = 1000000000ull; g_bstep = 10000000ull;
    dispatch_semaphore_t h = dispatch_semaphore_create(0); dispatch_async(g_dburst_wq, ^{ dispatch_semaphore_wait(h, DISPATCH_TIME_FOREVER); });
    CHECK("a burst starts", dm_gfx_burst(0) == 1);
    for (unsigned i = 0; i <= 10; i++) bpresent(&t[i], i);
    CHECK("10 presents wait to be written", dm_gfx_burst_writing() == 10);
    dispatch_semaphore_signal(h); burst_written();
    CHECK("burst-001: frames 0 to 3, then gaps 4 to 9 with their reason", burst_holds("burst-001", 0, 10, 0, 4, 9, "the frames held for the writer fill DM_BURST_MEM_GB"));
    CHECK("no present waited (under 20 ms each)", g_longest < 20000000ull);
}
// The ring's queue held, so no encoder slot frees: DBURST_ENC presents take the slots, the next waits DBURST_WAIT_MS for one and then is a gap
static void burst_slots_case(void) {
    tex_t t[11]; for (unsigned i = 0; i < 11; i++) t[i] = rsource(i);
    g_bt0 = 1000000000ull; g_bstep = 10000000ull;
    CHECK("a burst starts", dm_gfx_burst(0) == 1);
    dispatch_semaphore_t h = dispatch_semaphore_create(0); dispatch_async(g_dring_q, ^{ dispatch_semaphore_wait(h, DISPATCH_TIME_FOREVER); });
    uint64_t dt[6];
    for (unsigned i = 0; i < 5; i++) { g_t = bt(i); dt[i] = present(&t[i], NULL); }
    dispatch_semaphore_signal(h);
    dt[5] = bpresent(&t[5], 5);
    for (unsigned i = 6; i <= 10; i++) bpresent(&t[i], i);   // present 10, 0.1 s after the first, ends it
    burst_written();
    printf("  presents 0 to 4 took %.1f %.1f %.1f %.1f %.1f ms\n", dt[0] / 1e6, dt[1] / 1e6, dt[2] / 1e6, dt[3] / 1e6, dt[4] / 1e6);
    CHECK("the fifth present waited for a slot, then gave up", dt[4] >= DBURST_WAIT_MS * 1000000ull && dt[3] < 20000000ull);
    CHECK("burst-001: frames 0 to 3, present 4 a gap with its reason, then frames 5 to 9", burst_holds("burst-001", 0, 10, 0, 4, 4, "the encoder was still busy with earlier frames after 100 ms (DBURST_WAIT_MS)"));
}
static void longest_said(void) { printf("  the longest present: %.2f ms, frame %u\n", g_longest / 1e6, g_longest_at); }
int main(int argc, char **argv) { @autoreleasepool {
    alarm(15); setbuf(stdout, NULL);
    if (argc != 2) return 2;
    snprintf(g_dir, sizeof g_dir, "%s/t_record.%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    setenv("DM_RECORD", g_dir, 1); setenv("DM_PRESENT_HZ", "0", 1); setenv("DM_RECORD_MIN_FREE_GB", "0", 1);
    if (strcmp(argv[1], "toggle")) setenv("DM_RECORD_AT_START", "1", 1);   // the toggle case opens paused, as the record app does
    if (!strcmp(argv[1], "frames")) setenv("DM_RECORD_SEGMENT", "3", 1);
    if (!strcmp(argv[1], "framegen")) { setenv("DM_FRAMEGEN", "1", 1); mkdir(g_dir, 0755); }
    if (!strcmp(argv[1], "full")) setenv("DM_RECORD_MIN_FREE_GB", "1e12", 1);
    int ring = !strncmp(argv[1], "ring_", 5), burst = !strncmp(argv[1], "burst_", 6);
    if (burst) {   // a capture app: DM_BURST, not DM_RECORD
        unsetenv("DM_RECORD"); unsetenv("DM_RECORD_AT_START");
        setenv("DM_BURST", g_dir, 1); setenv("DM_BURST_MODE", "gpk", 1); setenv("DM_BURST_S", "0.1", 1);
        g_drec_clock = test_clock;
        if (!strcmp(argv[1], "burst_mem")) { char gb[64]; snprintf(gb, sizeof gb, "%.9f", (RK * rsize(0) + rsize(0) / 2) / 1e9); setenv("DM_BURST_MEM_GB", gb, 1); }
        if (!strcmp(argv[1], "burst_framegen")) setenv("DM_FRAMEGEN", "1", 1);
    }
    if (ring) {
        setenv("DM_RECORD_MODE", "ring", 1); setenv("DM_RECORD_CLIP_S", "1", 1); setenv("DM_RECORD_EVERY_MIN", "0", 1); setenv("DM_RECORD_RING_GB", "0.001", 1);
        g_drec_clock = test_clock; g_drec_netfs = test_netfs;
        size_t S = rsize(0); int same = 1; for (unsigned i = 1; i < 40; i++) same &= rsize(i) == S;
        CHECK("the ring cases' pictures all compress to the same size (gpk.h)", same);
        char gb[64]; snprintf(gb, sizeof gb, "%.9f", (RK * S + S / 2) / 1e9);   // room for RK frames and half of another
        if (!strcmp(argv[1], "ring_full") || !strcmp(argv[1], "ring_local")) setenv("DM_RECORD_RING_GB", gb, 1);
        if (!strcmp(argv[1], "ring_local")) g_drec_netfs = drec_netfs;
        if (!strcmp(argv[1], "ring_timer")) { setenv("DM_RECORD_EVERY_MIN", "0.05", 1); setenv("DM_RECORD_SEED", "3856", 1); g_pause_after = 9; g_pause_ns = 4900000000ull; }
        if (!strcmp(argv[1], "ring_framegen")) { setenv("DM_FRAMEGEN", "1", 1); mkdir(g_dir, 0755); }
    }
    mtl_init();
    pthread_mutex_lock(&g_pq_mu); g_link_owns_layer = 1; pthread_mutex_unlock(&g_pq_mu);
    if (burst && strcmp(argv[1], "burst_framegen")) CHECK("gpk bursts on, with present snapshots", mtl_snap_on() && dburst_on());
    else if (!burst && strcmp(argv[1], "framegen") && strcmp(argv[1], "ring_framegen")) CHECK("recording on, with present snapshots", mtl_snap_on() && drec_on());
    if ((ring && strcmp(argv[1], "ring_framegen")) || (burst && strcmp(argv[1], "burst_framegen"))) {   // gpk's pipelines are built off the present path; the cases' frames start once they are
        for (int i = 0; i < 2000 && atomic_load(&g_dring_gpu) == 2; i++) usleep(5000);
        CHECK("gpk's pipelines built before the first present", atomic_load(&g_dring_gpu) == 1);
    }
    if (!strcmp(argv[1], "frames")) frames_case();
    else if (!strcmp(argv[1], "crop")) crop_case();
    else if (!strcmp(argv[1], "gap")) gap_case();
    else if (!strcmp(argv[1], "framegen") || !strcmp(argv[1], "ring_framegen")) framegen_case();
    else if (!strcmp(argv[1], "full")) full_case();
    else if (!strcmp(argv[1], "toggle")) toggle_case();
    else if (!strcmp(argv[1], "ring_window")) ring_window_case();
    else if (!strcmp(argv[1], "ring_full")) ring_full_case();
    else if (!strcmp(argv[1], "ring_timer")) ring_timer_case();
    else if (!strcmp(argv[1], "ring_local")) ring_local_case();
    else if (!strcmp(argv[1], "burst_time")) burst_time_case();
    else if (!strcmp(argv[1], "burst_count")) burst_count_case();
    else if (!strcmp(argv[1], "burst_mem")) burst_mem_case();
    else if (!strcmp(argv[1], "burst_slots")) burst_slots_case();
    else if (!strcmp(argv[1], "burst_framegen")) {
        mkdir(g_dir, 0755);
        CHECK("no gpk bursts with frame generation on", !dburst_on() && dm_gfx_burst(0) == 0);
        struct stat st; char p[600]; snprintf(p, sizeof p, "%s/burst-001", g_dir); CHECK("no burst folder", stat(p, &st) != 0);
    }
    else return 2;
    if (ring || burst) longest_said();
    char cmd[600]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_dir); if (system(cmd)) {}
    printf("recording: %d checks, %d failed\n", checks, failed); return failed != 0;
} }
