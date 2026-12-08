// Graphics menu for the Mac window (the graphics-menu overlay; process and re-apply notes: its README.md). Included by front_mac.m before front_run.
// A menu in the menu bar of every game, since front_mac.m is the one front end of all of them: Upscaling (Off = the bilinear scale, MetalFX Spatial), a status line saying what the present step does right now
// and why, and a Performance HUD switch. Both choices are saved per game (NSUserDefaults, keys nxnative.upscale.<title ID> / nxnative.hud.<title ID>);
// DM_PRESENT_UPSCALE=metalfx|off (the environment or an env.txt) wins over the saved upscaling choice, DM_METAL_HUD=1 turns the HUD on whatever was saved. The HUD size (Small / Medium / Large, saved per game as nxnative.hudsize.<title ID>) is its MTL_HUD_SCALE.
// The scaling itself is nxnative's own (fx_encode in nvn_mtl.m); present_fx_bridge.inc there switches it and reports what it did.
// Performance HUD: Apple's Metal HUD. Metal reads MTL_HUD_ENABLED when the process makes its first device, so it is armed before main for every game, and the layer's developerHUDProperties
// then shows and hides it at run time: {mode: default} shows it, {mode: disabled} hides it (measured on macOS 27: the HUD followed a timed default / disabled / default / disabled sequence).
// Diagnostic: DM_GFX_MENU_SCRIPT="upscale=1@10,hud=1@15" runs those menu actions that many seconds after the menu is up (for tests that cannot click).
int mtl_fx_get_mode(void); void mtl_fx_set_mode(int m); int mtl_fx_available(void); void mtl_fx_status(char *out, size_t n);   // present_fx_bridge.inc, in nvn_mtl.m

static NSString *fx_key(NSString *what) { return [NSString stringWithFormat:@"nxnative.%@.%s", what, DM_GAME_ID]; }
static int g_fx_hud_want;   // main thread: whether the HUD is asked for (the menu's checkmark)
static int g_fx_hud_size;   // main thread: 0 small, 1 medium, 2 large; MTL_HUD_SCALE is the HUD's width as a fraction of the drawable's (Apple's default is 0.2, at least 300 px wide)
static const char *const kHudScale[3] = {"0.06", "0.10", "0.20"};
static int fx_hud_saved_size(void) { id v = [NSUserDefaults.standardUserDefaults objectForKey:fx_key(@"hudsize")]; int n = v ? [v intValue] : 1; return n < 0 || n > 2 ? 1 : n; }   // medium unless chosen
__attribute__((constructor)) static void fx_hud_arm(void) {   // armed but hidden until the layer says otherwise (dm_graphics_menu_install)
    setenv("MTL_HUD_ENABLED", "1", 0);
    setenv("MTL_HUD_HIDE_METALFX_METRICS", "1", 0);   // as nxnative's own DM_METAL_HUD does (front.h): spatial scaling has no temporal exposure and those HUD rows flicker
    @autoreleasepool { setenv("MTL_HUD_SCALE", kHudScale[fx_hud_saved_size()], 0); }   // the saved size for this game; an explicit MTL_HUD_SCALE in the environment wins
}

@interface DmGraphicsMenu : NSObject <NSMenuDelegate>
@property (strong) NSMenuItem *offItem, *fxItem, *statusItem, *hudItem;
@property (strong) NSArray<NSMenuItem *> *sizeItems;
- (void)applyUpscaling:(int)m;
- (void)showHUD:(int)on;
- (void)applyHUD:(int)on;
- (void)applyHUDSize:(int)n;
@end
@implementation DmGraphicsMenu
- (void)applyUpscaling:(int)m {
    mtl_fx_set_mode(m);
    [NSUserDefaults.standardUserDefaults setInteger:mtl_fx_get_mode() forKey:fx_key(@"upscale")];
}
- (void)showHUD:(int)on {   // shows or hides it without saving (the start-up path, where DM_METAL_HUD must not become the saved choice)
    g_fx_hud_want = on ? 1 : 0;
    // always an explicit mode: nil is not a reliable way to hide it. Apple documents the HUD's environment variables as accepted in this dictionary too, so the size goes in as MTL_HUD_SCALE
    g_layer.developerHUDProperties = @{@"mode": on ? @"default" : @"disabled", @"MTL_HUD_SCALE": @(kHudScale[g_fx_hud_size])};
}
- (void)applyHUDSize:(int)n {   // the menu: a new size, saved for this game and applied the next time it starts (the running HUD keeps its size; Apple's own panel, a triple-click on the HUD, resizes it live)
    g_fx_hud_size = n < 0 || n > 2 ? 1 : n;
    [NSUserDefaults.standardUserDefaults setInteger:g_fx_hud_size forKey:fx_key(@"hudsize")];
    setenv("MTL_HUD_SCALE", kHudScale[g_fx_hud_size], 1);
    [self showHUD:g_fx_hud_want];   // measured on macOS 27: neither this nor hiding and re-showing resizes a HUD that is already up; the size is read when the process starts
    LOG("front end: Metal performance HUD size %s (MTL_HUD_SCALE %s)", g_fx_hud_size == 0 ? "small" : g_fx_hud_size == 1 ? "medium" : "large", kHudScale[g_fx_hud_size]);
}
- (void)chooseHUDSize:(NSMenuItem *)i { [self applyHUDSize:(int)i.tag]; }
- (void)applyHUD:(int)on {   // the menu: show or hide it and save the choice for this game
    [self showHUD:on];
    [NSUserDefaults.standardUserDefaults setBool:on != 0 forKey:fx_key(@"hud")];
    LOG("front end: Metal performance HUD %s (Graphics menu)", on ? "on" : "off");
}
- (void)chooseUpscaling:(NSMenuItem *)i { [self applyUpscaling:(int)i.tag]; }
- (void)toggleHUD:(NSMenuItem *)i { (void)i; [self applyHUD:!g_fx_hud_want]; }
- (void)menuNeedsUpdate:(NSMenu *)menu {   // each time the menu opens: current choice, the live status, the HUD state
    (void)menu;
    int m = mtl_fx_get_mode(), ok = mtl_fx_available();
    self.offItem.state = m == 0 ? NSControlStateValueOn : NSControlStateValueOff;
    self.fxItem.state = m == 1 ? NSControlStateValueOn : NSControlStateValueOff;
    self.fxItem.title = ok ? @"MetalFX Spatial" : @"MetalFX Spatial (not available on this Mac)";
    char s[200]; mtl_fx_status(s, sizeof s);
    self.statusItem.title = [NSString stringWithFormat:@"Now: %s", s];
    self.hudItem.state = g_fx_hud_want ? NSControlStateValueOn : NSControlStateValueOff;
    for (NSMenuItem *it in self.sizeItems) it.state = it.tag == g_fx_hud_size ? NSControlStateValueOn : NSControlStateValueOff;
}
- (BOOL)validateMenuItem:(NSMenuItem *)i { return i == self.fxItem ? mtl_fx_available() != 0 : YES; }
@end

// Called by front_run once the window exists (g_layer is made), with the menu bar it is about to install: adds the Graphics menu after the app menu
static void dm_graphics_menu_install(NSMenu *bar) {
    static DmGraphicsMenu *h; h = [DmGraphicsMenu new];
    NSUserDefaults *u = NSUserDefaults.standardUserDefaults;
    if (!getenv("DM_PRESENT_UPSCALE") && [u integerForKey:fx_key(@"upscale")] == 1) mtl_fx_set_mode(1);   // the saved choice; DM_PRESENT_UPSCALE, read by nxnative itself, wins; untouched games stay off
    g_fx_hud_size = fx_hud_saved_size();
    const char *dh = getenv("DM_METAL_HUD");
    [h showHUD:(dh && atoi(dh)) || [u boolForKey:fx_key(@"hud")]];   // the saved choice, or DM_METAL_HUD; also hides a HUD that arming alone would show

    NSMenu *m = [[NSMenu alloc] initWithTitle:@"Graphics"]; m.delegate = h;
    NSMenuItem *head = [NSMenuItem new]; head.title = @"Upscaling"; head.enabled = NO; [m addItem:head];
    h.offItem = [m addItemWithTitle:@"Off (bilinear)" action:@selector(chooseUpscaling:) keyEquivalent:@""]; h.offItem.tag = 0; h.offItem.target = h; h.offItem.indentationLevel = 1;
    h.fxItem = [m addItemWithTitle:@"MetalFX Spatial" action:@selector(chooseUpscaling:) keyEquivalent:@""]; h.fxItem.tag = 1; h.fxItem.target = h; h.fxItem.indentationLevel = 1;
    h.statusItem = [m addItemWithTitle:@"Now: -" action:nil keyEquivalent:@""]; h.statusItem.enabled = NO; h.statusItem.indentationLevel = 1;
    [m addItem:NSMenuItem.separatorItem];
    h.hudItem = [m addItemWithTitle:@"Performance HUD" action:@selector(toggleHUD:) keyEquivalent:@""]; h.hudItem.target = h;
    NSMenuItem *szh = [NSMenuItem new]; szh.title = @"HUD size (from the next start)"; szh.enabled = NO; szh.indentationLevel = 1; [m addItem:szh];
    NSMutableArray *sz = [NSMutableArray array];
    for (int n = 0; n < 3; n++) {
        NSMenuItem *it = [m addItemWithTitle:@[@"Small", @"Medium", @"Large"][n] action:@selector(chooseHUDSize:) keyEquivalent:@""]; it.tag = n; it.target = h; it.indentationLevel = 2; [sz addObject:it]; }
    h.sizeItems = sz;
    NSMenuItem *top = [NSMenuItem new]; top.submenu = m;
    [bar insertItem:top atIndex:MIN(1, (NSInteger)bar.numberOfItems)];
    [h menuNeedsUpdate:m];

    const char *sc = getenv("DM_GFX_MENU_SCRIPT");   // "upscale=1@10,hud=1@15"
    for (NSString *p in sc ? [@(sc) componentsSeparatedByString:@","] : @[]) {
        NSRange at = [p rangeOfString:@"@"], eq = [p rangeOfString:@"="];
        if (at.location == NSNotFound || eq.location == NSNotFound || eq.location > at.location) continue;
        NSString *what = [p substringToIndex:eq.location];
        int val = [[p substringWithRange:NSMakeRange(eq.location + 1, at.location - eq.location - 1)] intValue];
        double t = [[p substringFromIndex:at.location + 1] doubleValue];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(t * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            LOG("front end: Graphics menu script: %s", p.UTF8String);
            if ([what isEqualToString:@"upscale"]) [h applyUpscaling:val]; else if ([what isEqualToString:@"hud"]) [h applyHUD:val]; else if ([what isEqualToString:@"hudsize"]) [h applyHUDSize:val]; });
    }
}
