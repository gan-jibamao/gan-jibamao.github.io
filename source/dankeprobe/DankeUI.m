// DankeUI — 弹壳特攻队悬浮设置面板（ObjC）
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <pthread.h>
#include <unistd.h>
#import "mini_uikit.h"

#define CMD_PATH_FMT "%s/Documents/danke_cmd.txt"

static char g_home[256];

extern void *objc_msgSend(void *, const char *, ...);
extern void *sel_registerName(const char *);
extern void *objc_getClass(const char *);

static void V1i(void *o, const char *s, long a) {
    ((void (*)(void *, void *, long))objc_msgSend)(o, (void *)sel_registerName(s), a);
}
static void *ui_str(const char *utf8) {
    return ((void *(*)(void *, void *, void *))objc_msgSend)(
        ((void *(*)(void *, void *))objc_msgSend)(objc_getClass("NSString"), (void *)sel_registerName("alloc")),
        (void *)sel_registerName("initWithUTF8String:"), (void *)utf8);
}
static void *V1f(void *o, const char *s, float a) {
    return ((void *(*)(void *, void *, float))objc_msgSend)(o, (void *)sel_registerName(s), a);
}
static float M1fval(void *o, const char *s) {
    return ((float (*)(void *, void *))objc_msgSend)(o, (void *)sel_registerName(s));
}

static void ui_log(const char *fmt, ...) {
    char p[400];
    snprintf(p, sizeof p, "%s/Documents/danke_ui.txt", g_home);
    FILE *f = fopen(p, "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f); fclose(f);
}

// 合并写：把四条命令一起写进去，避免后写的覆盖先写的
static void send_cmd(const char *cmd);
static int  g_v_god = 1, g_v_max = 1, g_use_ap = 1;
static float g_v_ap = 50000.0f;
static double g_v_speed = 3.0, g_v_range = 50.0;

static void send_cmd_keep(int which, double v) {
    if (which == 1) g_v_god = (int)v;
    if (which == 2) g_v_max = (int)v;
    if (which == 3) g_v_speed = v;
    if (which == 4) g_v_range = v;
    if (which == 5) { g_v_ap = v; g_use_ap = 1; }
    char bat[256];
    snprintf(bat, sizeof bat, "god %d\nmax %d\nap %.0f\nmovespd %.2f\nrange %.0f",
             g_v_god, g_v_max, (double)g_v_ap, g_v_speed, g_v_range);
    send_cmd(bat);
}

static void send_cmd(const char *cmd) {
    char p[400];
    snprintf(p, sizeof p, CMD_PATH_FMT, g_home);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fputs(cmd, f);
    fclose(f);
}

@interface DankeUI : NSObject
+ (void)load;
- (void)onApSlider:(UISlider *)s;
+ (void)buildUI;
- (void)onTap:(id)sender;
- (void)onPan:(UIPanGestureRecognizer *)g;
- (void)onGodSwitch:(UISwitch *)s;
- (void)onMaxSwitch:(UISwitch *)s;
- (void)onSpeedSlider:(UISlider *)s;
- (void)onRangeSlider:(UISlider *)s;
- (void)onPresetSwitch:(UISwitch *)s;

@end

static DankeUI *g_ui = nil;
static UIView *g_ball = nil, *g_panel = nil;
static BOOL   g_open = NO;
static UILabel *g_apLbl = nil;
static UILabel *g_speedLbl = nil, *g_rangeLbl = nil;

static void *wait_thread(void *arg) {
    (void)arg;
    for (int i = 0; i < 240; i++) {
        usleep(500 * 1000);
        if (g_ui) return NULL;
        UIApplication *app = [UIApplication sharedApplication];
        if (!app) continue;
        UIWindow *w = [app keyWindow];
        if (!w) { id ws = [app windows]; if (ws && [(NSArray *)ws count] > 0) w = [(NSArray *)ws lastObject]; }
        if (w) {
            [DankeUI performSelectorOnMainThread:@selector(buildUI) withObject:nil waitUntilDone:NO];
            return NULL;
        }
    }
    return NULL;
}
static void ensure_ui(void) { if (!g_ui) g_ui = [[DankeUI alloc] init]; }

@implementation DankeUI

+ (void)load {
    const char *home = getenv("HOME");
    if (!home) home = "/var/mobile";
    strncpy(g_home, home, sizeof g_home - 1);
    ui_log("=== DankeUI +load pid=%d home=%s ===", (int)getpid(), g_home);

    pthread_t th;
    pthread_create(&th, NULL, wait_thread, NULL);
}

+ (void)buildUI {
    @autoreleasepool {
        ui_log("buildUI enter");

        ensure_ui();
        UIApplication *app = [UIApplication sharedApplication];
        UIWindow *win = nil;
        if (app) win = [app keyWindow];
        if (!win && app) {
            id ws = [app windows];
            if (ws && [(NSArray *)ws count] > 0) win = [(NSArray *)ws lastObject];
        }
        if (!win) { ui_log("no window"); return; }
        UIView *root = win;
        ui_log("window=%p", win);

        CGRect sb = [[UIScreen mainScreen] bounds];
        ui_log("screen %.0fx%.0f", sb.size.width, sb.size.height);

        // ---- 悬浮球 ----
        UIView *ball = [[UIView alloc] initWithFrame:CGRectMake(12, 160, 60, 60)];
        [ball setBackgroundColor:[UIColor colorWithRed:1.0 green:0.84 blue:0.2 alpha:0.9]];
        [ball setTag:1001];

        // 圆角
        CALayer *layer = [ball layer];
        if (layer) [layer setCornerRadius:30.0];

        UILabel *icon = [[UILabel alloc] initWithFrame:CGRectMake(0, 0, 60, 60)];
        [icon setText:@"🐔"];
        [icon setFont:[UIFont systemFontOfSize:28]];
        [icon setTextAlignment:1];
        [ball addSubview:icon];

        UITapGestureRecognizer *tap =
            [[UITapGestureRecognizer alloc] initWithTarget:g_ui action:@selector(onTap:)];
        UIPanGestureRecognizer *pan =
            [[UIPanGestureRecognizer alloc] initWithTarget:g_ui action:@selector(onPan:)];
        if (tap) [ball addGestureRecognizer:tap];
        if (pan) [ball addGestureRecognizer:pan];

        g_ball = ball;
        [root addSubview:ball];

        // ---- 面板 ----
        UIView *panel = [[UIView alloc] initWithFrame:CGRectMake(12, 228, 250, 352)];
        [panel setBackgroundColor:[UIColor colorWithRed:0.07 green:0.07 blue:0.10 alpha:0.95]];
        [panel setHidden:YES];
        CALayer *pl = [panel layer];
        if (pl) [pl setCornerRadius:12.0];
        [root addSubview:panel];

        // 标题
        UILabel *title = [[UILabel alloc] initWithFrame:CGRectMake(14, 8, 220, 26)];
        [title setText:@"弹壳助手 v0.53"];
        [title setTextColor:[UIColor colorWithRed:1.0 green:0.84 blue:0.2 alpha:1.0]];
        [title setFont:[UIFont boldSystemFontOfSize:16]];
        [panel addSubview:title];

        // 无敌开关
        UILabel *l1 = [[UILabel alloc] initWithFrame:CGRectMake(14, 46, 150, 26)];
        [l1 setText:@"无敌"];
        [l1 setTextColor:[UIColor whiteColor]];
        [l1 setFont:[UIFont systemFontOfSize:15]];
        [panel addSubview:l1];

        UISwitch *s1 = [[UISwitch alloc] initWithFrame:CGRectMake(170, 44, 60, 31)];
        [s1 setOn:YES];
        [s1 addTarget:g_ui action:@selector(onGodSwitch:) forControlEvents:4096];
        [panel addSubview:s1];

        // 攻击力滑块
        UILabel *l2 = [[UILabel alloc] initWithFrame:CGRectMake(14, 86, 220, 26)];
        [l2 setText:@"攻击力 50000"];
        [l2 setTextColor:[UIColor whiteColor]];
        [l2 setFont:[UIFont systemFontOfSize:15]];
        [panel addSubview:l2];
        g_apLbl = l2;

        UISlider *sa = [[UISlider alloc] initWithFrame:CGRectMake(14, 114, 220, 31)];
        V1f(sa, "setMinimumValue:", 1000.0f);
        V1f(sa, "setMaximumValue:", 50000000.0f);
        V1f(sa, "setContinuous:", 1.0f);
        V1f(sa, "setValue:", 50000.0f);
        V1i(sa, "setTag:", 5);
        [sa addTarget:g_ui action:@selector(onApSlider:) forControlEvents:4096];
        [panel addSubview:sa];

        // 移速滑块
        UILabel *l3 = [[UILabel alloc] initWithFrame:CGRectMake(14, 152, 150, 26)];
        [l3 setText:@"移速 x3.0"];
        [l3 setTextColor:[UIColor whiteColor]];
        [l3 setFont:[UIFont systemFontOfSize:15]];
        [panel addSubview:l3];
        g_speedLbl = l3;

        UISlider *sl1 = [[UISlider alloc] initWithFrame:CGRectMake(14, 180, 220, 31)];
        V1f(sl1, "setMinimumValue:", 1.0f);
        V1f(sl1, "setMaximumValue:", 10.0f);
        V1f(sl1, "setContinuous:", 1.0f);
        V1f(sl1, "setValue:", 3.0f);
        [sl1 addTarget:g_ui action:@selector(onSpeedSlider:) forControlEvents:4096];
        [panel addSubview:sl1];

        // 拾取滑块
        UILabel *l4 = [[UILabel alloc] initWithFrame:CGRectMake(14, 218, 150, 26)];
        [l4 setText:@"拾取 50m"];
        [l4 setTextColor:[UIColor whiteColor]];
        [l4 setFont:[UIFont systemFontOfSize:15]];
        [panel addSubview:l4];
        g_rangeLbl = l4;

        UISlider *sl2 = [[UISlider alloc] initWithFrame:CGRectMake(14, 246, 220, 31)];
        V1f(sl2, "setMinimumValue:", 5.0f);
        V1f(sl2, "setMaximumValue:", 200.0f);
        V1f(sl2, "setContinuous:", 1.0f);
        V1f(sl2, "setValue:", 50.0f);
        [sl2 addTarget:g_ui action:@selector(onRangeSlider:) forControlEvents:4096];
        [panel addSubview:sl2];

        // 满配开关（经验10x / 暴击100% / 暴伤+500% / 秒杀100% / CD-100% / 生命219000）
        UILabel *l5 = [[UILabel alloc] initWithFrame:CGRectMake(14, 288, 150, 26)];
        [l5 setText:@"满配"];
        [l5 setTextColor:[UIColor colorWithRed:0.4 green:1.0 blue:0.6 alpha:1.0]];
        [l5 setFont:[UIFont boldSystemFontOfSize:15]];
        [panel addSubview:l5];

        UILabel *l5s = [[UILabel alloc] initWithFrame:CGRectMake(74, 290, 96, 22)];
        [l5s setText:@"经验暴击秒杀"];
        [l5s setTextColor:[UIColor colorWithRed:0.6 green:0.6 blue:0.6 alpha:1.0]];
        [l5s setFont:[UIFont systemFontOfSize:11]];
        [panel addSubview:l5s];

        UISwitch *s2 = [[UISwitch alloc] initWithFrame:CGRectMake(170, 286, 60, 31)];
        [s2 setOn:YES];
        [s2 addTarget:g_ui action:@selector(onPresetSwitch:) forControlEvents:4096];
        [panel addSubview:s2];

        
        g_panel = panel;
        g_open = NO;
        ui_log("UI built ball=%p panel=%p", ball, panel);
    }
}

- (void)onTap:(id)sender {
    g_open = !g_open;
    [g_panel setHidden:(g_open ? NO : YES)];
    ui_log("tap open=%d", (int)g_open);
}

- (void)onPan:(UIPanGestureRecognizer *)g {
    UIView *v = g_ball;
    if (!v || !g) return;
    CGPoint t = [g translationInView:v];
    CGRect f = [v frame];
    f.origin.x += t.x;
    f.origin.y += t.y;
    [v setFrame:f];
    [g setTranslation:CGPointZero inView:v];
    // 面板跟随
    CGRect pf = [g_panel frame];
    pf.origin.x = f.origin.x;
    pf.origin.y = f.origin.y + 68;
    [g_panel setFrame:pf];
}

- (void)onGodSwitch:(UISwitch *)s {
    send_cmd_keep(1, [s isOn] ? 1 : 0);
    ui_log("god -> %d", (int)[s isOn]);
}

- (void)onMaxSwitch:(UISwitch *)s {
    send_cmd_keep(2, [s isOn] ? 1 : 0);
    ui_log("max -> %d", (int)[s isOn]);
}

- (void)onApSlider:(UISlider *)s {
    float v = M1fval(s, "value");
    send_cmd_keep(5, v);
    char buf[64];
    snprintf(buf, sizeof buf, "攻击力 %.0f", (double)v);
    [g_apLbl setText:ui_str(buf)];
    ui_log("ap -> %.0f", (double)v);
}

- (void)onSpeedSlider:(UISlider *)s {
    float v = M1fval(s, "value");
    send_cmd_keep(3, v);
    char buf[64];
    snprintf(buf, sizeof buf, "移速 x%.1f", v);
    [g_speedLbl setText:[NSString stringWithUTF8String:buf]];
    ui_log("speed -> %.2f", v);
}

- (void)onRangeSlider:(UISlider *)s {
    float v = M1fval(s, "value");
    send_cmd_keep(4, v);
    char buf[64];
    snprintf(buf, sizeof buf, "拾取 %.0fm", v);
    [g_rangeLbl setText:[NSString stringWithUTF8String:buf]];
    ui_log("range -> %.0f", v);
}

- (void)onPresetSwitch:(UISwitch *)s {
    send_cmd([s isOn] ? "preset 1" : "preset 0");
    ui_log("preset -> %d", (int)[s isOn]);
}

@end
