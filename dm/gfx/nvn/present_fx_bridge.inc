// The Graphics menu's link to nxnative's own MetalFX present upscaling (DM_PRESENT_UPSCALE; the graphics-menu overlay, process notes in its README.md). Included by nvn_mtl.m after fx_encode.
// No scaler of its own: the menu switches g_fx_mode, which fx_encode reads each present, and present_fx_note (called after the window's fx_encode) records what that present did for the status line.
// Exported for present_fx_menu.inc (front_mac.m): mtl_fx_get_mode, mtl_fx_set_mode, mtl_fx_available, mtl_fx_status.
enum { FXN_NONE, FXN_OFF, FXN_USED, FXN_SMALL, FXN_SETTLING, FXN_REFUSED };
static _Atomic int g_fxn_kind;                        // what the last window present did (FXN_*), written by the present thread
static _Atomic unsigned g_fxn_cw, g_fxn_ch, g_fxn_ow, g_fxn_oh;   // its content size and its rectangle on the window (vp)
static void present_fx_note(id<MTLTexture> up, const NSUInteger r[4], MTLViewport vp) {
    NSUInteger cw = r[2], ch = r[3], ow = (NSUInteger)vp.width, oh = (NSUInteger)vp.height;
    int k = !fx_mode() ? FXN_OFF : up ? FXN_USED : !fx_wanted(vp, cw, ch) ? FXN_SMALL
          : (g_fx_present.refused[0] == cw && g_fx_present.refused[1] == ch && g_fx_present.refused[3] == ow && g_fx_present.refused[4] == oh) ? FXN_REFUSED : FXN_SETTLING;
    g_fxn_cw = (unsigned)cw; g_fxn_ch = (unsigned)ch; g_fxn_ow = (unsigned)ow; g_fxn_oh = (unsigned)oh; g_fxn_kind = k;
}
int mtl_fx_available(void) { return g_q4 && [MTLFXSpatialScalerDescriptor supportsMetal4FX:g_dev]; }
// The menu is installed once the window exists, before graphics start (front_run). fx_mode() caches its first answer, and asked then, with no Metal 4 queue yet,
// it answered "no MetalFX spatial scaler" for the whole run, on an M5 Max too. So before the device is decided the menu answers from the setting without caching, and a
// saved choice becomes the setting itself, as if the app had been started with DM_PRESENT_UPSCALE: the first present, with the queue made, decides.
static int fx_device_decided(void) { return g_q4 || g_classic; }
static int fx_setting(void) { const char *e = getenv("DM_PRESENT_UPSCALE"); return e && (!strcmp(e, "metalfx") || !strcmp(e, "1")); }
int mtl_fx_get_mode(void) { return fx_device_decided() ? fx_mode() : fx_setting(); }
void mtl_fx_set_mode(int m) {   // main thread (the menu); the present thread picks it up at its next present
    if (!fx_device_decided()) { setenv("DM_PRESENT_UPSCALE", m ? "metalfx" : "off", 1); MLOG("present upscaling: %s from the start (the Graphics menu's saved choice)", m ? "metalfx" : "off"); return; }
    m = m && mtl_fx_available();
    fx_mode(); g_fx_mode = m;   // fx_mode() first, so its one-time read of DM_PRESENT_UPSCALE cannot overwrite the choice later
    MLOG("present upscaling: %s (Graphics menu)", m ? "metalfx" : "off, bilinear");
}
void mtl_fx_status(char *out, size_t n) {
    if (!fx_device_decided()) { snprintf(out, n, "%s (starting)", fx_setting() ? "MetalFX" : "Bilinear"); return; }
    unsigned cw = g_fxn_cw, ch = g_fxn_ch, ow = g_fxn_ow, oh = g_fxn_oh;
    switch (fx_mode() && !mtl_fx_available() ? -1 : (int)g_fxn_kind) {
    case -1:           snprintf(out, n, "Bilinear (MetalFX is not available on this Mac)"); break;
    case FXN_USED:     snprintf(out, n, "MetalFX spatial, %ux%u to %ux%u", cw, ch, ow, oh); break;
    case FXN_OFF:      snprintf(out, n, "Bilinear (Upscaling is Off)"); break;
    case FXN_SMALL:    snprintf(out, n, "Bilinear (the window, %ux%u, is not larger than the picture, %ux%u)", ow, oh, cw, ch); break;
    case FXN_SETTLING: snprintf(out, n, "Bilinear (the window size is changing; MetalFX resumes when it holds)"); break;
    case FXN_REFUSED:  snprintf(out, n, "Bilinear (MetalFX refused %ux%u to %ux%u, see the log)", cw, ch, ow, oh); break;
    default:           snprintf(out, n, fx_mode() ? "MetalFX (no frame shown yet)" : "Bilinear (Upscaling is Off)"); break;
    }
}
