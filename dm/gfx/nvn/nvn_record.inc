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
int dm_gfx_record_toggle(void) {
    if (!drec_on()) return -1;
    int want = !atomic_load(&g_drec_want); atomic_store(&g_drec_want, want);
    dispatch_async(g_drec_ctl, ^{ if (want) drec_start("toggle"); else drec_stop("the player stopped it", 2.0); });
    return want;
}
// 1 while a session runs, 0 paused or after a stop on an error, -1 when DM_RECORD is off
int dm_gfx_record_state(void) { int st = atomic_load(&g_drec); return st == 1 ? 1 : st <= 0 ? -1 : 0; }
// A frame not recorded, with the reason (the presenting thread)
static void drec_gap(const char *why) {
    if (!drec_active()) return;
    uint64_t sess = atomic_load(&g_drec_sess), f = atomic_fetch_add(&g_drec_frames_n, 1), gf = atomic_load(&g_cur_frame), ns = now_ns();
    dispatch_async(g_drec_q, ^{
        if (!g_drec_open || g_drec_open_sess != sess) return;
        fprintf(g_drec_ftsv, "%llu\t%llu\t%llu\t\t\t%s\n", (unsigned long long)f, (unsigned long long)gf, (unsigned long long)ns, why);
        if (g_drec_gaps++ % 600 == 0) MLOG("DM_RECORD: frame %llu not recorded: %s (%llu gaps so far)", (unsigned long long)f, why, (unsigned long long)g_drec_gaps);
    });
}
// In snap_take's command buffer, after its barrier behind the frame's work: the shown crop of raw (the snapshot's source) into a free ring buffer. Returns the slot, or -1
// with the frame written as a gap. drec_commit(slot, v) hands the slot to the writer once the snapshot's event reaches v.
static int drec_copy(id<MTL4ComputeCommandEncoder> ce, id<MTLTexture> raw, const int crop[4]) {
    if (!drec_active()) return -1;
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
    [g_snap_ev notifyListener:g_drec_ls atValue:v block:^(id<MTLSharedEvent> ev, uint64_t value) { (void)ev; (void)value; drec_write(k); }];
}
