// ---------- Recording (DM_RECORD) ----------
// DM_RECORD=<folder>: real presented frames are written raw, in sessions the player starts and stops, for long recordings of real play (the training data of frame
// generation's learned synthesizer). The game opens paused; dm_gfx_record_toggle starts a session and stops it (the Mac's Shift+Tab and DM_RECORD_BUTTON, front_mac.m; the
// DM_CTL line "record", hle_hid.c). DM_RECORD_AT_START=1 starts the first session with the first frame instead.
// While a session runs, each present's snapshot (snap_take, which DM_RECORD turns on as frame generation does) also copies the picture the screen shows, its crop, into one
// of a ring of shared buffers, in the snapshot's own command buffer and so right after the frame's work. When the snapshot's event fires, a serial writer queue appends the
// bytes to the session's current segment and frees the buffer. The present never waits for the writer or the disk: a frame that finds no free buffer, no snapshot (the ring
// busy, or a picture from another producer) or a picture that is not 8-bit RGBA or BGRA is a gap, written to frames.tsv with its reason. A stop lets the frames already
// copied reach the disk (up to 2 s), then closes the session.
// Files, in <folder>/rec-NNN/ (the first free number, one a session):
// - seg-NNNNN.raw: frames back to back, each width x height x 4 bytes in the segment's pixel format (a .part while it is written). A new segment begins every
//   DM_RECORD_SEGMENT frames (default 3600, a minute at 60 fps) and whenever the size, format or row order changes;
// - segments.tsv: each segment's size, pixel format (rgba8 / bgra8; the snapshot's bytes, sRGB-encoded as the game drew them), row order (top_down, or bottom_up for a
//   window whose origin is lower left) and first frame;
// - frames.tsv: each frame's number in the session (gaps included), the game's frame, the host time at its present (now_ns), its segment and index there, or the gap's
//   reason. Lines are written as frames complete, so a gap's line can come before an earlier frame's: sort by frame. The last line says why the session ended;
// - session.json: the settings the session ran with.
// Recording refuses to run with frame generation on, so a generated frame is never recorded. A session stops, with the reason in the log and in frames.tsv, when the
// folder's disk has less than DM_RECORD_MIN_FREE_GB left (default 20) at a segment's start, or a write fails; the next toggle tries a new one. Encoding happens outside
// nxnative (Nakawari's record_encode.py drains closed segments into FFV1), so the host gains no library and the game no encoder on its CPU.
// DM_RECORD_MODE=ring keeps the last seconds of play in memory instead and saves them only when a trigger fires (Ring mode, below); sessions are the default.
#define DREC_RING 32   // half a second at 60 fps: room for the disk to stall (a session's first test lost 4 frames to an 8-frame ring while another process read the disk)
static _Atomic int g_drec = -1;   // -1 not read yet, 0 off (no DM_RECORD, or refused), 1 a session runs, 2 paused (no session), 3 the last session stopped on an error
static _Atomic int g_drec_want;   // what the toggles asked for last: 1 recording, 0 paused
static char g_drec_root[960], g_drec_dir[1024];
static dispatch_queue_t g_drec_q, g_drec_ctl;   // the writer (every file operation, in order); the starts and stops, in order
static MTLSharedEventListener *g_drec_ls;
static struct {
    id<MTLBuffer> buf;
    _Atomic int busy;   // set by the presenting thread when it takes the slot, cleared by the writer
    uint64_t sess, frame, game_frame, ns; NSUInteger w, h; int bgra, ll;
} g_drec_ring[DREC_RING];
static _Atomic uint64_t g_drec_frames_n, g_drec_sess;   // the running session's frames offered (gaps included); its number (0: none yet)
static long g_drec_seg_max = 3600; static double g_drec_min_free_gb = 20;
static _Atomic int g_drec_ll;   // the present being taken has a lower-left origin (present_enqueue's flags)
// The writer's state (g_drec_q only)
static int g_drec_open, g_drec_fd = -1; static long g_drec_segn = -1; static uint64_t g_drec_open_sess, g_drec_seg_frames, g_drec_written, g_drec_gaps;
static NSUInteger g_drec_sw, g_drec_sh; static int g_drec_sbgra = -1, g_drec_sll = -1;
static FILE *g_drec_ftsv, *g_drec_stsv;
static void drec_seg_close(void) {
    if (g_drec_fd < 0) return;
    close(g_drec_fd); g_drec_fd = -1;
    char a[1100], b[1100]; snprintf(a, sizeof a, "%s/seg-%05ld.part", g_drec_dir, g_drec_segn); snprintf(b, sizeof b, "%s/seg-%05ld.raw", g_drec_dir, g_drec_segn);
    if (rename(a, b)) MLOG("[RED] DM_RECORD: cannot rename %s: %s", a, strerror(errno));
    if (g_drec_ftsv) fflush(g_drec_ftsv);
    if (g_drec_stsv) fflush(g_drec_stsv);
}
static void drec_sess_close(const char *why, int error) {   // g_drec_q
    if (!g_drec_open) return;
    drec_seg_close();
    if (g_drec_ftsv) { fprintf(g_drec_ftsv, "%llu\t\t\t\t\t%s: %s\n", (unsigned long long)atomic_load(&g_drec_frames_n), error ? "stopped" : "ended", why); fclose(g_drec_ftsv); }
    if (g_drec_stsv) fclose(g_drec_stsv);
    g_drec_ftsv = g_drec_stsv = NULL; g_drec_open = 0;
    MLOG("%sDM_RECORD: session %s %s after %llu frames written and %llu gaps: %s", error ? "[RED] " : "", g_drec_dir, error ? "stopped" : "ended",
         (unsigned long long)g_drec_written, (unsigned long long)g_drec_gaps, why);
}
static void drec_fail(const char *why) {   // g_drec_q: the session cannot go on
    int one = 1; atomic_compare_exchange_strong(&g_drec, &one, 3);
    drec_sess_close(why, 1);
}
static int drec_sess_open(uint64_t sess, const char *how) {   // g_drec_q
    for (int n = 1;; n++) {
        snprintf(g_drec_dir, sizeof g_drec_dir, "%s/rec-%03d", g_drec_root, n);
        if (!mkdir(g_drec_dir, 0755)) break;
        if (errno != EEXIST || n >= 999) { MLOG("[RED] DM_RECORD: cannot make %s: %s", g_drec_dir, strerror(errno)); return 0; }
    }
    char p[1100];
    snprintf(p, sizeof p, "%s/frames.tsv", g_drec_dir); g_drec_ftsv = fopen(p, "w");
    snprintf(p, sizeof p, "%s/segments.tsv", g_drec_dir); g_drec_stsv = fopen(p, "w");
    snprintf(p, sizeof p, "%s/session.json", g_drec_dir); FILE *js = fopen(p, "w");
    if (!g_drec_ftsv || !g_drec_stsv || !js) {
        MLOG("[RED] DM_RECORD: cannot write in %s", g_drec_dir);
        if (js) fclose(js);
        if (g_drec_ftsv) fclose(g_drec_ftsv);
        if (g_drec_stsv) fclose(g_drec_stsv);
        g_drec_ftsv = g_drec_stsv = NULL; return 0;
    }
    fprintf(g_drec_ftsv, "frame\tgame_frame\tpresent_ns\tsegment\tindex\tgap\n");
    fprintf(g_drec_stsv, "segment\twidth\theight\tformat\trows\tfirst_frame\n");
    fflush(g_drec_ftsv); fflush(g_drec_stsv);
    const char *ft = getenv("DM_FPS_TARGET");
    fprintf(js, "{\"version\": 1, \"started_unix\": %ld, \"started_by\": \"%s\", \"segment_frames\": %ld, \"min_free_gb\": %g, \"fps_target\": \"%s\", "
                "\"profile_fps_target\": %d, \"profile_fps_max\": %d, \"framegen\": 0, \"present_ns_clock\": \"now_ns\"}\n",
            (long)time(NULL), how, g_drec_seg_max, g_drec_min_free_gb, ft ? ft : "", DM_GAME_FPS_TARGET, DM_GAME_FPS_MAX);
    fclose(js);
    g_drec_open = 1; g_drec_open_sess = sess; g_drec_segn = -1; g_drec_seg_frames = g_drec_written = g_drec_gaps = 0; g_drec_sw = g_drec_sh = 0; g_drec_sbgra = g_drec_sll = -1;
    MLOG("DM_RECORD: session started (%s): every presented frame to %s, segments of %ld frames", how, g_drec_dir, g_drec_seg_max);
    return 1;
}
static int drec_seg_open(NSUInteger w, NSUInteger h, int bgra, int ll, uint64_t frame) {   // g_drec_q
    drec_seg_close();
    struct statfs fs;
    if (!statfs(g_drec_dir, &fs) && (double)fs.f_bavail * fs.f_bsize < g_drec_min_free_gb * 1e9) {
        char why[160]; snprintf(why, sizeof why, "less than %.0f GB is free on the folder's disk (DM_RECORD_MIN_FREE_GB)", g_drec_min_free_gb);
        drec_fail(why); return 0;
    }
    char p[1100]; snprintf(p, sizeof p, "%s/seg-%05ld.part", g_drec_dir, ++g_drec_segn);
    g_drec_fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (g_drec_fd < 0) { char why[1200]; snprintf(why, sizeof why, "cannot create %s: %s", p, strerror(errno)); drec_fail(why); return 0; }
    g_drec_sw = w; g_drec_sh = h; g_drec_sbgra = bgra; g_drec_sll = ll; g_drec_seg_frames = 0;
    fprintf(g_drec_stsv, "%ld\t%lu\t%lu\t%s\t%s\t%llu\n", g_drec_segn, (unsigned long)w, (unsigned long)h, bgra ? "bgra8" : "rgba8", ll ? "bottom_up" : "top_down",
            (unsigned long long)frame);
    fflush(g_drec_stsv);
    return 1;
}
static void drec_write(int k) {   // g_drec_q, once the snapshot's copy into slot k has run on the GPU
    __typeof__(&g_drec_ring[0]) s = &g_drec_ring[k];
    if (g_drec_open && s->sess == g_drec_open_sess) {
        int ok = g_drec_fd >= 0 && s->w == g_drec_sw && s->h == g_drec_sh && s->bgra == g_drec_sbgra && s->ll == g_drec_sll && g_drec_seg_frames < (uint64_t)g_drec_seg_max;
        if (!ok) ok = drec_seg_open(s->w, s->h, s->bgra, s->ll, s->frame);
        if (ok) {
            const uint8_t *p = s->buf.contents; size_t left = s->w * s->h * 4;
            while (left) { ssize_t n = write(g_drec_fd, p, left); if (n <= 0) { if (n < 0 && errno == EINTR) continue; break; } p += n; left -= (size_t)n; }
            if (left) { char why[200]; snprintf(why, sizeof why, "a write to segment %ld failed: %s", g_drec_segn, strerror(errno)); drec_fail(why); }
            else {
                fprintf(g_drec_ftsv, "%llu\t%llu\t%llu\t%ld\t%llu\t\n", (unsigned long long)s->frame, (unsigned long long)s->game_frame, (unsigned long long)s->ns,
                        g_drec_segn, (unsigned long long)g_drec_seg_frames);
                g_drec_seg_frames++; g_drec_written++;
            }
        }
    }
    atomic_store_explicit(&s->busy, 0, memory_order_release);
}
// ---------- Ring mode (DM_RECORD_MODE=ring) ----------
// The last DM_RECORD_CLIP_S seconds of play (default 15) stay in memory, compressed, and reach a disk only when a trigger saves them as a clip: a hidden random timer
// (DM_RECORD_EVERY_MIN, a mean of 5 minutes; 0 turns it off), which samples ordinary play without anyone choosing it, or the player's button (dm_gfx_record_toggle:
// Shift+Tab, DM_RECORD_BUTTON, the DM_CTL line "record"), which keeps something worth having. The rules are those of Nakawari's burst layer in record mode
// (tools/burstlayer/burstlayer.c), the same recorder on the PC, so that a clip means the same thing from either machine:
// - Each present's snapshot is compressed on the GPU by gpk (gpk.metal: lossless; its format and CPU decoder are dm/gfx/tests/gpk.h), in snap_take's command buffer,
//   into one of DRING_ENC encoder slots of shared memory. When the snapshot's event fires, the ring's queue copies the frame's bits into the ring, DM_RECORD_RING_GB
//   of memory (default 16, taken at the first frame) holding frames of any size, which drops its oldest frames to make room.
// - A trigger at host time T saves the frames presented in [T - N, T]. They are frozen; a writer thread writes them, oldest first, as a clip in the session layout
//   (rec-NNN/: seg-NNNNN.gpk, frames.tsv, segments.tsv, session.json) with clip.json, and DONE last, freeing each frame once written. A trigger whose window reaches
//   a clip still being written joins it (both triggers are in its clip.json); any other starts after the last clip's window, so no frame is ever in two clips.
//   A trigger waits, on the ring's queue, for the frames presented before it that are still being compressed, so a clip ends with the last present before it.
// - Nothing in the present path waits. A frame that finds every encoder slot busy, or that could only be stored by dropping a frame still being saved, is a gap,
//   remembered with its reason and listed in any clip whose window covers it. A slow or hung NAS stalls the writer alone.
// - The timer counts host time from present to present (at most 1 s a step, so a pause in presenting does not count), never looks at the picture, the game or the
//   player, and fires after gaps drawn from an exponential distribution by splitmix64 from DM_RECORD_SEED, bit for bit as the PC's, so the sample can be audited and
//   repeated (the seed is in every clip.json). It is hidden: a log line, no light, no sound. A clip the button asked for lights the controller while it is written.
// - Clips go straight to DM_RECORD, which must be on a network disk (smbfs, nfs, afpfs or webdav): the Mac's own disk takes none of their writes. The writer checks
//   at every clip; a clip it cannot write there is dropped, with the reason in the log, and its frames are freed.
// A segment is frames back to back, each a 16-byte header of little-endian 32-bit words ("GPK1", width, height, the frame's bits) and then its bits in 32-bit words.
#define DRING_ENC 4   // frames being compressed at once
#define DRING_NENT 131072   // the most frames the ring holds whatever their size: 36 minutes at 60 fps
#define DRING_NGAPS 4096   // the most recent gaps, so a clip's window can list them
#define DRING_NPEND 16   // triggers waiting for their last frames to reach the ring
#define DRING_MAXTRIG 64   // triggers recorded in one clip.json
#define DRING_GPK_MAGIC 0x314B5047u   // "GPK1"
#define DRING_GPK_BAD 0xFFFFFFFFu   // the frame's bits as gpk_c writes them when it could not encode the frame
static int g_dring;   // ring mode: DM_RECORD_MODE=ring, read once by drec_on
static double g_dring_gb = 16, g_dring_clip_s = 15, g_dring_every_min = 5; static uint64_t g_dring_seed;
static uint64_t (*g_drec_clock)(void) = now_ns;   // the host time of presents and triggers (a test sets its own)
static int drec_netfs(const char *path, char *fs, size_t n);
static int (*g_drec_netfs)(const char *path, char *fs, size_t n) = drec_netfs;   // 1 on a network disk, 0 not, -1 unreadable (errno); a test can call its own folder one
static pthread_mutex_t g_dring_mu = PTHREAD_MUTEX_INITIALIZER;   // everything below that more than one thread touches; held briefly, never across a copy or a file operation
static dispatch_queue_t g_dring_q, g_dring_wq;   // the ring's queue (compressed frames into the ring, then the triggers they complete); the writer (every file operation)
static MTLSharedEventListener *g_dring_ls;
static id<MTLComputePipelineState> g_dring_ps[5]; static id<MTL4ArgumentTable> g_dring_args;
static _Atomic int g_dring_gpu = -1;   // gpk's pipelines: -1 not asked for, 2 being built (on the ring's queue), 1 ready, 0 failed
struct gpk_slot {   // a frame being compressed by gpk (the ring's, and DM_BURST_MODE=gpk's)
    id<MTLBuffer> buf;   // the parameters, then rowoff, gbuf and the words (gpk.metal's buffers 0, 2, 1 and 3) at o_row, o_g and o_words
    NSUInteger w, h; size_t o_row, o_g, o_words, bound;
    _Atomic int busy;   // set by the presenting thread when it takes the slot, cleared by the ring's queue once the frame is stored or a gap
    uint64_t frame, game_frame, ns; int ll; struct dburst *burst;
};
static struct gpk_slot g_dring_enc[DRING_ENC];
enum { DE_FILLED = 1, DE_FROZEN };
struct dring_clip {
    char name[32], dir[1100], follows[32], failed[1200];   // failed: why the clip could not be written whole ("" when it could)
    uint64_t start_ns, end_ns, first_ns, last_ns, first_frame, last_frame, ring_frames, ring_bytes, entries;
    struct { const char *kind; uint64_t ns; long long unix_s; } trig[DRING_MAXTRIG]; int ntrig, button;
    int pending, closing, opened, frames, gaps, ring_short, after_prev; const char *cut;
    int fd, sll; uint32_t w, h, sw, sh; long seg; uint64_t seg_frames; FILE *ftsv, *stsv;
};
static struct { uint64_t frame, game_frame, ns, off, len; uint32_t w, h; int ll, state; } *g_dring_ent;   // entry i at i % DRING_NENT
static uint64_t g_dring_first, g_dring_last, g_dring_head, g_dring_evicted;   // the ring's frames are entries [first, last); head: where the newest one's bytes end
static uint8_t *g_dring_mem; static uint64_t g_dring_cap; static int g_dring_nomem;
static struct { uint64_t frame, game_frame, ns; const char *why; } g_dring_gaps[DRING_NGAPS]; static uint64_t g_dring_ngaps;
static uint64_t g_dring_next;   // the number the next present gets (frames and gaps alike, from the first present on)
static struct { uint64_t rng, acc, next, last; } g_dring_tm;   // the timer: its generator, the presenting time counted, the next fire
static struct { const char *kind; uint64_t T, F; long long unix_s; } g_dring_pend[DRING_NPEND]; static int g_dring_npend;   // F: the first present after the trigger
static struct dring_clip *g_dring_clip;   // the clip still being written, into which an overlapping trigger merges
static uint64_t g_dring_last_end;   // where the last clip's window ended
static char g_dring_last_name[32]; static int g_dring_seq;   // the folder the writer opened last; the highest rec-NNN it has made
static _Atomic int g_dring_btn;   // clips the button asked for that are still being written (the light shows them)
#define DRING_ENT(i) (&g_dring_ent[(i) % DRING_NENT])
// Decimals read digit by digit, as Nakawari's burst layer reads its own, so the timer is the same function of the seed on both machines
static double drec_num(const char *e, double def, double lo, double hi) {
    if (!e || !*e) return def;
    double v = 0, scale = 1; int digits = 0, dot = 0;
    for (const char *p = e; *p; p++) {
        if (*p == '.' && !dot) { dot = 1; continue; }
        if (*p < '0' || *p > '9') return def;
        digits++;
        if (dot) { scale /= 10; v += (*p - '0') * scale; } else v = v * 10 + (*p - '0');
    }
    if (!digits) return def;
    return v < lo ? lo : v > hi ? hi : v;
}
static int drec_netfs(const char *path, char *fs, size_t n) {
    struct statfs st; if (statfs(path, &st)) return -1;
    snprintf(fs, n, "%s", st.f_fstypename);
    return !strcmp(st.f_fstypename, "smbfs") || !strcmp(st.f_fstypename, "nfs") || !strcmp(st.f_fstypename, "afpfs") || !strcmp(st.f_fstypename, "webdav");
}
static size_t dring_bound_words(NSUInteger w, NSUInteger h) { return (size_t)w * h * 3 + (size_t)h * 3 * (w / 2 + 1) / 32 + 16; }   // gpk.h gpk_bound_words
// A present not in the ring, remembered so that a clip whose window covers it lists it with its reason (g_dring_mu held)
static void dring_gap_note(uint64_t frame, uint64_t game_frame, uint64_t ns, const char *why) {
    __typeof__(&g_dring_gaps[0]) g = &g_dring_gaps[g_dring_ngaps++ % DRING_NGAPS];
    g->frame = frame; g->game_frame = game_frame; g->ns = ns; g->why = why;
    if (g_dring_ngaps % 600 == 1) MLOG("DM_RECORD: frame %llu not in the ring: %s (%llu such presents so far)", (unsigned long long)frame, why, (unsigned long long)g_dring_ngaps);
}
static void dring_pending(void);
// A trigger at host time T (g_dring_mu held): the ring's queue saves it once every present before it is in the ring or a gap
static void dring_trigger(const char *kind, uint64_t T) {
    if (g_dring_npend == DRING_NPEND) { MLOG("DM_RECORD: %s save ignored: %d saves are still waiting for their last frames", kind, DRING_NPEND); return; }
    g_dring_pend[g_dring_npend++] = (__typeof__(g_dring_pend[0])){kind, T, g_dring_next, (long long)time(NULL)};
    dispatch_async(g_dring_q, ^{ dring_pending(); });
}
// The timer (g_dring_mu held, at every present): splitmix64 from the seed; u in [0, 1) from its top 53 bits; a gap of -ln(1 - u) * the mean, in ns (at least 1)
static uint64_t dring_rng(void) {
    uint64_t z = (g_dring_tm.rng += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
static uint64_t dring_draw(void) {
    double u = (double)(dring_rng() >> 11) * (1.0 / 9007199254740992.0);
    return (uint64_t)(-log1p(-u) * g_dring_every_min * 60e9) + 1;
}
static void dring_tick(uint64_t now) {
    if (g_dring_every_min <= 0) return;
    if (!g_dring_tm.next) { g_dring_tm.rng = g_dring_seed; g_dring_tm.next = dring_draw(); }
    if (g_dring_tm.last) { uint64_t dt = now > g_dring_tm.last ? now - g_dring_tm.last : 0; g_dring_tm.acc += dt < 1000000000ull ? dt : 1000000000ull; }
    g_dring_tm.last = now;
    if (g_dring_tm.acc < g_dring_tm.next) return;
    g_dring_tm.acc = 0; g_dring_tm.next = dring_draw();
    dring_trigger("timer", now);
}
// A present that is not compressed into the ring (the presenting thread)
static void dring_gap(const char *why) {
    pthread_mutex_lock(&g_dring_mu);
    uint64_t ns = g_drec_clock();
    dring_gap_note(g_dring_next++, atomic_load(&g_cur_frame), ns, why);
    dring_tick(ns);
    pthread_mutex_unlock(&g_dring_mu);
}
static id<MTL4ArgumentTable> g_dburst_args;   // DM_BURST_MODE=gpk's own table: a snapshot can be compressed for the ring and for a burst in one encoder
static int dring_gpu_init(void) {
    NSError *err = nil; id<MTLLibrary> lib = host_lib("gpk", &err);
    static const char *const fn[5] = {"gpk_a", "gpk_r", "gpk_b", "gpk_z", "gpk_c"};
    for (int i = 0; i < 5; i++) {
        id<MTLFunction> f = lib ? [lib newFunctionWithName:@(fn[i])] : nil;
        g_dring_ps[i] = f ? [g_dev newComputePipelineStateWithFunction:f error:&err] : nil;
        if (!g_dring_ps[i] || g_dring_ps[i].maxTotalThreadsPerThreadgroup < 256) {   // every gpk kernel runs threadgroups of 256
            MLOG("[RED] gpk: no %s pipeline of 256 threads (%s): every frame to compress is a gap", fn[i], err ? err.description.UTF8String : "too few threads");
            return 0;
        }
    }
    MTL4ArgumentTableDescriptor *ad = [MTL4ArgumentTableDescriptor new]; ad.maxTextureBindCount = 1; ad.maxBufferBindCount = 4;
    g_dring_args = [g_dev newArgumentTableWithDescriptor:ad error:&err];
    if (g_dring_args) g_dburst_args = [g_dev newArgumentTableWithDescriptor:ad error:&err];
    if (!g_dring_args || !g_dburst_args) { MLOG("[RED] gpk: no argument table (%s): every frame to compress is a gap", err.description.UTF8String); return 0; }
    return 1;
}
// The ring's queue and the listener on it, which DM_BURST_MODE=gpk shares: the pipelines are built there, and compressed frames are stored from there
static void gpk_queues(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{ g_dring_q = dispatch_queue_create("dm.record.ring", DISPATCH_QUEUE_SERIAL); g_dring_ls = [[MTLSharedEventListener alloc] initWithDispatchQueue:g_dring_q]; });
}
// The pipelines are built on the ring's queue, never in a present: built cold, the five took a present past 50 ms (t_record ring_window, the first run on a machine).
// Presents before they are ready are gaps.
static void dring_gpu_start(void) {
    int was = -1;
    gpk_queues();
    if (atomic_compare_exchange_strong(&g_dring_gpu, &was, 2)) dispatch_async(g_dring_q, ^{ atomic_store(&g_dring_gpu, dring_gpu_init()); });
}
// A free slot sized for a W x H crop (its buffer is no longer read by the GPU or a queue); 0 with the reason in *why
static int gpk_slot_fit(struct gpk_slot *s, NSUInteger W, NSUInteger H, const char **why) {
    if (s->w == W && s->h == H) return 1;
    NSUInteger ng = H * 3 * ((W + 31) / 32);
    size_t o_row = 256, o_g = o_row + ((H + 1) * 4 + 255) / 256 * 256, o_words = o_g + (3 * ng * 4 + 255) / 256 * 256, bound = dring_bound_words(W, H);
    size_t need = o_words + bound * 4;
    if (!s->buf || s->buf.length < need) {
        id<MTLBuffer> nb = [g_dev newBufferWithLength:need options:MTLResourceStorageModeShared];
        if (!nb) { *why = "no memory for an encoder slot"; return 0; }
        if (s->buf) {
            pthread_mutex_lock(&g_res_commit_mu);
            atomic_fetch_sub_explicit(&g_snap_bytes, s->buf.allocatedSize, memory_order_relaxed); [g_snap_res removeAllocation:s->buf]; [g_snap_res commit];
            pthread_mutex_unlock(&g_res_commit_mu);
        }
        snap_res_add(nb); atomic_fetch_add_explicit(&g_snap_bytes, nb.allocatedSize, memory_order_relaxed);
        s->buf = nb;
    }
    s->w = W; s->h = H; s->o_row = o_row; s->o_g = o_g; s->o_words = o_words; s->bound = bound;
    return 1;
}
// gpk's five kernels, in snap_take's command buffer after the snapshot's copy into pic: the crop r of pic compressed into slot s
static void gpk_encode_slot(id<MTL4ComputeCommandEncoder> ce, id<MTL4ArgumentTable> args, id<MTLTexture> pic, const NSUInteger r[4], struct gpk_slot *s) {
    uint32_t *pc = s->buf.contents; pc[0] = (uint32_t)r[2]; pc[1] = (uint32_t)r[3]; pc[2] = (uint32_t)r[0]; pc[3] = (uint32_t)r[1];
    uint64_t a = s->buf.gpuAddress;
    [args setTexture:pic.gpuResourceID atIndex:0];
    [args setAddress:a atIndex:0]; [args setAddress:a + s->o_g atIndex:1]; [args setAddress:a + s->o_row atIndex:2]; [args setAddress:a + s->o_words atIndex:3];
    NSUInteger tx = (s->w + 255) / 256;   // gpk.metal: A and C a threadgroup per 256 pixels of a row, R and Z one per row, B one
    MTLSize grid[5] = {MTLSizeMake(tx, s->h, 1), MTLSizeMake(s->h, 1, 1), MTLSizeMake(1, 1, 1), MTLSizeMake(s->h, 1, 1), MTLSizeMake(tx, s->h, 1)};
    [ce barrierAfterEncoderStages:MTLStageBlit beforeEncoderStages:MTLStageDispatch visibilityOptions:MTL4VisibilityOptionDevice];   // after the snapshot's copy
    for (int i = 0; i < 5; i++) {
        [ce setComputePipelineState:g_dring_ps[i]]; [ce setArgumentTable:args];
        [ce dispatchThreadgroups:grid[i] threadsPerThreadgroup:MTLSizeMake(256, 1, 1)];
        if (i < 4) [ce barrierAfterEncoderStages:MTLStageDispatch beforeEncoderStages:MTLStageDispatch visibilityOptions:MTL4VisibilityOptionDevice];   // each kernel reads the last one's writes
    }
}
// A picture gpk can take: 8-bit RGBA or BGRA, and the snapshot the whole of it; NULL, or the reason it is a gap
static const char *gpk_unfit(id<MTLTexture> raw, id<MTLTexture> pic) {
    if (raw.pixelFormat != MTLPixelFormatBGRA8Unorm && raw.pixelFormat != MTLPixelFormatRGBA8Unorm) return "not an 8-bit RGBA or BGRA picture";
    if (!pic || pic.width != raw.width || pic.height != raw.height || pic.pixelFormat != raw.pixelFormat) return "the snapshot is not the whole picture";
    int gpu = atomic_load(&g_dring_gpu);
    if (gpu != 1) { if (gpu < 0) dring_gpu_start(); return gpu ? "the GPU encoder is still being built" : "no gpk pipelines"; }
    return NULL;
}
// In snap_take's command buffer, after the snapshot's copy into pic (the whole of raw, in its non-sRGB format): gpk's five kernels compress the shown crop into a free
// encoder slot. Returns the slot, or -1 with the present written as a gap; drec_commit(slot, v) hands the slot to the ring's queue once the snapshot's event reaches v.
static int dring_frame(id<MTL4ComputeCommandEncoder> ce, id<MTLTexture> raw, id<MTLTexture> pic, const int crop[4]) {
    const char *why = gpk_unfit(raw, pic);
    if (why) { dring_gap(why); return -1; }
    NSUInteger r[4]; present_crop_rect(raw, crop, r);
    int k = -1;
    for (int i = 0; i < DRING_ENC && k < 0; i++) if (!atomic_load_explicit(&g_dring_enc[i].busy, memory_order_acquire)) k = i;
    if (k < 0) { dring_gap("the encoder is still busy with an earlier frame"); return -1; }
    struct gpk_slot *s = &g_dring_enc[k];
    if (!gpk_slot_fit(s, r[2], r[3], &why)) { dring_gap(why); return -1; }
    pthread_mutex_lock(&g_dring_mu);   // numbered, timed and marked busy together, so a trigger that follows waits for this frame
    s->frame = g_dring_next++; s->game_frame = atomic_load(&g_cur_frame); s->ns = g_drec_clock(); s->ll = atomic_load(&g_drec_ll);
    atomic_store_explicit(&s->busy, 1, memory_order_release);
    dring_tick(s->ns);   // after the frame is numbered: a timer clip ends with this present
    pthread_mutex_unlock(&g_dring_mu);
    gpk_encode_slot(ce, g_dring_args, pic, r, s);
    return k;
}
// Room for len bytes (g_dring_mu held): the oldest frames dropped until it fits, never one still being saved. Returns the offset, or -1 with the reason in *gap.
static int64_t dring_reserve(uint64_t len, const char **gap) {
    if (len > g_dring_cap) { *gap = "the frame is larger than the whole ring (DM_RECORD_RING_GB)"; return -1; }
    for (;;) {
        uint64_t n = g_dring_last - g_dring_first;
        if (!n) { g_dring_head = len; return 0; }
        if (n < DRING_NENT) {
            uint64_t tail = DRING_ENT(g_dring_first)->off, off = g_dring_head;
            if (g_dring_head > tail) {   // free: from head to the end, and from 0 to tail
                if (g_dring_cap - g_dring_head >= len) { g_dring_head += len; return (int64_t)off; }
                if (tail >= len) { g_dring_head = len; return 0; }
            } else if (tail - g_dring_head >= len) { g_dring_head += len; return (int64_t)off; }   // free: from head to tail
        }
        if (DRING_ENT(g_dring_first)->state == DE_FROZEN) { *gap = "the ring is full of frames still being saved"; return -1; }
        g_dring_first++; g_dring_evicted++;
    }
}
// The ring's queue, once slot k's kernels have run: the frame's header and bits into the ring, or a gap; then the triggers waiting for it
static void dring_land(int k) {
    struct gpk_slot *s = &g_dring_enc[k];
    const uint8_t *base = s->buf.contents; uint32_t bits = ((const uint32_t *)(base + s->o_row))[s->h];
    const char *gap = NULL; uint64_t len = 0; int64_t off = -1;
    if (bits == DRING_GPK_BAD) gap = "the GPU could not compress it (gpk_c marked it bad)";
    else len = 16 + 4 * (((uint64_t)bits + 31) / 32);
    if (!gap && !g_dring_mem && !g_dring_nomem) {   // the ring, at the first frame: only now is a frame's compressed size known
        g_dring_cap = (uint64_t)(g_dring_gb * 1e9);
        void *m = mmap(NULL, g_dring_cap, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        g_dring_ent = m != MAP_FAILED ? calloc(DRING_NENT, sizeof *g_dring_ent) : NULL;
        if (!g_dring_ent) {
            if (m != MAP_FAILED) munmap(m, g_dring_cap);
            g_dring_nomem = 1; MLOG("[RED] DM_RECORD: no memory for a ring of %g GB (DM_RECORD_RING_GB): every frame is a gap", g_dring_gb);
        } else {
            uint64_t n = g_dring_cap / len < DRING_NENT ? g_dring_cap / len : DRING_NENT;
            g_dring_mem = m;
            MLOG("DM_RECORD: the ring is %g GB; at the first frame's size (%lux%lu, %llu bytes compressed) it holds %llu frames, %.1f s at 60 fps and %.1f s at 120 (clips are %g s)",
                 g_dring_gb, (unsigned long)s->w, (unsigned long)s->h, (unsigned long long)len, (unsigned long long)n, n / 60.0, n / 120.0, g_dring_clip_s);
        }
    }
    if (!gap && !g_dring_mem) gap = "no memory for the ring";
    pthread_mutex_lock(&g_dring_mu);
    if (!gap) off = dring_reserve(len, &gap);
    if (gap) dring_gap_note(s->frame, s->game_frame, s->ns, gap);
    pthread_mutex_unlock(&g_dring_mu);
    if (!gap) {   // the room is the ring queue's alone until the entry is added: nothing else adds, drops or saves frames
        uint32_t hdr[4] = {DRING_GPK_MAGIC, (uint32_t)s->w, (uint32_t)s->h, bits};
        memcpy(g_dring_mem + off, hdr, 16); memcpy(g_dring_mem + off + 16, base + s->o_words, len - 16);
        pthread_mutex_lock(&g_dring_mu);
        __typeof__(g_dring_ent) e = DRING_ENT(g_dring_last);
        e->frame = s->frame; e->game_frame = s->game_frame; e->ns = s->ns; e->off = (uint64_t)off; e->len = len; e->w = (uint32_t)s->w; e->h = (uint32_t)s->h; e->ll = s->ll;
        e->state = DE_FILLED; g_dring_last++;
        pthread_mutex_unlock(&g_dring_mu);
    }
    atomic_store_explicit(&s->busy, 0, memory_order_release);
    dring_pending();
}
// ----- Writing a clip (the writer, g_dring_wq) -----
static int dring_scan_max(const char *dir) {   // the highest rec-NNN in dir
    int max = 0; DIR *d = opendir(dir); struct dirent *e;
    if (!d) return 0;
    while ((e = readdir(d))) {
        char *end; long n;
        if (strncmp(e->d_name, "rec-", 4)) continue;
        n = strtol(e->d_name + 4, &end, 10);
        if (!*end && n > max && n < INT_MAX) max = (int)n;
    }
    closedir(d); return max;
}
// The clip's folder and files, made at its first frame or gap, only on a network disk; c->dir stays empty when they cannot be made, with the reason in c->failed
static void dring_clip_open(struct dring_clip *c) {
    c->opened = 1;
    char fs[MFSTYPENAMELEN] = "", parent[960];
    int net = g_drec_netfs(g_drec_root, fs, sizeof fs);
    if (net < 0 && errno == ENOENT) {   // the folder itself is made only inside a network disk, so a NAS that is not mounted never gets a local stand-in
        snprintf(parent, sizeof parent, "%s", g_drec_root);
        char *sl = strrchr(parent, '/'); if (sl && sl != parent) *sl = 0; else snprintf(parent, sizeof parent, "%s", sl ? "/" : ".");
        net = g_drec_netfs(parent, fs, sizeof fs);
        if (net < 0) { snprintf(c->failed, sizeof c->failed, "%s is not there (is the NAS mounted?)", parent); return; }
        if (net > 0 && mkdir(g_drec_root, 0755) && errno != EEXIST) { snprintf(c->failed, sizeof c->failed, "cannot make %s: %s", g_drec_root, strerror(errno)); return; }
    }
    if (net < 0) { snprintf(c->failed, sizeof c->failed, "cannot read the disk of %s: %s", g_drec_root, strerror(errno)); return; }
    if (!net) { snprintf(c->failed, sizeof c->failed, "%s is on %s, not a network disk (smbfs, nfs, afpfs or webdav)", g_drec_root, fs); return; }
    struct statfs st;
    if (!statfs(g_drec_root, &st) && (double)st.f_bavail * st.f_bsize < g_drec_min_free_gb * 1e9) {
        snprintf(c->failed, sizeof c->failed, "less than %.0f GB is free on the folder's disk (DM_RECORD_MIN_FREE_GB)", g_drec_min_free_gb); return;
    }
    int n = dring_scan_max(g_drec_root); if (n < g_dring_seq) n = g_dring_seq;
    for (;;) {   // the first number above every folder there, so no clip is ever written into another's
        n++;
        snprintf(c->name, sizeof c->name, "rec-%03d", n); snprintf(c->dir, sizeof c->dir, "%s/%s", g_drec_root, c->name);
        if (!mkdir(c->dir, 0755)) break;
        if (errno != EEXIST || n >= 99999) { snprintf(c->failed, sizeof c->failed, "cannot make %s: %s", c->dir, strerror(errno)); c->dir[0] = 0; return; }
    }
    g_dring_seq = n;
    pthread_mutex_lock(&g_dring_mu);
    if (c->after_prev) snprintf(c->follows, sizeof c->follows, "%s", g_dring_last_name);
    snprintf(g_dring_last_name, sizeof g_dring_last_name, "%s", c->name);
    pthread_mutex_unlock(&g_dring_mu);
    char p[1200];
    snprintf(p, sizeof p, "%s/frames.tsv", c->dir); c->ftsv = fopen(p, "w");
    snprintf(p, sizeof p, "%s/segments.tsv", c->dir); c->stsv = fopen(p, "w");
    snprintf(p, sizeof p, "%s/session.json", c->dir); FILE *js = fopen(p, "w");
    if (!c->ftsv || !c->stsv || !js) { if (js) fclose(js); snprintf(c->failed, sizeof c->failed, "its files could not be made in %s", c->dir); return; }
    fputs("frame\tgame_frame\tpresent_ns\tsegment\tindex\tgap\n", c->ftsv);
    fputs("segment\twidth\theight\tformat\trows\tfirst_frame\n", c->stsv);
    const char *ft = getenv("DM_FPS_TARGET");
    fprintf(js, "{\"version\": 1, \"mode\": \"ring\", \"started_unix\": %lld, \"started_by\": \"%s\", \"segment_frames\": %ld, \"segment_format\": \"gpk\", \"min_free_gb\": %g, "
                "\"fps_target\": \"%s\", \"profile_fps_target\": %d, \"profile_fps_max\": %d, \"framegen\": 0, \"present_ns_clock\": \"now_ns\"}\n",
            c->ntrig ? c->trig[0].unix_s : (long long)time(NULL), c->ntrig ? c->trig[0].kind : "", g_drec_seg_max, g_drec_min_free_gb, ft ? ft : "",
            DM_GAME_FPS_TARGET, DM_GAME_FPS_MAX);
    if (fclose(js)) snprintf(c->failed, sizeof c->failed, "session.json could not be written");
}
static void dring_seg_close(struct dring_clip *c) {
    if (c->fd < 0) return;
    if (close(c->fd) && !c->failed[0]) snprintf(c->failed, sizeof c->failed, "segment %ld could not be closed: %s", c->seg, strerror(errno));
    c->fd = -1;
    char a[1200], b[1200]; snprintf(a, sizeof a, "%s/seg-%05ld.part", c->dir, c->seg); snprintf(b, sizeof b, "%s/seg-%05ld.gpk", c->dir, c->seg);
    if (rename(a, b) && !c->failed[0]) snprintf(c->failed, sizeof c->failed, "segment %ld could not be renamed from .part: %s", c->seg, strerror(errno));
}
static void dring_kinds(const struct dring_clip *c, char *kinds, size_t n) {   // "timer", "button" or "timer+button"
    kinds[0] = 0;
    for (int i = 0; i < c->ntrig; i++)
        if (!strstr(kinds, c->trig[i].kind)) snprintf(kinds + strlen(kinds), n - strlen(kinds), "%s%s", kinds[0] ? "+" : "", c->trig[i].kind);
}
// Once the clip's last frame is written: the segment closed, then clip.json, and DONE last, which whatever takes the clip waits for
static void dring_clip_finish(struct dring_clip *c) {
    char kinds[64]; dring_kinds(c, kinds, sizeof kinds);
    if (c->button) atomic_fetch_sub(&g_dring_btn, 1);
    if (!c->dir[0]) { MLOG("[RED] DM_RECORD: %s save not written: %s", kinds, c->failed[0] ? c->failed : "no frames"); free(c); return; }
    dring_seg_close(c);
    if (c->ftsv) {
        fprintf(c->ftsv, "%llu\t\t\t\t\t%s: %s\n", (unsigned long long)c->entries, c->failed[0] ? "stopped" : "ended", c->failed[0] ? c->failed : "the clip is complete");
        if (fclose(c->ftsv) && !c->failed[0]) snprintf(c->failed, sizeof c->failed, "frames.tsv could not be written whole");
    }
    if (c->stsv && fclose(c->stsv) && !c->failed[0]) snprintf(c->failed, sizeof c->failed, "segments.tsv could not be written whole");
    char p[1200], q[1200];
    snprintf(p, sizeof p, "%s/clip.json", c->dir);
    FILE *js = fopen(p, "w");
    if (js) {
        fprintf(js, "{\"version\": 1, \"clip\": \"%s\", \"game\": \"%s\", \"triggers\": [", c->name, DM_GAME_ID);
        for (int i = 0; i < c->ntrig; i++)
            fprintf(js, "%s{\"kind\": \"%s\", \"host_ns\": %llu, \"unix\": %lld}", i ? ", " : "", c->trig[i].kind, (unsigned long long)c->trig[i].ns, c->trig[i].unix_s);
        fprintf(js, "], \"selected\": %s, \"timer\": {\"on\": %s, \"mean_min\": %g, \"seed\": %llu}, \"clip_s\": %g, "
                    "\"window_start_ns\": %llu, \"window_end_ns\": %llu, \"first_ns\": %llu, \"last_ns\": %llu, \"first_frame\": %llu, \"last_frame\": %llu, "
                    "\"frames\": %d, \"gaps\": %d, \"width\": %u, \"height\": %u, \"format\": \"gpk\", \"ring_frames\": %llu, \"ring_bytes\": %llu, \"ring_short\": %s, \"window_cut\": ",
                c->button ? "true" : "false", g_dring_every_min > 0 ? "true" : "false", g_dring_every_min, (unsigned long long)g_dring_seed, g_dring_clip_s,
                (unsigned long long)c->start_ns, (unsigned long long)c->end_ns, (unsigned long long)c->first_ns, (unsigned long long)c->last_ns,
                (unsigned long long)c->first_frame, (unsigned long long)c->last_frame, c->frames, c->gaps, c->w, c->h,
                (unsigned long long)c->ring_frames, (unsigned long long)c->ring_bytes, c->ring_short ? "true" : "false");
        if (c->cut) fprintf(js, "\"%s\"", c->cut); else fputs("null", js);
        fputs(", \"follows\": ", js);
        if (c->follows[0]) fprintf(js, "\"%s\"", c->follows); else fputs("null", js);
        fputs(", \"framegen\": 0, \"error\": ", js);
        if (c->failed[0]) fprintf(js, "\"%s\"", c->failed); else fputs("null", js);
        fputs("}\n", js);
        if (fclose(js) && !c->failed[0]) snprintf(c->failed, sizeof c->failed, "clip.json could not be written");
    } else if (!c->failed[0]) snprintf(c->failed, sizeof c->failed, "clip.json could not be made");
    snprintf(p, sizeof p, "%s/DONE.tmp", c->dir); snprintf(q, sizeof q, "%s/DONE", c->dir);
    FILE *d = fopen(p, "w"); int ok = d != NULL;
    if (d) {
        fprintf(d, "frames\t%d\ngaps\t%d\nfirst\t%llu\nlast\t%llu\nwidth\t%u\nheight\t%u\nformat\tgpk\nend\t%s\n", c->frames, c->gaps,
                (unsigned long long)c->first_frame, (unsigned long long)c->last_frame, c->w, c->h, c->failed[0] ? c->failed : "complete");
        ok = !fclose(d);
    }
    if (!ok || rename(p, q)) MLOG("[RED] DM_RECORD: %s: cannot write DONE (%s)", c->dir, strerror(errno));
    MLOG("%sDM_RECORD: %s saved (%s): %d frames and %d gaps over %.2f s%s%s", c->failed[0] ? "[RED] " : "", c->dir, kinds, c->frames, c->gaps,
         (double)(c->last_ns - c->first_ns) / 1e9, c->failed[0] ? "; " : "", c->failed);
    free(c);
}
// The end of every job of a clip: its frame back to the ring, and the clip finished once nothing of it is left to write
static void dring_job_done(struct dring_clip *c, uint64_t idx, int frame) {
    pthread_mutex_lock(&g_dring_mu);
    if (frame) DRING_ENT(idx)->state = DE_FILLED;
    int fin = --c->pending == 0;
    if (fin) { c->closing = 1; if (g_dring_clip == c) g_dring_clip = NULL; }
    pthread_mutex_unlock(&g_dring_mu);
    if (fin) dring_clip_finish(c);
}
static void dring_entry(struct dring_clip *c, uint64_t frame, uint64_t ns) {
    if (!c->entries++) { c->first_frame = frame; c->first_ns = ns; }
    c->last_frame = frame; c->last_ns = ns;
}
static void dring_write_frame(struct dring_clip *c, uint64_t idx) {
    if (!c->opened) dring_clip_open(c);
    __typeof__(g_dring_ent) e = DRING_ENT(idx);   // frozen: nothing changes it or its bytes until dring_job_done
    dring_entry(c, e->frame, e->ns);
    if (!c->dir[0]) { dring_job_done(c, idx, 1); return; }
    const char *why = c->failed[0] ? c->failed : NULL;
    if (!why && (c->fd < 0 || e->w != c->sw || e->h != c->sh || e->ll != c->sll || c->seg_frames >= (uint64_t)g_drec_seg_max)) {
        dring_seg_close(c);
        char p[1200]; snprintf(p, sizeof p, "%s/seg-%05ld.part", c->dir, ++c->seg);
        c->fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (c->fd < 0) { snprintf(c->failed, sizeof c->failed, "segment %ld could not be made: %s", c->seg, strerror(errno)); why = c->failed; }
        else {
            c->sw = e->w; c->sh = e->h; c->sll = e->ll; c->seg_frames = 0;
            if (!c->frames) { c->w = e->w; c->h = e->h; }
            fprintf(c->stsv, "%ld\t%u\t%u\tgpk\t%s\t%llu\n", c->seg, e->w, e->h, e->ll ? "bottom_up" : "top_down", (unsigned long long)e->frame);
        }
    }
    if (!why) {
        const uint8_t *p = g_dring_mem + e->off; size_t left = e->len;
        while (left) { ssize_t n = write(c->fd, p, left); if (n <= 0) { if (n < 0 && errno == EINTR) continue; break; } p += n; left -= (size_t)n; }
        if (left) { snprintf(c->failed, sizeof c->failed, "a write to segment %ld failed: %s", c->seg, strerror(errno)); why = c->failed; }
    }
    if (why) {
        if (c->ftsv) fprintf(c->ftsv, "%llu\t%llu\t%llu\t\t\tnot written: %s\n", (unsigned long long)e->frame, (unsigned long long)e->game_frame, (unsigned long long)e->ns, why);
        c->gaps++;
    }
    else {
        fprintf(c->ftsv, "%llu\t%llu\t%llu\t%ld\t%llu\t\n", (unsigned long long)e->frame, (unsigned long long)e->game_frame, (unsigned long long)e->ns, c->seg,
                (unsigned long long)c->seg_frames);
        c->seg_frames++; c->frames++;
    }
    dring_job_done(c, idx, 1);
}
static void dring_write_gap(struct dring_clip *c, uint64_t frame, uint64_t game_frame, uint64_t ns, const char *why) {
    if (!c->opened) dring_clip_open(c);
    dring_entry(c, frame, ns);
    if (c->ftsv) { fprintf(c->ftsv, "%llu\t%llu\t%llu\t\t\t%s\n", (unsigned long long)frame, (unsigned long long)game_frame, (unsigned long long)ns, why); c->gaps++; }
    dring_job_done(c, 0, 0);
}
// ----- Saving (the ring's queue, g_dring_mu held) -----
static int dring_item_cmp(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }
// A trigger at host time T saves the frames of the last DM_RECORD_CLIP_S seconds, [T - N, T]: into the clip still being written, if its window reaches it, or else as a
// new clip that starts after the last clip's window
static void dring_save(const char *kind, uint64_t T, long long unix_s) {
    if (g_dring_last == g_dring_first) { MLOG("DM_RECORD: %s save ignored: nothing is in the ring yet", kind); return; }
    uint64_t clip_ns = (uint64_t)(g_dring_clip_s * 1e9), start = T > clip_ns ? T - clip_ns : 0, lo;
    struct dring_clip *c = g_dring_clip; int merged = 0, incl;
    if (c && !c->closing && start <= c->end_ns) { merged = 1; lo = c->end_ns; incl = 0; }
    else {
        if (!(c = calloc(1, sizeof *c))) return;
        c->start_ns = start; c->fd = -1; c->seg = -1; c->sll = -1;
        c->ring_frames = g_dring_last - g_dring_first; c->ring_bytes = g_dring_cap;
        lo = start; incl = 1;
        if (g_dring_last_end && g_dring_last_end >= start) { lo = g_dring_last_end; incl = 0; c->after_prev = 1; c->cut = "the previous clip's window ended inside this one's"; }
    }
    // The ring's frames and the remembered gaps in the window, in present order: {frame, entry or gap index, 1 for a gap}
    uint64_t (*it)[3] = malloc((g_dring_last - g_dring_first + DRING_NGAPS) * sizeof *it); int n = 0;
    if (!it) { if (!merged) free(c); return; }
    uint64_t oldest_ns = DRING_ENT(g_dring_first)->ns; int64_t before = -1;   // before: the newest frame older than the window
    for (uint64_t i = g_dring_first; i < g_dring_last; i++) {
        __typeof__(g_dring_ent) e = DRING_ENT(i);
        if (e->ns > T) continue;
        if (incl ? e->ns < lo : e->ns <= lo) { if (e->state == DE_FILLED) before = (int64_t)i; continue; }
        if (e->state == DE_FILLED) { it[n][0] = e->frame; it[n][1] = i; it[n][2] = 0; n++; }
    }
#ifdef DREC_BUG_WINDOW
    // A deliberate bug for t_record: one frame older than the window is saved too, which its ring cases must catch
    if (before >= 0 && !merged) { it[n][0] = DRING_ENT(before)->frame; it[n][1] = (uint64_t)before; it[n][2] = 0; n++; }
#else
    (void)before;
#endif
    for (uint64_t gi = g_dring_ngaps > DRING_NGAPS ? g_dring_ngaps - DRING_NGAPS : 0; gi < g_dring_ngaps; gi++) {
        uint64_t gn = g_dring_gaps[gi % DRING_NGAPS].ns;
        if (gn <= T && (incl ? gn >= lo : gn > lo)) { it[n][0] = g_dring_gaps[gi % DRING_NGAPS].frame; it[n][1] = gi; it[n][2] = 1; n++; }
    }
    qsort(it, (size_t)n, sizeof *it, dring_item_cmp);   // by frame: frames reach the ring as their copies complete, and gaps are noted where they happen
    if (!merged && g_dring_evicted && oldest_ns > start && !c->after_prev) c->ring_short = 1;
    if (!merged && !n) { MLOG("DM_RECORD: %s save ignored: no frames of the last %g s are in the ring", kind, g_dring_clip_s); free(it); free(c); return; }
    // The clip's triggers before its jobs: the writer reads them when it opens the clip
    if (c->ntrig < DRING_MAXTRIG) { c->trig[c->ntrig].kind = kind; c->trig[c->ntrig].ns = T; c->trig[c->ntrig].unix_s = unix_s; c->ntrig++; }
    if (!strcmp(kind, "button") && !c->button) { c->button = 1; atomic_fetch_add(&g_dring_btn, 1); }
    c->end_ns = T; g_dring_clip = c; g_dring_last_end = T;
    for (int j = 0; j < n; j++) {
        if (it[j][2]) {
            __typeof__(g_dring_gaps[0]) g = g_dring_gaps[it[j][1] % DRING_NGAPS];
            dispatch_async(g_dring_wq, ^{ dring_write_gap(c, g.frame, g.game_frame, g.ns, g.why); });
        } else {
            uint64_t idx = it[j][1]; DRING_ENT(idx)->state = DE_FROZEN;
            dispatch_async(g_dring_wq, ^{ dring_write_frame(c, idx); });
        }
    }
    free(it);
    c->pending += n;   // before any job can finish: each takes g_dring_mu, held here
    MLOG("DM_RECORD: %s save: %s, %d presents of the last %g s%s", kind, merged ? "merged into the clip being written" : "a new clip", n, g_dring_clip_s,
         c->ring_short ? " (the ring held less than that)" : "");
}
// The triggers whose presents are all in the ring or gaps by now, saved in order (the ring's queue)
static void dring_pending(void) {
    pthread_mutex_lock(&g_dring_mu);
    while (g_dring_npend) {
        int wait = 0;
        for (int k = 0; k < DRING_ENC; k++) wait |= atomic_load_explicit(&g_dring_enc[k].busy, memory_order_acquire) && g_dring_enc[k].frame < g_dring_pend[0].F;
        if (wait) break;
        dring_save(g_dring_pend[0].kind, g_dring_pend[0].T, g_dring_pend[0].unix_s);
        memmove(g_dring_pend, g_dring_pend + 1, --g_dring_npend * sizeof *g_dring_pend);
    }
    pthread_mutex_unlock(&g_dring_mu);
}
static void drec_exit(void);
static int dring_init(const char *dir) {   // drec_on, once
    g_dring = 1;
    g_dring_gb = drec_num(getenv("DM_RECORD_RING_GB"), 16, 0.000001, 1024);
    g_dring_clip_s = drec_num(getenv("DM_RECORD_CLIP_S"), 15, 0.05, 3600);
    g_dring_every_min = drec_num(getenv("DM_RECORD_EVERY_MIN"), 5, 0, 1e6);
    const char *sd = getenv("DM_RECORD_SEED"); char *end = NULL;
    unsigned long long v = sd && *sd ? strtoull(sd, &end, 10) : 0;
    g_dring_seed = sd && *sd && !*end ? v : (uint64_t)time(NULL) * 0x9E3779B97F4A7C15ull ^ ((uint64_t)getpid() << 32) ^ now_ns();
    snprintf(g_drec_root, sizeof g_drec_root, "%s", dir);
    gpk_queues();
    g_dring_wq = dispatch_queue_create("dm.record.writer", DISPATCH_QUEUE_SERIAL);
    if (g_dev) dring_gpu_start();   // else at the first present
    atexit(drec_exit);
    atomic_store(&g_drec, 1);
    MLOG("DM_RECORD: ring mode: the last %g s of play kept compressed in a ring of %g GB, made at the first frame; the timer %s (a mean of %g min, seed %llu) and the button "
         "save clips to %s, which must be on a network disk", g_dring_clip_s, g_dring_gb, g_dring_every_min > 0 ? "on" : "off", g_dring_every_min,
         (unsigned long long)g_dring_seed, g_drec_root);
    return 1;
}
// The starts and stops (g_drec_ctl)
static void drec_start(const char *how) {
    int st = atomic_load(&g_drec); if (st != 2 && st != 3) return;
    uint64_t sess = atomic_load(&g_drec_sess) + 1;
    __block int ok = 0; dispatch_sync(g_drec_q, ^{ ok = drec_sess_open(sess, how); });
    if (!ok) { atomic_store(&g_drec, 3); return; }
    atomic_store(&g_drec_frames_n, 0); atomic_store(&g_drec_sess, sess); atomic_store(&g_drec, 1);
}
static void drec_stop(const char *why, double wait_s) {
    int st = atomic_load(&g_drec);
    if (st == 1) atomic_store(&g_drec, 2);   // no new copies from here on
    for (int i = 0; i < wait_s * 1000; i++) {   // the frames already copied reach the disk first
        int busy = 0; for (int k = 0; k < DREC_RING; k++) busy |= atomic_load_explicit(&g_drec_ring[k].busy, memory_order_acquire);
        if (!busy) break;
        usleep(1000);
    }
    dispatch_sync(g_drec_q, ^{ drec_sess_close(why, 0); });
    if (atomic_load(&g_drec) == 3) atomic_store(&g_drec, 2);
}
static void drec_exit(void) {
    if (g_dring) {   // the clips being written get up to 2 s to finish; one that does not has no DONE, so nothing takes it half written
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        dispatch_async(g_dring_q, ^{ dispatch_async(g_dring_wq, ^{ dispatch_semaphore_signal(done); }); });
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC))) MLOG("[RED] DM_RECORD: the game quit while a clip was still being written");
        return;
    }
    if (!g_drec_ctl) return;
    dispatch_sync(g_drec_ctl, ^{ drec_stop("the game quit", 0.5); });
}
static int drec_on(void) {   // DM_RECORD is set and allowed (sessions may run): present snapshots stay on
    int st = atomic_load(&g_drec);
    if (st >= 0) return st > 0;
    atomic_store(&g_drec, 0);
    const char *dir = getenv("DM_RECORD");
    if (!dir || !*dir) return 0;
    if (fg_on()) { MLOG("[RED] DM_RECORD: not recording, because frame generation is on (DM_FRAMEGEN): a generated frame must never become a recorded one"); return 0; }
    const char *e = getenv("DM_RECORD_SEGMENT"); if (e && atol(e) > 0) g_drec_seg_max = atol(e);
    e = getenv("DM_RECORD_MIN_FREE_GB"); if (e && *e) g_drec_min_free_gb = atof(e);
    e = getenv("DM_RECORD_MODE");
    if (e && !strcmp(e, "ring")) return dring_init(dir);   // the folder is made at the first clip, and only on a network disk
    if (e && *e && strcmp(e, "session")) MLOG("[RED] DM_RECORD_MODE=%s: session or ring; recording in sessions", e);
    if (mkdir(dir, 0755) && errno != EEXIST) { MLOG("[RED] DM_RECORD: cannot make %s: %s", dir, strerror(errno)); return 0; }
    snprintf(g_drec_root, sizeof g_drec_root, "%s", dir);
    g_drec_q = dispatch_queue_create("dm.record", DISPATCH_QUEUE_SERIAL);
    g_drec_ctl = dispatch_queue_create("dm.record.control", DISPATCH_QUEUE_SERIAL);
    g_drec_ls = [[MTLSharedEventListener alloc] initWithDispatchQueue:g_drec_q];
    atexit(drec_exit);
    atomic_store(&g_drec, 2);
    e = getenv("DM_RECORD_AT_START");
    if (e && atoi(e) > 0) { atomic_store(&g_drec_want, 1); dispatch_sync(g_drec_ctl, ^{ drec_start("DM_RECORD_AT_START"); }); }
    else MLOG("DM_RECORD: ready, paused: a toggle starts a session (Shift+Tab or DM_RECORD_BUTTON on the Mac, the DM_CTL line \"record\")");
    return 1;
}
static int drec_active(void) { return atomic_load_explicit(&g_drec, memory_order_relaxed) == 1; }
// Starts a session when none runs and stops the one running: 1 when the toggle asked for recording, 0 for a pause, -1 when DM_RECORD is off. The work runs on the control
// queue, so the caller (the main thread) never waits for the disk; dm_gfx_record_state says what happened.
// In ring mode it saves a clip instead, and returns 2.
int dm_gfx_record_toggle(void) {
    if (!drec_on()) return -1;
    if (g_dring) { pthread_mutex_lock(&g_dring_mu); dring_trigger("button", g_drec_clock()); pthread_mutex_unlock(&g_dring_mu); return 2; }
    int want = !atomic_load(&g_drec_want); atomic_store(&g_drec_want, want);
    dispatch_async(g_drec_ctl, ^{ if (want) drec_start("toggle"); else drec_stop("the player stopped it", 2.0); });
    return want;
}
// 1 while a session runs, 0 paused or after a stop on an error, -1 when DM_RECORD is off. In ring mode, 1 while a clip the button asked for is written: never for the
// timer's alone, which the player must not see
int dm_gfx_record_state(void) {
    int st = atomic_load(&g_drec);
    if (g_dring && st == 1) return atomic_load(&g_dring_btn) > 0;
    return st == 1 ? 1 : st <= 0 ? -1 : 0;
}
// A frame not recorded, with the reason (the presenting thread)
static void drec_gap(const char *why) {
    if (!drec_active()) return;
    if (g_dring) { dring_gap(why); return; }
    uint64_t sess = atomic_load(&g_drec_sess), f = atomic_fetch_add(&g_drec_frames_n, 1), gf = atomic_load(&g_cur_frame), ns = now_ns();
    dispatch_async(g_drec_q, ^{
        if (!g_drec_open || g_drec_open_sess != sess) return;
        fprintf(g_drec_ftsv, "%llu\t%llu\t%llu\t\t\t%s\n", (unsigned long long)f, (unsigned long long)gf, (unsigned long long)ns, why);
        if (g_drec_gaps++ % 600 == 0) MLOG("DM_RECORD: frame %llu not recorded: %s (%llu gaps so far)", (unsigned long long)f, why, (unsigned long long)g_drec_gaps);
    });
}
// In snap_take's command buffer, after its barrier behind the frame's work: the shown crop of raw (the snapshot's source) into a free ring buffer. Returns the slot, or -1
// with the frame written as a gap. drec_commit(slot, v) hands the slot to the writer once the snapshot's event reaches v. In ring mode gpk compresses the crop from pic,
// the snapshot copied from raw just before (dring_frame).
static int drec_copy(id<MTL4ComputeCommandEncoder> ce, id<MTLTexture> raw, id<MTLTexture> pic, const int crop[4]) {
    if (!drec_active()) return -1;
    if (g_dring) return dring_frame(ce, raw, pic, crop);
    int bgra = raw.pixelFormat == MTLPixelFormatBGRA8Unorm;
    if (!bgra && raw.pixelFormat != MTLPixelFormatRGBA8Unorm) { drec_gap("not an 8-bit RGBA or BGRA picture"); return -1; }
    NSUInteger r[4]; present_crop_rect(raw, crop, r);
    size_t need = r[2] * r[3] * 4;
    int k = -1;
    for (int i = 0; i < DREC_RING && k < 0; i++) if (!atomic_load_explicit(&g_drec_ring[i].busy, memory_order_acquire)) k = i;
    if (k < 0) { drec_gap("the writer is behind: every buffer is waiting for the disk"); return -1; }
    __typeof__(&g_drec_ring[0]) s = &g_drec_ring[k];
    if (!s->buf || s->buf.length < need) {   // a free slot's buffer is no longer read by the GPU or the writer
        id<MTLBuffer> nb = [g_dev newBufferWithLength:need options:MTLResourceStorageModeShared];
        if (!nb) { drec_gap("no memory for a buffer"); return -1; }
        if (s->buf) {
            pthread_mutex_lock(&g_res_commit_mu);
            atomic_fetch_sub_explicit(&g_snap_bytes, s->buf.allocatedSize, memory_order_relaxed); [g_snap_res removeAllocation:s->buf]; [g_snap_res commit];
            pthread_mutex_unlock(&g_res_commit_mu);
        }
        snap_res_add(nb); atomic_fetch_add_explicit(&g_snap_bytes, nb.allocatedSize, memory_order_relaxed);
        s->buf = nb;
    }
    [ce copyFromTexture:raw sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(r[0], r[1], 0) sourceSize:MTLSizeMake(r[2], r[3], 1)
               toBuffer:s->buf destinationOffset:0 destinationBytesPerRow:r[2] * 4 destinationBytesPerImage:need];
    s->sess = atomic_load(&g_drec_sess); s->frame = atomic_fetch_add(&g_drec_frames_n, 1); s->game_frame = atomic_load(&g_cur_frame); s->ns = now_ns();
    s->w = r[2]; s->h = r[3]; s->bgra = bgra; s->ll = atomic_load(&g_drec_ll);
    atomic_store_explicit(&s->busy, 1, memory_order_release);
    return k;
}
static void drec_commit(int k, uint64_t v) {
    if (k < 0) return;
    if (g_dring) { [g_snap_ev notifyListener:g_dring_ls atValue:v block:^(id<MTLSharedEvent> ev, uint64_t value) { (void)ev; (void)value; dring_land(k); }]; return; }
    [g_snap_ev notifyListener:g_drec_ls atValue:v block:^(id<MTLSharedEvent> ev, uint64_t value) { (void)ev; (void)value; drec_write(k); }];
}
// ---------- Bursts compressed in memory (DM_BURST_MODE=gpk) ----------
// A burst (DM_BURST, nvn_mtl.m dm_gfx_burst) saves the presents of its first DM_BURST_S seconds (default 5, whatever the frame rate: about 600 frames at 120 fps), or a
// number of them that DM_CTL's "burst N" asks for. Each present's snapshot is compressed by gpk in snap_take's command buffer, as the ring's are, into one of DBURST_ENC
// encoder slots; the ring's queue copies the bits into memory of their own, and a writer queue writes them to the burst's folder in present order. The present waits only
// for the GPU: frames are held in memory while the folder (the NAS) takes them, so a burst is as long as asked at any frame rate and the game never waits for the disk.
// The rules are the bursts' own, not the ring's: a present that finds every encoder slot busy waits for one (up to DBURST_WAIT_MS), since a burst is wanted whole; a
// present with no snapshot, or one that would take the held frames past DM_BURST_MEM_GB (default 8), is a gap, written in frames.tsv with its reason.
// A burst starts at the first present after the press and ends at the first present DM_BURST_S after that one, which is not in it. Files, in <DM_BURST>/burst-NNN/:
// seg-NNNNN.gpk (the ring's segment format: tools/gpk/README.md in Nakawari, dm/gfx/tests/gpk.h), segments.tsv and frames.tsv as a ring clip's (frames numbered from 0
// in the burst, gaps included, then the line that ends it), capture.json, and DONE last, once every file is flushed to the folder's disk. Nakawari's pack_bursts.py
// decodes a burst to the PNG frames and burst.json that raw bursts become. Never with frame generation: a generated frame must never become a captured one.
#define DBURST_ENC 4
#define DBURST_WAIT_MS 100
struct dburst_item { uint64_t game_frame, ns, len; const char *why; uint8_t *bytes; uint32_t w, h; int ll; };   // a present of a burst: its compressed frame, or a gap (why)
struct dburst {
    char dir[960]; int seq;
    uint64_t want, dur_ns, t0, n;   // frames asked for (0: by time); the length; the first present's host time; presents numbered so far (g_dburst_mu)
    struct dburst_item **it; uint64_t cap;   // present i's item once stored, until written (g_dburst_mu)
    int ended, refs;   // no present joins any more; writer jobs queued (g_dburst_mu)
    uint64_t next;   // the writer's next present to write (g_dburst_mu to read it[next])
    long long unix_s; int waits; uint64_t wait_max_ns;   // presents that waited for an encoder slot, and the longest wait (g_dburst_mu)
    // The writer's own (g_dburst_wq)
    int fd, sll, frames, gaps, done; uint32_t sw, sh, w, h; long seg; uint64_t seg_frames, first_ns, last_ns; FILE *ftsv, *stsv; char failed[1200];
};
static int g_dburst = -1;   // -1 not read yet, 0 off (raw PPM bursts), 1 gpk bursts, 2 asked for but refused (frame generation on)
static double g_dburst_s = 5, g_dburst_mem_gb = 8;
static pthread_mutex_t g_dburst_mu = PTHREAD_MUTEX_INITIALIZER;
static dispatch_queue_t g_dburst_wq;
static struct gpk_slot g_dburst_enc[DBURST_ENC];
static struct dburst_item g_dburst_lost = {.why = "no memory to note this present"};   // a present whose own note could not be made: still written, as a gap
static struct dburst *g_dburst_cur;   // the burst presents join, NULL when none runs (g_dburst_mu)
static _Atomic uint64_t g_dburst_held;   // bytes of compressed frames in memory, waiting for the writer
static _Atomic int g_dburst_unwritten;   // presents of every burst not yet written (the front end's light)
static int dburst_on(void) {   // DM_BURST with DM_BURST_MODE=gpk, read once: present snapshots stay on
    if (g_dburst >= 0) return g_dburst == 1;
    g_dburst = 0;
    const char *dir = getenv("DM_BURST"), *m = getenv("DM_BURST_MODE");
    if (!dir || !*dir || !m || strcmp(m, "gpk")) { if (m && *m && strcmp(m, "gpk") && strcmp(m, "ppm")) MLOG("[RED] DM_BURST_MODE=%s: ppm or gpk; bursts are raw PPM", m); return 0; }
    if (fg_on()) { g_dburst = 2; MLOG("[RED] DM_BURST_MODE=gpk: no bursts, because frame generation is on (DM_FRAMEGEN): a generated frame must never become a captured one"); return 0; }
    g_dburst_s = drec_num(getenv("DM_BURST_S"), 5, 0.05, 3600);
    g_dburst_mem_gb = drec_num(getenv("DM_BURST_MEM_GB"), 8, 0.000001, 1024);
    g_dburst_wq = dispatch_queue_create("dm.burst.writer", DISPATCH_QUEUE_SERIAL);
    if (g_dev) dring_gpu_start(); else gpk_queues();   // else the pipelines at the first present
    g_dburst = 1;
    if (getenv("DM_BURST_FRAMES")) MLOG("DM_BURST_FRAMES is for raw bursts (DM_BURST_MODE=ppm); a gpk burst lasts DM_BURST_S");
    MLOG("burst: gpk mode: a burst is the presents of %g s, compressed on the GPU and held in memory (up to %g GB) while %s takes them", g_dburst_s, g_dburst_mem_gb, dir);
    return 1;
}
static void dburst_drain(struct dburst *b);
static void dburst_kick(struct dburst *b) {   // g_dburst_mu held: a writer job for b
    b->refs++;
    dispatch_async(g_dburst_wq, ^{ dburst_drain(b); });
}
static void dburst_end(struct dburst *b, const char *why) {   // g_dburst_mu held
    b->ended = 1; if (g_dburst_cur == b) g_dburst_cur = NULL;
    MLOG("burst %d: %llu presents %s; %d waited for an encoder slot (the longest %.2f ms)", b->seq, (unsigned long long)b->n, why, b->waits, b->wait_max_ns / 1e6);
    dburst_kick(b);
}
// A present at host time ns joins the running burst (g_dburst_mu held): its number in the burst, or NULL when none runs or the burst has just ended
static struct dburst *dburst_join(uint64_t ns, uint64_t *idx) {
    struct dburst *b = g_dburst_cur;
    if (!b) return NULL;
    if (!b->n) b->t0 = ns;
#ifdef DBURST_BUG_LEN
    if (!b->want && ns - b->t0 > b->dur_ns) { dburst_end(b, "taken: its length is up"); return NULL; }   // a deliberate bug for t_record: one present too many
#else
    if (!b->want && ns - b->t0 >= b->dur_ns) { dburst_end(b, "taken: its length is up"); return NULL; }
#endif
    if (b->n == b->cap) {
        uint64_t nc = b->cap ? b->cap * 2 : 1024; struct dburst_item **ni = realloc(b->it, nc * sizeof *ni);
        if (!ni) { dburst_end(b, "taken, then it ended early: no memory for its list of presents"); return NULL; }
        memset(ni + b->cap, 0, (nc - b->cap) * sizeof *ni); b->it = ni; b->cap = nc;
    }
    *idx = b->n++; atomic_fetch_add(&g_dburst_unwritten, 1);
    if (b->want && b->n == b->want) dburst_end(b, "taken: as many as asked");
    return b;
}
static void dburst_put(struct dburst *b, uint64_t idx, struct dburst_item *it) {   // g_dburst_mu held: present idx stored (a frame or a gap) for the writer
    b->it[idx] = it; dburst_kick(b);
}
static void dburst_gap_item(struct dburst *b, uint64_t idx, uint64_t game_frame, uint64_t ns, const char *why) {   // g_dburst_mu held
    struct dburst_item *it = calloc(1, sizeof *it);
    if (!it) { dburst_put(b, idx, &g_dburst_lost); return; }   // the writer waits for every present in order, so each gets an item
    it->game_frame = game_frame; it->ns = ns; it->why = why;
    dburst_put(b, idx, it);
}
// A present of a running burst that is not compressed (the presenting thread)
static void dburst_gap(const char *why) {
    if (g_dburst != 1) return;
    pthread_mutex_lock(&g_dburst_mu);
    uint64_t ns = g_drec_clock(), idx; struct dburst *b = dburst_join(ns, &idx);
    if (b) dburst_gap_item(b, idx, atomic_load(&g_cur_frame), ns, why);
    pthread_mutex_unlock(&g_dburst_mu);
}
// In snap_take's command buffer, as dring_frame: the shown crop compressed into a free slot for the running burst. Returns the slot, or -1 (no burst runs, or a gap)
static int dburst_frame(id<MTL4ComputeCommandEncoder> ce, id<MTLTexture> raw, id<MTLTexture> pic, const int crop[4]) {
    if (g_dburst != 1) return -1;
    pthread_mutex_lock(&g_dburst_mu); int running = g_dburst_cur != NULL; pthread_mutex_unlock(&g_dburst_mu);
    if (!running) return -1;
    const char *why = gpk_unfit(raw, pic);
    if (why) { dburst_gap(why); return -1; }
    NSUInteger r[4]; present_crop_rect(raw, crop, r);
    int k = -1; uint64_t w0 = now_ns(), waited = 0;
    for (;;) {   // a burst is wanted whole: the present waits for the GPU to finish an earlier frame rather than lose this one
        for (int i = 0; i < DBURST_ENC && k < 0; i++) if (!atomic_load_explicit(&g_dburst_enc[i].busy, memory_order_acquire)) k = i;
        waited = now_ns() - w0;
        if (k >= 0 || waited >= DBURST_WAIT_MS * 1000000ull) break;
        usleep(200);
    }
    if (k < 0) { dburst_gap("the encoder was still busy with earlier frames after 100 ms (DBURST_WAIT_MS)"); return -1; }
    struct gpk_slot *s = &g_dburst_enc[k];
    if (!gpk_slot_fit(s, r[2], r[3], &why)) { dburst_gap(why); return -1; }
    pthread_mutex_lock(&g_dburst_mu);
    uint64_t ns = g_drec_clock(), idx; struct dburst *b = dburst_join(ns, &idx);
    if (b && waited > 1000000) { b->waits++; if (waited > b->wait_max_ns) b->wait_max_ns = waited; }   // a millisecond or more counts as a wait
    if (b) { s->burst = b; s->frame = idx; s->game_frame = atomic_load(&g_cur_frame); s->ns = ns; s->ll = atomic_load(&g_drec_ll); atomic_store_explicit(&s->busy, 1, memory_order_release); }
    pthread_mutex_unlock(&g_dburst_mu);
    if (!b) return -1;
    gpk_encode_slot(ce, g_dburst_args, pic, r, s);
    return k;
}
// The ring's queue, once slot k's kernels have run: the frame's header and bits copied into memory of its own, or a gap; the slot is free again
static void dburst_land(int k) {
    struct gpk_slot *s = &g_dburst_enc[k];
    const uint8_t *base = s->buf.contents; uint32_t bits = ((const uint32_t *)(base + s->o_row))[s->h];
    struct dburst_item *it = calloc(1, sizeof *it);
    if (it) {
        it->game_frame = s->game_frame; it->ns = s->ns; it->w = (uint32_t)s->w; it->h = (uint32_t)s->h; it->ll = s->ll;
        uint64_t len = 16 + 4 * (((uint64_t)bits + 31) / 32);
        if (bits == DRING_GPK_BAD) it->why = "the GPU could not compress it (gpk_c marked it bad)";
        else if (atomic_load(&g_dburst_held) + len > (uint64_t)(g_dburst_mem_gb * 1e9)) it->why = "the frames held for the writer fill DM_BURST_MEM_GB";
        else if (!(it->bytes = malloc(len))) it->why = "no memory for the frame";
        else {
            uint32_t hdr[4] = {DRING_GPK_MAGIC, (uint32_t)s->w, (uint32_t)s->h, bits};
            memcpy(it->bytes, hdr, 16); memcpy(it->bytes + 16, base + s->o_words, len - 16);
            it->len = len; atomic_fetch_add(&g_dburst_held, len);
        }
    }
    pthread_mutex_lock(&g_dburst_mu);
    dburst_put(s->burst, s->frame, it ? it : &g_dburst_lost);
    atomic_store_explicit(&s->busy, 0, memory_order_release);
    pthread_mutex_unlock(&g_dburst_mu);
}
static void dburst_commit(int k, uint64_t v) {
    if (k < 0) return;
    [g_snap_ev notifyListener:g_dring_ls atValue:v block:^(id<MTLSharedEvent> ev, uint64_t value) { (void)ev; (void)value; dburst_land(k); }];
}
// ----- Writing a burst (the writer, g_dburst_wq) -----
static int dburst_close_fd(int fd) { int bad = fsync(fd) != 0; return close(fd) || bad; }   // flushed to the folder's disk first: DONE means the bytes are there
static int dburst_fclose(FILE *f) { int bad = fflush(f) || fsync(fileno(f)); return fclose(f) || bad; }
static void dburst_seg_close(struct dburst *b) {
    if (b->fd < 0) return;
    if (dburst_close_fd(b->fd) && !b->failed[0]) snprintf(b->failed, sizeof b->failed, "segment %ld could not be flushed and closed: %s", b->seg, strerror(errno));
    b->fd = -1;
    char p[1100], q[1100]; snprintf(p, sizeof p, "%s/seg-%05ld.part", b->dir, b->seg); snprintf(q, sizeof q, "%s/seg-%05ld.gpk", b->dir, b->seg);
    if (rename(p, q) && !b->failed[0]) snprintf(b->failed, sizeof b->failed, "segment %ld could not be renamed from .part: %s", b->seg, strerror(errno));
}
static void dburst_write(struct dburst *b, uint64_t idx, struct dburst_item *it) {
    if (!b->ftsv && !b->failed[0]) {
        char p[1100];
        snprintf(p, sizeof p, "%s/frames.tsv", b->dir); b->ftsv = fopen(p, "w");
        snprintf(p, sizeof p, "%s/segments.tsv", b->dir); b->stsv = fopen(p, "w");
        if (!b->ftsv || !b->stsv) snprintf(b->failed, sizeof b->failed, "its files could not be made in %s: %s", b->dir, strerror(errno));
        else { fputs("frame\tgame_frame\tpresent_ns\tsegment\tindex\tgap\n", b->ftsv); fputs("segment\twidth\theight\tformat\trows\tfirst_frame\n", b->stsv); }
    }
    if (!b->frames && !b->gaps) b->first_ns = it->ns;
    b->last_ns = it->ns;
    const char *why = it->why ? it->why : b->failed[0] ? b->failed : NULL;
    if (!why && (b->fd < 0 || it->w != b->sw || it->h != b->sh || it->ll != b->sll)) {
        dburst_seg_close(b);
        char p[1100]; snprintf(p, sizeof p, "%s/seg-%05ld.part", b->dir, ++b->seg);
        b->fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (b->fd < 0) { snprintf(b->failed, sizeof b->failed, "segment %ld could not be made: %s", b->seg, strerror(errno)); why = b->failed; }
        else {
            b->sw = it->w; b->sh = it->h; b->sll = it->ll; b->seg_frames = 0;
            if (!b->frames) { b->w = it->w; b->h = it->h; }
            fprintf(b->stsv, "%ld\t%u\t%u\tgpk\t%s\t%llu\n", b->seg, it->w, it->h, it->ll ? "bottom_up" : "top_down", (unsigned long long)idx);
        }
    }
    if (!why) {
        const uint8_t *p = it->bytes; size_t left = it->len;
        while (left) { ssize_t n = write(b->fd, p, left); if (n <= 0) { if (n < 0 && errno == EINTR) continue; break; } p += n; left -= (size_t)n; }
        if (left) { snprintf(b->failed, sizeof b->failed, "a write to segment %ld failed: %s", b->seg, strerror(errno)); why = b->failed; }
    }
    if (why) { if (b->ftsv) fprintf(b->ftsv, "%llu\t%llu\t%llu\t\t\t%s%s\n", (unsigned long long)idx, (unsigned long long)it->game_frame, (unsigned long long)it->ns, it->why ? "" : "not written: ", why); b->gaps++; }
    else {
        fprintf(b->ftsv, "%llu\t%llu\t%llu\t%ld\t%llu\t\n", (unsigned long long)idx, (unsigned long long)it->game_frame, (unsigned long long)it->ns, b->seg, (unsigned long long)b->seg_frames);
        b->seg_frames++; b->frames++;
    }
    if (it->bytes) { free(it->bytes); atomic_fetch_sub(&g_dburst_held, it->len); }
    if (it != &g_dburst_lost) free(it);
    atomic_fetch_sub(&g_dburst_unwritten, 1);
}
// Once its last present is written: the segment and lists flushed, capture.json, and DONE last, which whatever takes the burst waits for
static void dburst_finish(struct dburst *b) {
    b->done = 1;
    dburst_seg_close(b);
    if (b->ftsv) {
        fprintf(b->ftsv, "%llu\t\t\t\t\t%s: %s\n", (unsigned long long)b->n, b->failed[0] ? "stopped" : "ended", b->failed[0] ? b->failed : "the burst is complete");
        if (dburst_fclose(b->ftsv) && !b->failed[0]) snprintf(b->failed, sizeof b->failed, "frames.tsv could not be written whole");
    }
    if (b->stsv && dburst_fclose(b->stsv) && !b->failed[0]) snprintf(b->failed, sizeof b->failed, "segments.tsv could not be written whole");
    b->ftsv = b->stsv = NULL;
    char p[1100], q[1100]; snprintf(p, sizeof p, "%s/capture.json", b->dir);
    const char *ft = getenv("DM_FPS_TARGET");
    FILE *js = fopen(p, "w");
    if (js) {
        fprintf(js, "{\"version\": 1, \"mode\": \"burst\", \"format\": \"gpk\", \"game\": \"%s\", \"burst\": %d, \"started_unix\": %lld, ", DM_GAME_ID, b->seq, b->unix_s);
        if (b->want) fprintf(js, "\"seconds\": null, \"frames_asked\": %llu, ", (unsigned long long)b->want); else fprintf(js, "\"seconds\": %g, \"frames_asked\": null, ", g_dburst_s);
        fprintf(js, "\"presents\": %llu, \"frames\": %d, \"gaps\": %d, \"first_ns\": %llu, \"last_ns\": %llu, \"width\": %u, \"height\": %u, \"waits\": %d, \"wait_max_ms\": %.2f, "
                    "\"fps_target\": \"%s\", \"profile_fps_target\": %d, \"profile_fps_max\": %d, \"framegen\": 0, \"present_ns_clock\": \"now_ns\", \"error\": ",
                (unsigned long long)b->n, b->frames, b->gaps, (unsigned long long)b->first_ns, (unsigned long long)b->last_ns, b->w, b->h, b->waits, b->wait_max_ns / 1e6,
                ft ? ft : "", DM_GAME_FPS_TARGET, DM_GAME_FPS_MAX);
        if (b->failed[0]) fprintf(js, "\"%s\"}\n", b->failed); else fputs("null}\n", js);
        if (dburst_fclose(js) && !b->failed[0]) snprintf(b->failed, sizeof b->failed, "capture.json could not be written");
    } else if (!b->failed[0]) snprintf(b->failed, sizeof b->failed, "capture.json could not be made");
    snprintf(p, sizeof p, "%s/DONE.tmp", b->dir); snprintf(q, sizeof q, "%s/DONE", b->dir);
    FILE *d = fopen(p, "w"); int ok = d != NULL;
    if (d) {
        fprintf(d, "frames\t%d\ngaps\t%d\nwidth\t%u\nheight\t%u\nformat\tgpk\nend\t%s\n", b->frames, b->gaps, b->w, b->h, b->failed[0] ? b->failed : "complete");
        ok = !dburst_fclose(d);
    }
    if (!ok || rename(p, q)) MLOG("[RED] burst %d: %s: cannot write DONE (%s)", b->seq, b->dir, strerror(errno));
    MLOG("%sburst %d written: %d frames and %d gaps over %.2f s → %s%s%s", b->failed[0] ? "[RED] " : "", b->seq, b->frames, b->gaps, (b->last_ns - b->first_ns) / 1e9, b->dir,
         b->failed[0] ? "; " : "", b->failed);
    free(b->it); b->it = NULL;
}
// A writer job: every present stored so far written in order, then the burst finished once it has ended and nothing of it is left; freed after its last job
static void dburst_drain(struct dburst *b) {
    for (;;) {
        pthread_mutex_lock(&g_dburst_mu);
        struct dburst_item *it = !b->done && b->next < b->n ? b->it[b->next] : NULL; uint64_t idx = b->next;
        int fin = !b->done && !it && b->ended && b->next == b->n;
        if (it) { b->it[idx] = NULL; b->next++; }
        pthread_mutex_unlock(&g_dburst_mu);
        if (it) { dburst_write(b, idx, it); continue; }
        if (fin) dburst_finish(b);
        break;
    }
    pthread_mutex_lock(&g_dburst_mu); int last = --b->refs == 0 && b->done; pthread_mutex_unlock(&g_dburst_mu);
    if (last) free(b);
}
// dm_gfx_burst's gpk side: a burst into dir, of `frames` presents or (0) of DM_BURST_S seconds, from the next present. 1 when started.
static int dburst_start(const char *dir, int seq, int frames) {
    struct dburst *b = calloc(1, sizeof *b);
    if (!b) return 0;
    snprintf(b->dir, sizeof b->dir, "%s", dir); b->seq = seq; b->want = frames > 0 ? (uint64_t)frames : 0; b->dur_ns = (uint64_t)(g_dburst_s * 1e9);
    b->fd = -1; b->seg = -1; b->sll = -1; b->unix_s = (long long)time(NULL);
    pthread_mutex_lock(&g_dburst_mu);
    int busy = g_dburst_cur != NULL;
    if (!busy) g_dburst_cur = b;
    pthread_mutex_unlock(&g_dburst_mu);
    if (busy) { free(b); return 0; }
    if (b->want) MLOG("burst %d: the next %d presents, compressed in memory → %s", seq, frames, dir);
    else MLOG("burst %d: the presents of the next %g s, compressed in memory → %s", seq, g_dburst_s, dir);
    return 1;
}
static int dburst_running(void) { pthread_mutex_lock(&g_dburst_mu); int r = g_dburst_cur != NULL; pthread_mutex_unlock(&g_dburst_mu); return r; }
