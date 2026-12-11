// Recording (DM_RECORD, nvn_record.inc): real presents through present snapshots, real Metal copies, and the files read back. Expected values come from what a recording
// must hold, worked out here from the pictures presented: every presented frame's shown pixels, in order, cut into segments; the crop and nothing outside it; a gap, never
// a wait, when the writer is behind; no recording at all with frame generation on; a clean stop when the disk is "full"; and sessions the toggle starts and stops, each its
// own folder holding exactly the frames presented while it ran, numbered from 0.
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
int main(int argc, char **argv) { @autoreleasepool {
    alarm(15); setbuf(stdout, NULL);
    if (argc != 2) return 2;
    snprintf(g_dir, sizeof g_dir, "%s/t_record.%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    setenv("DM_RECORD", g_dir, 1); setenv("DM_PRESENT_HZ", "0", 1); setenv("DM_RECORD_MIN_FREE_GB", "0", 1);
    if (strcmp(argv[1], "toggle")) setenv("DM_RECORD_AT_START", "1", 1);   // the toggle case opens paused, as the record app does
    if (!strcmp(argv[1], "frames")) setenv("DM_RECORD_SEGMENT", "3", 1);
    if (!strcmp(argv[1], "framegen")) { setenv("DM_FRAMEGEN", "1", 1); mkdir(g_dir, 0755); }
    if (!strcmp(argv[1], "full")) setenv("DM_RECORD_MIN_FREE_GB", "1e12", 1);
    mtl_init();
    pthread_mutex_lock(&g_pq_mu); g_link_owns_layer = 1; pthread_mutex_unlock(&g_pq_mu);
    if (strcmp(argv[1], "framegen")) CHECK("recording on, with present snapshots", mtl_snap_on() && drec_on());
    if (!strcmp(argv[1], "frames")) frames_case();
    else if (!strcmp(argv[1], "crop")) crop_case();
    else if (!strcmp(argv[1], "gap")) gap_case();
    else if (!strcmp(argv[1], "framegen")) framegen_case();
    else if (!strcmp(argv[1], "full")) full_case();
    else if (!strcmp(argv[1], "toggle")) toggle_case();
    else return 2;
    char cmd[600]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_dir); if (system(cmd)) {}
    printf("recording: %d checks, %d failed\n", checks, failed); return failed != 0;
} }
