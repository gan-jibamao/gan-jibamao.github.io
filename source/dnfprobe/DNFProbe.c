// DNFProbe.c v1.6 — 地下城与勇士:起源 il2cpp 热控台(完整重写)
// 输入 Documents/dnfhack.txt -> 输出 Documents/dnfhack.out
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <dlfcn.h>

#define RTLD_DEF ((void *)-2)

typedef void Il2CppDomain;
typedef void Il2CppImage;
typedef void Il2CppClass;
typedef void Il2CppAssembly;
typedef void MethodInfo;
typedef void FieldInfo;

static void *(*p_domain_get)(void);
static const Il2CppAssembly **(*p_domain_get_assemblies)(const Il2CppDomain *, size_t *);
static Il2CppImage *(*p_assembly_get_image)(const Il2CppAssembly *);
static int (*p_image_get_class_count)(Il2CppImage *);
static Il2CppClass *(*p_image_get_class)(Il2CppImage *, int);
static const char *(*p_class_get_name)(Il2CppClass *);
static int (*p_thread_attach)(Il2CppDomain *);
static FieldInfo *(*p_class_get_field_from_name)(Il2CppClass *, const char *);
static FieldInfo *(*p_class_get_fields)(Il2CppClass *, void **);
static const char *(*p_field_get_name)(FieldInfo *);
static size_t (*p_field_get_offset)(FieldInfo *);
static void (*p_field_static_get_value)(FieldInfo *, void *);
static const MethodInfo *(*p_class_get_methods)(Il2CppClass *, void **);
static const char *(*p_method_get_name)(const MethodInfo *);
static int (*p_method_get_param_count)(const MethodInfo *);
static const MethodInfo *(*p_class_get_method_from_name)(Il2CppClass *, const char *, int);
static void *(*p_runtime_invoke)(const MethodInfo *, void *, void **, void **);
typedef void (*MSHookFn)(void *, void *, void **);
static MSHookFn MSHookFunction;

static void *g_unity_h = NULL;
static FILE *g_log = NULL;
static pthread_mutex_t g_lk = PTHREAD_MUTEX_INITIALIZER;
static size_t g_nasm = 0;
static const Il2CppAssembly **g_asms = NULL;
static void *g_sing_items = NULL;
static int g_sing_n = 0;
static char g_in[600], g_out[600];

static const char *home_dir(void) {
    const char *h = getenv("HOME");
    return (h && *h) ? h : "/var/mobile";
}

static void lg(const char *fmt, ...) {
    pthread_mutex_lock(&g_lk);
    if (!g_log) {
        char path[620];
        snprintf(path, sizeof path, "%s.dnfprobe.log", g_out);
        g_log = fopen(path, "a");
    }
    if (g_log) {
        va_list ap; va_start(ap, fmt);
        vfprintf(g_log, fmt, ap);
        va_end(ap);
        fputc('\n', g_log);
        fflush(g_log);
    }
    pthread_mutex_unlock(&g_lk);
}

static void out(const char *fmt, ...) {
    pthread_mutex_lock(&g_lk);
    FILE *f = fopen(g_out, "a");
    if (f) {
        va_list ap; va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
        fputc('\n', f);
        fclose(f);
    }
    pthread_mutex_unlock(&g_lk);
}

extern uint32_t _dyld_image_count(void);
extern const char *_dyld_get_image_name(uint32_t);
extern const void *_dyld_get_image_header(uint32_t);

static void *unity_handle(void) {
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) {
            void *h = dlopen(nm, RTLD_NOW | RTLD_GLOBAL);
            if (h) return h;
        }
    }
    return NULL;
}

#define R(f, n) do { \
    *(void **)&f = g_unity_h ? dlsym(g_unity_h, n) : NULL; \
    if (!f) *(void **)&f = dlsym(RTLD_DEF, n); \
} while (0)

static int resolve_all(void) {
    g_unity_h = unity_handle();
    R(p_domain_get, "il2cpp_domain_get");
    R(p_domain_get_assemblies, "il2cpp_domain_get_assemblies");
    R(p_assembly_get_image, "il2cpp_assembly_get_image");
    R(p_image_get_class_count, "il2cpp_image_get_class_count");
    R(p_image_get_class, "il2cpp_image_get_class");
    R(p_class_get_name, "il2cpp_class_get_name");
    R(p_thread_attach, "il2cpp_thread_attach");
    R(p_class_get_field_from_name, "il2cpp_class_get_field_from_name");
    R(p_class_get_fields, "il2cpp_class_get_fields");
    R(p_field_get_name, "il2cpp_field_get_name");
    R(p_field_get_offset, "il2cpp_field_get_offset");
    R(p_field_static_get_value, "il2cpp_field_static_get_value");
    R(p_class_get_methods, "il2cpp_class_get_methods");
    R(p_method_get_name, "il2cpp_method_get_name");
    R(p_method_get_param_count, "il2cpp_method_get_param_count");
    R(p_class_get_method_from_name, "il2cpp_class_get_method_from_name");
    R(p_runtime_invoke, "il2cpp_runtime_invoke");
    R(MSHookFunction, "MSHookFunction");
    return p_domain_get && p_domain_get_assemblies && p_class_get_field_from_name && p_runtime_invoke;
}

static Il2CppClass *find_class(const char *cname) {
    for (size_t i = 0; i < g_nasm && i < 500; i++) {
        Il2CppImage *img = p_assembly_get_image(g_asms[i]);
        if (!img) continue;
        int cc = p_image_get_class_count(img);
        for (int j = 0; j < cc; j++) {
            Il2CppClass *k = p_image_get_class(img, j);
            if (!k) continue;
            const char *kn = p_class_get_name(k);
            if (kn && strcmp(kn, cname) == 0) return k;
        }
    }
    return NULL;
}

static void load_singletons(void) {
    Il2CppClass *ks = find_class("SingletonData");
    if (!ks) return;
    FieldInfo *f = p_class_get_field_from_name(ks, "agdffccbcbfgfcd");
    if (!f) return;
    void *list = NULL;
    p_field_static_get_value(f, &list);
    if (!list) return;
    void *items = *(void **)((char *)list + 0x10);
    int n = *(int *)((char *)list + 0x18);
    if (items && n > 0 && n < 2000) { g_sing_items = items; g_sing_n = n; }
}

static void *find_singleton(const char *name) {
    if (!g_sing_items) return NULL;
    for (int i = 0; i < g_sing_n && i < 1000; i++) {
        void *o = *(void **)((char *)g_sing_items + 0x20 + 8 * i);
        if (!o) continue;
        Il2CppClass *k = *(Il2CppClass **)o;
        const char *kn = p_class_get_name(k);
        if (kn && strcmp(kn, name) == 0) return o;
    }
    return NULL;
}

/* ===== 角色收集 ===== */
static void *g_role[400];
static int g_role_team[400];
static int g_role_n = 0;
static pthread_mutex_t g_rl = PTHREAD_MUTEX_INITIALIZER;
static volatile long g_team_calls = 0;
static int (*orig_dnfteam)(void *);
static void *(*p_getcharbase)(void *);
static void *g_my_char = NULL;
static volatile void *g_last_char = NULL;

static void note_role2(void *self, int team) {
    if (!self) return;
    g_team_calls++;
    pthread_mutex_lock(&g_rl);
    for (int i = 0; i < g_role_n; i++) {
        if (g_role[i] == self) { g_role_team[i] = team; pthread_mutex_unlock(&g_rl); return; }
    }
    if (team == 0) g_last_char = self;
    if (g_role_n < 380) {
        g_role[g_role_n] = self;
        g_role_team[g_role_n] = team;
        out("ROLE[%d] %p team=%d", g_role_n, self, team);
        g_role_n++;
    }
    pthread_mutex_unlock(&g_rl);
}

static volatile float g_ts_keep = 0.0f;
static long g_ts_next_team = 5000;

static int my_dnfteam(void *self) {
    int r = orig_dnfteam ? orig_dnfteam(self) : 0;
    note_role2(self, r);
    return r;
}

/* ===== 受击 hook ===== */
static void *g_hit[300];
static float g_hit_dmg[300];
static int g_hit_me[300];
static int g_hit_n = 0;
static pthread_mutex_t g_hl = PTHREAD_MUTEX_INITIALIZER;
static volatile long g_hit_calls = 0;
static volatile float g_dmg_mul = 0.0f;
static volatile int g_god = 0;
static volatile float g_nocd = 0.0f;
static volatile int g_auto_h26 = 0;
static volatile int g_kill = 0;
static volatile long g_kill_writes = 0;
static volatile long g_lk_ticks = 0;
static void (*orig_hpdamage)(void *, float, void *);

static void note_hit(void *self, float dmg, void *src, int me) {
    if (!self) return;
    g_hit_calls++;
    pthread_mutex_lock(&g_hl);
    for (int i = 0; i < g_hit_n; i++) {
        if (g_hit[i] == self) { g_hit_dmg[i] = dmg; g_hit_me[i] = me; pthread_mutex_unlock(&g_hl); return; }
    }
    if (g_hit_n < 280) {
        g_hit[g_hit_n] = self;
        g_hit_dmg[g_hit_n] = dmg;
        g_hit_me[g_hit_n] = me;
        out("HIT[%d] app=%p dmg=%.1f me=%d src=%p", g_hit_n, self, dmg, me, src);
        g_hit_n++;
    }
    pthread_mutex_unlock(&g_hl);
}

static void my_hpdamage(void *self, float dmg, void *src) {
    void *c = p_getcharbase ? p_getcharbase(self) : NULL;
    int me = (g_my_char && c && c == g_my_char);
    float d = dmg;
    if (me && g_god) d = 0.0f;
    else if (!me && g_dmg_mul > 1.01f && d > 0) d *= g_dmg_mul;
    note_hit(self, dmg, src, me);
    if (orig_hpdamage) orig_hpdamage(self, d, src);
}

/* ===== BarrierGauge SetHp hook ===== */
static void (*orig_sethp)(void *, float, void *);
static void *g_shp_app[200];
static void *g_shp_char[200];
static float g_shp_hp[200];
static int g_shp_n = 0;
static volatile long g_shp_calls = 0;
static pthread_mutex_t g_shl = PTHREAD_MUTEX_INITIALIZER;

static void note_sethp(void *self, void *chr, float hp) {
    g_shp_calls++;
    pthread_mutex_lock(&g_shl);
    for (int i = 0; i < g_shp_n; i++) {
        if (g_shp_app[i] == self) { g_shp_hp[i] = hp; g_shp_char[i] = chr; pthread_mutex_unlock(&g_shl); return; }
    }
    if (g_shp_n < 180) {
        g_shp_app[g_shp_n] = self;
        g_shp_char[g_shp_n] = chr;
        g_shp_hp[g_shp_n] = hp;
        out("SHP[%d] app=%p char=%p hp=%.1f me=%d", g_shp_n, self, chr, hp,
            (g_my_char && chr == g_my_char));
        g_shp_n++;
    }
    pthread_mutex_unlock(&g_shl);
}

static void my_sethp(void *self, float hp, void *src) {
    void *c = p_getcharbase ? p_getcharbase(self) : NULL;
    int me = (g_my_char && c && c == g_my_char);
    note_sethp(self, c, hp);
    float h = hp;
    if (me && g_god) h = 999999.0f;
    if (orig_sethp) orig_sethp(self, h, src);
}

/* ===== get_Hp hook (收集玩家 appendage) ===== */
static float (*orig_gethp)(void *);
static int g_gethp_n = 0;
static volatile long g_gethp_calls = 0;

static float my_gethp(void *self) {
    float v = orig_gethp ? orig_gethp(self) : 0.0f;
    g_gethp_calls++;
    if (!g_my_char && p_getcharbase && g_gethp_n < 200) {
        g_gethp_n++;
        void *c = p_getcharbase(self);
        if (c) { g_my_char = c; out("MYCHAR %p (app=%p hp=%.1f)", c, self, v); }
    }
    return v;
}

/* ===== 命令 ===== */
static void cmd_dump(const char *cls) {
    Il2CppClass *k = find_class(cls);
    if (!k) { out("dump %s: NOT FOUND", cls); return; }
    out("CLASS %s ptr=%p", cls, k);
    void *it = NULL;
    FieldInfo *f;
    int n = 0;
    while ((f = p_class_get_fields(k, &it))) {
        out("  F +0x%zx %s", p_field_get_offset(f), p_field_get_name(f) ? p_field_get_name(f) : "?");
        if (++n >= 400) break;
    }
    it = NULL;
    const MethodInfo *m;
    n = 0;
    while ((m = p_class_get_methods(k, &it))) {
        out("  M %s p=%d", p_method_get_name(m) ? p_method_get_name(m) : "?", p_method_get_param_count(m));
        if (++n >= 200) break;
    }
}

static void cmd_inv(const char *cls, const char *meth, const char *val) {
    Il2CppClass *k = find_class(cls);
    void *inst = find_singleton(cls);
    if (!k) { out("inv %s: class not found", cls); return; }
    const MethodInfo *m = p_class_get_method_from_name(k, meth, val ? 1 : 0);
    if (!m) { out("inv %s.%s: method not found", cls, meth); return; }
    void *exc = NULL, *r = NULL;
    if (val) {
        float fv;
        if (sscanf(val, "%f", &fv) == 1) {
            void *params[1] = { &fv };
            r = p_runtime_invoke(m, inst, params, &exc);
        } else { out("inv: bad arg"); return; }
    } else {
        r = p_runtime_invoke(m, inst, NULL, &exc);
    }
    out("inv %s.%s(%s) -> %p exc=%p", cls, meth, val ? val : "", r, exc);
}

static void cmd_rd(const char *idx, const char *off) {
    int i = atoi(idx);
    unsigned long o = strtoul(off, NULL, 16);
    if (i < 0 || i >= g_role_n) { out("rd: bad idx %d (n=%d)", i, g_role_n); return; }
    void *p = (char *)g_role[i] + o;
    out("rd R[%d] %p +0x%lx = i64:%lld f32:%.2f i32:%d", i, g_role[i], o,
        *(long long *)p, *(float *)p, *(int *)p);
}

static void cmd_wb(const char *idx, const char *off, const char *type, const char *val) {
    int i = atoi(idx);
    unsigned long o = strtoul(off, NULL, 16);
    if (i < 0 || i >= g_role_n) { out("wb: bad idx"); return; }
    void *p = (char *)g_role[i] + o;
    if (!strcmp(type, "i64")) {
        *(long long *)p = atoll(val);
        out("wb R[%d] +0x%lx i64=%lld", i, o, *(long long *)p);
    } else if (!strcmp(type, "i32")) {
        *(int *)p = atoi(val);
        out("wb R[%d] +0x%lx i32=%d", i, o, *(int *)p);
    } else if (!strcmp(type, "f32")) {
        *(float *)p = (float)atof(val);
        out("wb R[%d] +0x%lx f32=%.3f", i, o, *(float *)p);
    } else {
        out("wb: type must i64/i32/f32");
    }
}

static void cmd_scan(const char *idx, const char *val) {
    int i = atoi(idx);
    if (i < 0 || i >= g_role_n) { out("scan: bad idx (n=%d)", g_role_n); return; }
    double dv = atof(val);
    long long lv = atoll(val);
    void *base = g_role[i];
    int hits = 0;
    for (unsigned long o = 0; o < 0x10000; o += 4) {
        long long x = *(long long *)((char *)base + o);
        int xi = *(int *)((char *)base + o);
        float xf = *(float *)((char *)base + o);
        int i64hit = ((o & 7) == 0 && x == lv);
        int i32hit = (xi == (int)lv);
        int f32hit = (xf > dv - 0.01 && xf < dv + 0.01);
        if (i64hit || i32hit || f32hit) {
            out("scan R[%d] +0x%lx i64:%lld i32:%d f32:%.2f%s%s%s", i, o, x, xi, xf,
                i64hit ? " [i64]" : "", i32hit ? " [i32]" : "", f32hit ? " [f32]" : "");
            if (++hits >= 60) { out("scan: cap 60"); return; }
        }
    }
    out("scan done hits=%d", hits);
}

static void cmd_rc(const char *idx) {
    int i = atoi(idx);
    if (i < 0 || i >= g_role_n) { out("rc: bad idx n=%d", g_role_n); return; }
    void *k = *(void **)g_role[i];
    out("rc R[%d] %p klass=%s", i, g_role[i], p_class_get_name(k) ? p_class_get_name(k) : "?");
}

static void cmd_allrc(void) {
    for (int i = 0; i < g_role_n && i < 60; i++) {
        void *k = *(void **)g_role[i];
        out("rc R[%d] %p klass=%s team=%d", i, g_role[i], p_class_get_name(k) ? p_class_get_name(k) : "?", g_role_team[i]);
    }
}

/* ---- town move speed (h22) ---- */
static float (*orig_tmsr)(void*) = 0;
static volatile float g_town_speed = 0.0f;
static volatile long g_tmsr_calls = 0;

static float my_tmsr(void* self) {
    g_tmsr_calls++;
    float r = orig_tmsr ? orig_tmsr(self) : 1.0f;
    if (g_town_speed > 0.01f) return g_town_speed;
    return r;
}

static void hook_h22(void) {
    if (orig_tmsr) { out("h22: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h22: no base"); return; }
    void *fn = (char*)base + 0x63FA85C;
    MSHookFunction(fn, (void*)my_tmsr, (void**)&orig_tmsr);
    out("h22: townRate orig=%p fn=%p", orig_tmsr, fn);
}

/* ---- h23: ActiveStaticInfo.get_MoveSpeedRate (auto-prop @0x63F79EC) ---- */
static float (*orig_msr2)(void*) = 0;
static volatile long g_msr2_calls = 0;
static float my_msr2(void* self) {
    g_msr2_calls++;
    float r = orig_msr2 ? orig_msr2(self) : 1.0f;
    if (g_town_speed > 0.01f) return g_town_speed;
    return r;
}
static void hook_h23(void) {
    if (orig_msr2) { out("h23: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h23: no base"); return; }
    void *fn = (char*)base + 0x63F79EC;
    MSHookFunction(fn, (void*)my_msr2, (void**)&orig_msr2);
    out("h23: autoProp orig=%p fn=%p", orig_msr2, fn);
}

/* ---- h24: force TimeScale on every SetTimeScale call ---- */
static void (*orig_setts)(void*, float) = 0;
static void my_setts(void* self, float v) {
    if (g_ts_keep > 0.01f && v > 0.01f && v < g_ts_keep - 0.01f) v = g_ts_keep;
    if (orig_setts) orig_setts(self, v);
}
static void hook_h24(void) {
    if (orig_setts) { out("h24: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h24: no base"); return; }
    void *fn = (char*)base + 0x7DD4E30;
    MSHookFunction(fn, (void*)my_setts, (void**)&orig_setts);
    out("h24: setts orig=%p fn=%p", orig_setts, fn);
}

/* ---- TimeScale keeper ---- */
static void *g_ubase = NULL;
static void *unity_base2(void) {
    if (g_ubase) return g_ubase;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { g_ubase = (void*)_dyld_get_image_header(i); break; }
    }
    return g_ubase;
}
static void *tskeeper(void *arg) {
    (void)arg;
    for (;;) {
        float v = g_ts_keep;
        if (v > 0.01f) {
            void *ts = find_singleton("TimeScaleManager");
            if (ts) {
                float cur = *(float *)((char *)ts + 0x24);
                if (cur < v - 0.01f || cur > v + 0.01f) {
                    *(float *)((char *)ts + 0x24) = v;
                }
            }
        }
        usleep(1000000);
    }
    return NULL;
}

/* ---- h25: CNSwordman.getImmuneType ---- */
static int (*orig_immune)(void*, int*, void*) = 0;
static volatile long g_immune_calls = 0;
static int my_immune(void* self, int* skill, void* col) {
    g_immune_calls++;
    int r = orig_immune ? orig_immune(self, skill, col) : 0;
    if (g_god) return 2;
    return r;
}
static void hook_h25(void) {
    if (orig_immune) { out("h25: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h25: no base"); return; }
    void *fn = (char*)base + 0x6A9327C;
    MSHookFunction(fn, (void*)my_immune, (void**)&orig_immune);
    out("h25: immune orig=%p fn=%p", orig_immune, fn);
}

/* ---- h26: Skill.GetSkillScriptCoolTime, h27: GetSkillScriptConsumeMP ---- */
static int (*orig_cd2)(void*, int) = 0;
static volatile long g_cd2_calls = 0;
static int my_cd2(void* self, int idx) {
    g_cd2_calls++;
    int r = orig_cd2 ? orig_cd2(self, idx) : 0;
    if (g_nocd > 0.5f) return 0;
    return r;
}
static void hook_h26(void) {
    if (orig_cd2) { out("h26: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h26: no base"); return; }
    MSHookFunction((char*)base + 0x6E78704, (void*)my_cd2, (void**)&orig_cd2);
    out("h26: scriptCD orig=%p", orig_cd2);
}
static float (*orig_mpc)(void*, int) = 0;
static volatile long g_mpc_calls = 0;
static float my_mpc(void* self, int idx) {
    g_mpc_calls++;
    float r = orig_mpc ? orig_mpc(self, idx) : 0.0f;
    if (g_nocd > 0.5f) return 0.0f;
    return r;
}
static void hook_h27(void) {
    if (orig_mpc) { out("h27: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h27: no base"); return; }
    MSHookFunction((char*)base + 0x6E78788, (void*)my_mpc, (void**)&orig_mpc);
    out("h27: scriptMP orig=%p", orig_mpc);
}

/* ---- h28: Skill.getCastTime -> cast speed multiplier ---- */
static volatile float g_cast_mul = 1.0f;
static float (*orig_cast)(void*, int, int) = 0;
static volatile long g_cast_calls = 0;
static float my_cast(void* self, int idx, int flag) {
    g_cast_calls++;
    float r = orig_cast ? orig_cast(self, idx, flag) : 0.0f;
    if (g_cast_mul > 0.01f && g_cast_mul < 0.99f) return r * g_cast_mul;
    return r;
}
static void hook_h28(void) {
    if (orig_cast) { out("h28: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h28: no base"); return; }
    MSHookFunction((char*)base + 0x6E92A90, (void*)my_cast, (void**)&orig_cast);
    out("h28: castTime orig=%p", orig_cast);
}

/* ---- h29: DreamMaze SyncHp -> force 0 ---- */
static void (*orig_synchp)(void*, int) = 0;
static volatile long g_synchp_calls = 0;
static void my_synchp(void* self, int hp) {
    g_synchp_calls++;
    if (g_kill) hp = 0;
    if (orig_synchp) orig_synchp(self, hp);
}
static void hook_h29(void) {
    if (orig_synchp) { out("h29: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h29: no base"); return; }
    MSHookFunction((char*)base + 0x58BFD84, (void*)my_synchp, (void**)&orig_synchp);
    out("h29: mazeSyncHp orig=%p", orig_synchp);
}

/* ---- h30: DreamMaze AddDamage -> force target HP 0 ---- */
static void (*orig_adddmg)(void*, void*, void*, int) = 0;
static volatile long g_adddmg_calls = 0;
static void my_adddmg(void* self, void* attacker, void* target, int type) {
    g_adddmg_calls++;
    if (orig_adddmg) orig_adddmg(self, attacker, target, type);
    if (g_kill && target) {
        void *k = *(void **)target;
        if (k) {
            float *hp = (float *)((char *)target + 0xb84);
            *hp = 0.0f;
        }
    }
}
static void hook_h30(void) {
    if (orig_adddmg) { out("h30: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h30: no base"); return; }
    MSHookFunction((char*)base + 0x58BF7BC, (void*)my_adddmg, (void**)&orig_adddmg);
    out("h30: mazeAddDmg orig=%p", orig_adddmg);
}

/* ---- h31/h32: CNSkillAppendage damage multiplication ---- */
static void (*orig_skadd)(void*, long*, void*) = 0;
static void (*orig_skdam)(void*, long*, void*) = 0;
static volatile long g_skadd_calls = 0;
static volatile long g_skdam_calls = 0;
static void mul_long(long *d) {
    if (!d) return;
    long v = *d;
    if (v > 0 && v < 10000000000L && g_dmg_mul > 1.01f) {
        *d = v * (long)g_dmg_mul;
    }
}
static void my_skadd(void* self, long* dmg, void* attacker) {
    g_skadd_calls++;
    if (orig_skadd) orig_skadd(self, dmg, attacker);
    mul_long(dmg);
}
static void my_skdam(void* self, long* dmg, void* attacker) {
    g_skdam_calls++;
    if (orig_skdam) orig_skdam(self, dmg, attacker);
    mul_long(dmg);
}
static void hook_h31(void) {
    if (orig_skadd) { out("h31: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h31: no base"); return; }
    MSHookFunction((char*)base + 0x64CBE38, (void*)my_skadd, (void**)&orig_skadd);
    out("h31: skillAddDmg orig=%p", orig_skadd);
}
static void hook_h32(void) {
    if (orig_skdam) { out("h32: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h32: no base"); return; }
    MSHookFunction((char*)base + 0x64CBF74, (void*)my_skdam, (void**)&orig_skdam);
    out("h32: skillDmg orig=%p", orig_skdam);
}

/* ---- h33: CNToughnessAppendage.onApplyHpAddDamage ---- */
static void (*orig_toughadd)(void*, long*, void*) = 0;
static volatile long g_toughadd_calls = 0;
static void my_toughadd(void* self, long* dmg, void* attacker) {
    g_toughadd_calls++;
    if (orig_toughadd) orig_toughadd(self, dmg, attacker);
    mul_long(dmg);
}
static void hook_h33(void) {
    if (orig_toughadd) { out("h33: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h33: no base"); return; }
    MSHookFunction((char*)base + 0x64F8FD0, (void*)my_toughadd, (void**)&orig_toughadd);
    out("h33: toughAddDmg orig=%p", orig_toughadd);
}

/* ---- h34: getOriginalCastTime -> near zero ---- */
static float (*orig_oct)(void*, int) = 0;
static volatile long g_oct_calls = 0;
static float my_oct(void* self, int idx) {
    g_oct_calls++;
    float r = orig_oct ? orig_oct(self, idx) : 0.0f;
    if (g_cast_mul > 0.01f && g_cast_mul < 0.99f) return r * g_cast_mul;
    return r;
}
static void hook_h34(void) {
    if (orig_oct) { out("h34: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h34: no base"); return; }
    MSHookFunction((char*)base + 0x6E92618, (void*)my_oct, (void**)&orig_oct);
    out("h34: origCastTime orig=%p", orig_oct);
}

/* ---- h35 crit rate / h36 physical attack ---- */
static volatile float g_crit_boost = 0.0f;
static float (*orig_crit)(void*) = 0;
static volatile long g_crit_calls = 0;
static float my_crit(void* self) {
    g_crit_calls++;
    float r = orig_crit ? orig_crit(self) : 0.0f;
    if (g_crit_boost > 0.01f) return g_crit_boost;
    return r;
}
static void hook_h35(void) {
    if (orig_crit) { out("h35: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h35: no base"); return; }
    MSHookFunction((char*)base + 0x63FB0DC, (void*)my_crit, (void**)&orig_crit);
    out("h35: critRate orig=%p", orig_crit);
}
static volatile float g_atk_boost = 0.0f;
static int (*orig_atk)(void*) = 0;
static volatile long g_atk_calls = 0;
static int my_atk(void* self) {
    g_atk_calls++;
    int r = orig_atk ? orig_atk(self) : 0;
    if (g_atk_boost > 1.0f) return (int)g_atk_boost;
    return r;
}
static void hook_h36(void) {
    if (orig_atk) { out("h36: already"); return; }
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void*)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h36: no base"); return; }
    MSHookFunction((char*)base + 0x63F8DD0, (void*)my_atk, (void**)&orig_atk);
    out("h36: physAtk orig=%p", orig_atk);
}

static void cmd_fp(const char *idx) {
    int i = atoi(idx);
    if (i < 0 || i >= g_role_n) { out("fp: bad idx"); return; }
    void *base = g_role[i];
    int n = 0;
    for (unsigned long o = 0; o < 0x4000; o += 8) {
        void *p = *(void **)((char *)base + o);
        uintptr_t v = (uintptr_t)p;
        if (v < 0x100000000ULL || v > 0x300000000ULL) continue;
        void *k = *(void **)p;
        uintptr_t kv = (uintptr_t)k;
        if (kv < 0x100000000ULL || kv > 0x300000000ULL) continue;
        const char *kn = p_class_get_name(k);
        if (!kn) continue;
        uintptr_t nv = (uintptr_t)kn;
        if (nv < 0x100000000ULL || nv > 0x300000000ULL) continue;
        char buf[64];
        int j = 0;
        for (; j < 60 && kn[j]; j++) {
            char c = kn[j];
            if (c < 32 || c > 126) { j = -1; break; }
            buf[j] = c;
        }
        if (j < 2) continue;
        buf[j] = 0;
        out("FP R[%d]+0x%lx -> %p klass=%s", i, o, p, buf);
        if (++n >= 150) { out("fp: cap"); return; }
    }
    out("fp done n=%d", n);
}

/* ===== hook 安装 ===== */
/* ===== appendage 收集 ===== */
static void *g_apd[300];
static int g_apd_n = 0;
static pthread_mutex_t g_apdl = PTHREAD_MUTEX_INITIALIZER;
static void *(*orig_getparent)(void *);

static void note_apd(void *self) {
    if (!self) return;
    pthread_mutex_lock(&g_apdl);
    for (int i = 0; i < g_apd_n; i++) { if (g_apd[i] == self) { pthread_mutex_unlock(&g_apdl); return; } }
    if (g_apd_n < 280) {
        void *k = *(void **)self;
        const char *kn = p_class_get_name(k);
        g_apd[g_apd_n] = self;
        out("APD[%d] %p %s", g_apd_n, self, kn ? kn : "?");
        g_apd_n++;
    }
    pthread_mutex_unlock(&g_apdl);
}

static volatile int g_gp_tick = 0;

static void *my_getparent(void *self) {
    note_apd(self);
    return orig_getparent ? orig_getparent(self) : NULL;
}

static void cmd_vfn(const char *idx) {
    int i = atoi(idx);
    if (i < 0 || i >= g_role_n) { out("vfn: bad idx n=%d", g_role_n); return; }
    void *self = g_role[i];
    void *klass = *(void **)self;
    void *fn = *(void **)((char *)klass + 0xe48);
    void *x1 = *(void **)((char *)klass + 0xe50);
    out("vfn R[%d] self=%p klass=%p fn=%p x1=%p b70=%lld b84=%.2f", i, self, klass, fn, x1,
        *(long long *)((char *)self + 0xb70), *(float *)((char *)self + 0xb84));
    if (fn) {
        int (*f)(void *) = (int (*)(void *))fn;
        int v = f(self);
        out("vfn -> %d", v);
    }
}

static int (*orig_vhp)(void *);
static void *g_vhp_fn = NULL;
static volatile long g_vhp_calls = 0;

static int my_vhp(void *self) {
    int v = orig_vhp ? orig_vhp(self) : 0;
    int me = 0;
    for (int i = 0; i < g_role_n; i++) if (g_role[i] == self && g_role_team[i] == 0) { me = 1; break; }
    if (g_vhp_calls < 200) { out("VHP self=%p v=%d me=%d b70=%lld b84=%.1f b88=%.1f", self, v, me, *(long long *)((char *)self + 0xb70), *(float *)((char *)self + 0xb84), *(float *)((char *)self + 0xb88)); g_vhp_calls++; }
    if (g_god && me) {
        long mx = *(long *)((char *)self + 0xb70);
        if (mx > 1000 && mx < 100000000) return (int)mx;
    }
    return v;
}

static void cmd_vhook(void) {
    if (g_vhp_fn) { out("vhook: already %p", g_vhp_fn); return; }
    void *self = (g_role_n > 0) ? g_role[g_role_n - 1] : NULL;
    if (!self) { out("vhook: no char"); return; }
    void *klass = *(void **)self;
    void *fn = *(void **)((char *)klass + 0xe48);
    if (!fn || !MSHookFunction) { out("vhook: fail fn=%p hf=%p", fn, MSHookFunction); return; }
    MSHookFunction(fn, (void *)my_vhp, (void **)&orig_vhp);
    g_vhp_fn = fn;
    out("vhook: klass=%p fn=%p orig=%p", klass, fn, orig_vhp);
}

static void cmd_vh1(const char *idx) {
    int i = atoi(idx);
    if (i < 0 || i >= g_role_n) { out("vh1: bad idx n=%d", g_role_n); return; }
    void *self = g_role[i];
    void *klass = *(void **)self;
    void *fn = *(void **)((char *)klass + 0xe48);
    if (!fn || !MSHookFunction) { out("vh1: fail fn=%p", fn); return; }
    void *orig = NULL;
    MSHookFunction(fn, (void *)my_vhp, &orig);
    g_vhp_fn = fn;
    orig_vhp = (int (*)(void *))orig;
    out("vh1[%d] self=%p fn=%p orig=%p", i, self, fn, orig);
}

static void (*orig_setparam)(void *, double, float, int, int, int);
static volatile long g_chp_n = 0;

static void my_setparam(void *self, double v, float t, int b1, int e, int b2) {
    if (g_god && v < 0) v = 0.0;
    if (g_dmg_mul > 1.01f && v > 0.0 && v < 1000000000.0) v *= (double)g_dmg_mul;
    if (g_chp_n < 300) {
        void *c = p_getcharbase ? p_getcharbase(self) : NULL;
        out("CHP app=%p char=%p v=%.1f t=%.2f b1=%d e=%d b2=%d", self, c, v, t, b1, e, b2);
        g_chp_n++;
    }
    if (orig_setparam) orig_setparam(self, v, t, b1, e, b2);
}

static void hook_h11(void) {
    Il2CppClass *k = find_class("ChangeHp");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "setParameter", 5) : NULL;
    if (!m || !MSHookFunction) { out("h11: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_setparam, (void **)&orig_setparam);
    out("h11: ChangeHp.setParameter orig=%p", orig_setparam);
}

static unsigned char (*orig_setdead)(void *, unsigned char);
static volatile long g_dead_n = 0;

static unsigned char my_setdead(void *self, unsigned char v) {
    int me = 0;
    for (int i = 0; i < g_role_n; i++) if (g_role[i] == self && g_role_team[i] == 0) { me = 1; break; }
    if (g_dead_n < 100) { out("DEAD self=%p v=%d me=%d", self, v, me); g_dead_n++; }
    if (g_god && me && v) return 0;
    return orig_setdead ? orig_setdead(self, v) : v;
}

static void hook_h12(void) {
    Il2CppClass *k = find_class("IRDCharacterBase");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "setDead", 1) : NULL;
    if (!m || !MSHookFunction) { out("h12: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_setdead, (void **)&orig_setdead);
    out("h12: setDead orig=%p", orig_setdead);
}

static long (*orig_ondamage)(void *, void *, int, int);
static volatile long g_odmg_n = 0;

static long my_ondamage(void *self, void *src, int a, int b) {
    long r = orig_ondamage ? orig_ondamage(self, src, a, b) : 0;
    int me = 0;
    for (int i = 0; i < g_role_n; i++) if (g_role[i] == self && g_role_team[i] == 0) { me = 1; break; }
    if (g_odmg_n < 200) { out("ODMG self=%p me=%d src=%p a=%d b=%d ret=%ld", self, me, src, a, b, r); g_odmg_n++; }
    if (g_god && me) return 0;
    return r;
}

static void hook_h13(void) {
    Il2CppClass *k = find_class("CNSwordman");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "onDamage", 3) : NULL;
    if (!m || !MSHookFunction) { out("h13: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_ondamage, (void **)&orig_ondamage);
    out("h13: onDamage orig=%p", orig_ondamage);
}

static void hook_h14(void) {
    void *base = NULL;
    uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char *nm = _dyld_get_image_name(i);
        if (nm && strstr(nm, "UnityFramework")) { base = (void *)_dyld_get_image_header(i); break; }
    }
    if (!base) { out("h14: no base"); return; }
    void *fn = (char *)base + 0x6A92FE4;
    if (!MSHookFunction) { out("h14: no hf"); return; }
    MSHookFunction(fn, (void *)my_ondamage, (void **)&orig_ondamage);
    out("h14: base=%p fn=%p orig=%p", base, fn, orig_ondamage);
}

static float (*orig_asr)(void *, float);
static volatile float g_atkspd = 0.0f;
static float (*orig_msr)(void *);
static volatile float g_movespd = 0.0f;
static float (*orig_csr)(void *);
static volatile float g_castspd = 0.0f;

static volatile long g_asr_calls = 0;
static float my_asr(void *self, float a) {
    g_asr_calls++;
    float r = orig_asr ? orig_asr(self, a) : 1.0f;
    if (g_atkspd > 0.01f) return g_atkspd;
    return r;
}

static float my_msr(void *self) {
    float r = orig_msr ? orig_msr(self) : 1.0f;
    if (g_movespd > 0.01f) return g_movespd;
    return r;
}

static float my_csr(void *self) {
    float r = orig_csr ? orig_csr(self) : 1.0f;
    if (g_castspd > 0.01f) return g_castspd;
    return r;
}

static float (*orig_maxasr)(void);
static float my_maxasr(void) { return 5.0f; }

static void hook_h15(void) {
    Il2CppClass *k = find_class("ActiveStaticInfo");
    const MethodInfo *m1 = k ? p_class_get_method_from_name(k, "getAttackSpeedRate", 1) : NULL;
    if (!m1 || !MSHookFunction) { out("h15: fail k=%p m1=%p", k, m1); return; }
    MSHookFunction(*(void **)m1, (void *)my_asr, (void **)&orig_asr);
    out("h15: getAttackSpeedRate orig=%p", orig_asr);
}

static void hook_h18(void) {
    Il2CppClass *k = find_class("ActiveStaticInfo");
    const MethodInfo *m4 = k ? p_class_get_method_from_name(k, "getMaxAttackSpeedRate", 0) : NULL;
    if (!m4 || !MSHookFunction) { out("h18: fail k=%p m4=%p", k, m4); return; }
    MSHookFunction(*(void **)m4, (void *)my_maxasr, (void **)&orig_maxasr);
    out("h18: getMaxAttackSpeedRate orig=%p", orig_maxasr);
}

static void hook_h16(void) {
    Il2CppClass *k = find_class("ActiveStaticInfo");
    const MethodInfo *m2 = k ? p_class_get_method_from_name(k, "getMoveSpeedRate", 0) : NULL;
    if (!m2 || !MSHookFunction) { out("h16: fail k=%p m2=%p", k, m2); return; }
    MSHookFunction(*(void **)m2, (void *)my_msr, (void **)&orig_msr);
    out("h16: getMoveSpeedRate orig=%p", orig_msr);
}

static void hook_h17(void) {
    Il2CppClass *k = find_class("ActiveStaticInfo");
    const MethodInfo *m3 = k ? p_class_get_method_from_name(k, "getCastSpeedRate", 0) : NULL;
    if (!m3 || !MSHookFunction) { out("h17: fail k=%p m3=%p", k, m3); return; }
    MSHookFunction(*(void **)m3, (void *)my_csr, (void **)&orig_csr);
    out("h17: getCastSpeedRate orig=%p", orig_csr);
}

static int (*orig_gas)(void *, int);
static volatile long g_gas_calls = 0;

static int my_gas(void *self, int a) {
    g_gas_calls++;
    int r = orig_gas ? orig_gas(self, a) : 0;
    if (g_atkspd > 1.01f) return (int)(r * g_atkspd);
    return r;
}

static void hook_h19(void) {
    Il2CppClass *k = find_class("ActiveStaticInfo");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "getAttackSpeed", 1) : NULL;
    if (!m || !MSHookFunction) { out("h19: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_gas, (void **)&orig_gas);
    out("h19: getAttackSpeed orig=%p", orig_gas);
}

static float (*orig_remcd)(void *, int);

static float my_remcd(void *self, int a) {
    float r = orig_remcd ? orig_remcd(self, a) : 0.0f;
    if (g_nocd > 0.5f) return 0.0f;
    return r;
}

static void hook_h20(void) {
    Il2CppClass *k = find_class("Skill");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "GetLXRemainCoolTime", 1) : NULL;
    if (!m || !MSHookFunction) { out("h20: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_remcd, (void **)&orig_remcd);
    out("h20: GetLXRemainCoolTime orig=%p", orig_remcd);
}

static void hook_h1(void) {
    Il2CppClass *k = find_class("IRDActiveObject");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "get_dnfTeam", 0) : NULL;
    if (!m || !MSHookFunction) { out("h1: fail"); return; }
    MSHookFunction(*(void **)m, (void *)my_dnfteam, (void **)&orig_dnfteam);
    out("h1: get_dnfTeam orig=%p", orig_dnfteam);
}

static void hook_h2(void) {
    Il2CppClass *k = find_class("CNToughnessAppendage");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "onApplyHpDamage", 2) : NULL;
    if (!m || !MSHookFunction) { out("h2: fail"); return; }
    MSHookFunction(*(void **)m, (void *)my_hpdamage, (void **)&orig_hpdamage);
    out("h2: onApplyHpDamage orig=%p", orig_hpdamage);
}

static void hook_h3(void) {
    Il2CppClass *ka = find_class("CNToughnessAppendage");
    Il2CppClass *ki = find_class("IRDAppendage");
    if (ki && !p_getcharbase) {
        const MethodInfo *mc = p_class_get_method_from_name(ki, "getCharacterBase", 0);
        if (mc) p_getcharbase = *(void **)mc;
    }
    const MethodInfo *m = ka ? p_class_get_method_from_name(ka, "get_Hp", 0) : NULL;
    if (!m || !MSHookFunction || !p_getcharbase) { out("h3: fail m=%p hf=%p cb=%p", m, MSHookFunction, p_getcharbase); return; }
    MSHookFunction(*(void **)m, (void *)my_gethp, (void **)&orig_gethp);
    out("h3: get_Hp orig=%p getcharbase=%p", orig_gethp, p_getcharbase);
}

/* ===== 伤害数字 hook ===== */
static void (*orig_exec)(void *);
static volatile long g_dmg_calls = 0;
static pthread_mutex_t g_dl = PTHREAD_MUTEX_INITIALIZER;

static void my_exec(void *self) {
    if (g_dmg_calls < 400) {
        long v = *(long *)((char *)self + 0x20);
        int a = *(int *)((char *)self + 0x34);
        int b = *(int *)((char *)self + 0x38);
        void *ra = __builtin_return_address(0);
        out("DMG v=%ld p34=%d p38=%d ra=%p", v, a, b, ra);
        g_dmg_calls++;
    }
    if (orig_exec) orig_exec(self);
}

typedef struct { float x, y, z; } Vec3T;
static void (*orig_call1)(long, Vec3T, int, int, int, int, int, float, int, int);
static volatile long g_call1_n = 0;

static void my_call1(long dmg, Vec3T pos, int a, int b, int c, int d, int e, float f, int g, int h) {
    if (g_call1_n < 400) {
        out("CALL dmg=%ld a=%d b=%d c=%d d=%d e=%d", dmg, a, b, c, d, e);
        g_call1_n++;
    }
    if (orig_call1) orig_call1(dmg, pos, a, b, c, d, e, f, g, h);
}

static void hook_h4(void) {
    Il2CppClass *kb = find_class("CNBarrierGaugeAppendage");
    Il2CppClass *ki = find_class("IRDAppendage");
    if (ki && !p_getcharbase) {
        const MethodInfo *mc = p_class_get_method_from_name(ki, "getCharacterBase", 0);
        if (mc) p_getcharbase = *(void **)mc;
    }
    const MethodInfo *m = kb ? p_class_get_method_from_name(kb, "SetHp", 2) : NULL;
    if (!m || !MSHookFunction) { out("h4: fail m=%p hf=%p", m, MSHookFunction); return; }
    MSHookFunction(*(void **)m, (void *)my_sethp, (void **)&orig_sethp);
    out("h4: BarrierGauge.SetHp orig=%p", orig_sethp);
}

static void hook_h5(void) {
    Il2CppClass *k = find_class("CallViewDamageNumberManager_SetDamage");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "Execute", 0) : NULL;
    if (!m || !MSHookFunction) { out("h5: fail k=%p m=%p hf=%p", k, m, MSHookFunction); return; }
    MSHookFunction(*(void **)m, (void *)my_exec, (void **)&orig_exec);
    out("h5: SetDamage.Execute orig=%p", orig_exec);
}

static void hook_h6(void) {
    Il2CppClass *k = find_class("CallViewDamageNumberManager_SetDamage");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "Call", 10) : NULL;
    if (!m || !MSHookFunction) { out("h6: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_call1, (void **)&orig_call1);
    out("h6: SetDamage.Call orig=%p", orig_call1);
}

static void hook_h7(void) {
    Il2CppClass *k = find_class("IRDAppendage");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "getParent", 0) : NULL;
    if (!m || !MSHookFunction) { out("h7: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_getparent, (void **)&orig_getparent);
    out("h7: getParent orig=%p", orig_getparent);
}

/* ===== 伤害修正链 hook ===== */
static void (*orig_hpadd)(void *, long *, void *);
static volatile long g_hpadd_calls = 0;

static void my_hpadd(void *self, long *dmg, void *src) {
    long v = (dmg ? *dmg : 0);
    void *c = p_getcharbase ? p_getcharbase(self) : NULL;
    int me = (g_my_char && c && c == g_my_char);
    if (g_hpadd_calls < 300) {
        out("HPADD self=%p dmg=%ld me=%d char=%p", self, v, me, c);
        g_hpadd_calls++;
    }
    if (dmg) {
        if (me && g_god) *dmg = 0;
        else if (!me && g_dmg_mul > 1.01f && v > 0) {
            long mul = (long)g_dmg_mul;
            if (v < 3000000L) mul *= 100;
            *dmg = v * mul;
        }
    }
    if (orig_hpadd) orig_hpadd(self, dmg, src);
}

static void hook_h8(void) {
    Il2CppClass *k = find_class("IRDAppendage");
    Il2CppClass *ki = find_class("IRDAppendage");
    if (ki && !p_getcharbase) {
        const MethodInfo *mc = p_class_get_method_from_name(ki, "getCharacterBase", 0);
        if (mc) p_getcharbase = *(void **)mc;
    }
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "onApplyHpAddDamage", 2) : NULL;
    if (!m || !MSHookFunction) { out("h8: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_hpadd, (void **)&orig_hpadd);
    out("h8: onApplyHpAddDamage orig=%p", orig_hpadd);
}

/* ===== 伤害前置回调 ==== = */
static int (*orig_before)(void *, void *, int, int);
static volatile long g_before_n = 0;

static int my_before(void *self, void *src, int a, int b) {
    int r = orig_before ? orig_before(self, src, a, b) : 0;
    {
        int t2 = -1;
        for (int i = 0; i < g_role_n; i++) if (g_role[i] == self) { t2 = g_role_team[i]; break; }
        if (g_kill && t2 == 100) {
        *(float *)((char *)self + 0xb84) = 0.0f;
        *(float *)((char *)self + 0xb88) = 0.0f;
    }
    if (g_god && t2 == 0) {
            long mx = *(long *)((char *)self + 0xb70);
            if (mx > 0 && mx < 100000000) *(float *)((char *)self + 0xb84) = (float)mx; *(float *)((char *)self + 0xb88) = (float)mx;
        }
    }
    if (g_before_n < 200) {
        int team = -1;
        for (int i = 0; i < g_role_n; i++) if (g_role[i] == self) { team = g_role_team[i]; break; }
        out("BEFORE self=%p team=%d src=%p ret=%d b70=%lld b84=%.1f b88=%.1f", self, team, src, r, *(long long *)((char *)self + 0xb70), *(float *)((char *)self + 0xb84), *(float *)((char *)self + 0xb88));
        g_before_n++;
    }
    return r;
}

static void hook_h9(void) {
    Il2CppClass *k = find_class("IRDActiveObject");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "OnBeforeDamage", 3) : NULL;
    if (!m || !MSHookFunction) { out("h9: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_before, (void **)&orig_before);
    out("h9: OnBeforeDamage orig=%p", orig_before);
}

static int (*orig_after)(void *, void *, int, int);
static volatile long g_after_n = 0;

static int my_after(void *self, void *src, int a, int b) {
    int r = orig_after ? orig_after(self, src, a, b) : 0;
    if (g_god && g_last_char && self == (void *)g_last_char) {
        long mx = *(long *)((char *)self + 0xb70);
        if (mx > 0 && mx < 100000000) *(float *)((char *)self + 0xb84) = (float)mx; *(float *)((char *)self + 0xb88) = (float)mx;
    }
    if (g_after_n < 100) {
        out("AFTER self=%p src=%p ret=%d", self, src, r);
        g_after_n++;
    }
    return r;
}

static void hook_h10(void) {
    Il2CppClass *k = find_class("IRDActiveObject");
    const MethodInfo *m = k ? p_class_get_method_from_name(k, "OnAfterDamage", 3) : NULL;
    if (!m || !MSHookFunction) { out("h10: fail k=%p m=%p", k, m); return; }
    MSHookFunction(*(void **)m, (void *)my_after, (void **)&orig_after);
    out("h10: OnAfterDamage orig=%p", orig_after);
}

static void *locker(void *arg) {
    for (;;) {
        if (g_god) {
            int n0 = g_role_n < 24 ? g_role_n : 24;
            for (int i = 0; i < n0; i++) {
                if (g_role_team[i] != 0) continue;
                void *c = g_role[i];
                if (!c || !*(void **)c) continue;
                long mx = *(long *)((char *)c + 0xb70);
                if (mx > 0 && mx < 100000000) {
                    float *hp = (float *)((char *)c + 0xb84);
                    if (*hp >= 0.0f && *hp < (float)mx - 1.0f) *hp = (float)mx;
                    float *h2 = (float *)((char *)c + 0xb88);
                    if (*h2 >= 0.0f && *h2 < (float)mx - 1.0f) *h2 = (float)mx;
                }
            }
        }
        if (g_kill) {
            int n = g_role_n < 20 ? g_role_n : 20;
            int start = g_role_n - n;
            for (int i = start; i < g_role_n; i++) {
                void *rc = g_role[i];
                if (g_role_team[i] == 100 && rc && *(void **)rc) {
                    float *hp = (float *)((char *)rc + 0xb84);
                    if (*hp > 0.1f && *hp < 1.0e12f) { *hp = 0.0f; g_kill_writes++; }
                }
            }
        }
        g_lk_ticks++;
        if (g_lk_ticks % 100 == 0) {
            int c100 = 0, cn = g_role_n < 20 ? g_role_n : 20, st = g_role_n - cn;
            for (int i = st; i < g_role_n; i++) if (g_role_team[i] == 100) c100++;
            out("LK roles=%d t100=%d kills=%ld", g_role_n, c100, g_kill_writes);
        }
        usleep(g_god ? 20000 : 60000);
    }
    return NULL;
}

/* ===== 命令分发 ===== */
static void handle_line(char *line) {
    char *nl = strpbrk(line, "\r\n");
    if (nl) *nl = 0;
    if (!*line) return;
    out("> %s", line);
    char a[128] = {0}, b[128] = {0}, c[128] = {0}, d[128] = {0}, e[128] = {0};
    sscanf(line, "%127s %127s %127s %127s %127s", a, b, c, d, e);
    if (!strcmp(a, "tsk")) {
        g_ts_keep = b ? (float)atof(b) : 0.0f;
        out("tsk: keep=%.2f", g_ts_keep);
    } else if (!strcmp(a, "ts")) {
        g_ts_keep = b ? (float)atof(b) : 0.0f;
        out("ts: keep=%.2f", g_ts_keep);
    } else if (!strcmp(a, "tsd")) {
        cmd_inv("TimeScaleManager", "SetTimeScaleForDebug", b);
    } else if (!strcmp(a, "nots")) {
        cmd_inv("TimeScaleManager", "SetTimeScale", "1.0");
    } else if (!strcmp(a, "getts")) {
        void *ts = find_singleton("TimeScaleManager");
        if (!ts) { out("getts: no manager"); return; }
        out("getts: field=%.3f", *(float *)((char *)ts + 0x24));
    } else if (!strcmp(a, "dump")) {
        cmd_dump(b);
    } else if (!strcmp(a, "inv")) {
        cmd_inv(b, c, d[0] ? d : NULL);
    } else if (!strcmp(a, "town")) {
        g_town_speed = b ? (float)atof(b) : 0.0f;
        out("town: speed=%.2f", g_town_speed);
    } else if (!strcmp(a, "h22")) {
        hook_h22();
    } else if (!strcmp(a, "h28")) {
        hook_h28();
    } else if (!strcmp(a, "cast")) {
        float v = b ? (float)atof(b) : 1.0f;
        g_cast_mul = (v > 0.01f && v < 1.0f) ? v : 1.0f;
        out("cast: mul=%.2f", g_cast_mul);
    } else if (!strcmp(a, "h35")) {
        hook_h35();
    } else if (!strcmp(a, "h36")) {
        hook_h36();
    } else if (!strcmp(a, "crit")) {
        g_crit_boost = b ? (float)atof(b) : 0.0f;
        out("crit: boost=%.1f", g_crit_boost);
    } else if (!strcmp(a, "atk")) {
        g_atk_boost = b ? (float)atof(b) : 0.0f;
        out("atk: boost=%.0f", g_atk_boost);
    } else if (!strcmp(a, "h34")) {
        hook_h34();
    } else if (!strcmp(a, "h33")) {
        hook_h33();
    } else if (!strcmp(a, "h31")) {
        hook_h31();
    } else if (!strcmp(a, "h32")) {
        hook_h32();
    } else if (!strcmp(a, "h30")) {
        hook_h30();
    } else if (!strcmp(a, "h29")) {
        hook_h29();
    } else if (!strcmp(a, "h26")) {
        hook_h26();
    } else if (!strcmp(a, "h27")) {
        hook_h27();
    } else if (!strcmp(a, "h25")) {
        hook_h25();
    } else if (!strcmp(a, "h23")) {
        hook_h23();
    } else if (!strcmp(a, "hp")) {
        for (int i = 0; i < g_role_n && i < 24; i++) {
            void *c = g_role[i];
            if (!c) continue;
            long mx = *(long *)((char *)c + 0xb70);
            float h = *(float *)((char *)c + 0xb84);
            out("HP[%d] %p team=%d hp=%.0f max=%ld", i, c, g_role_team[i], h, mx);
        }
    } else if (!strcmp(a, "ai")) {
        for (int i = 0; i < g_role_n && i < 20; i++) {
            void *r = g_role[i];
            void *ai = *(void **)((char *)r + 0x12B8);
            if (ai) {
                int en = *(unsigned char *)((char *)ai + 0x70);
                int lv = *(int *)((char *)ai + 0x74);
                out("AI[%d] role=%p ai=%p en=%d lv=%d team=%d", i, r, ai, en, lv, g_role_team[i]);
            } else {
                out("AI[%d] role=%p null team=%d", i, r, g_role_team[i]);
            }
        }
    } else if (!strcmp(a, "stat")) {
        load_singletons();
        out("stat: asm=%zu sing=%d roles=%d hits=%d shp=%d teamcalls=%ld hitcalls=%ld gethp=%ld tscale=%.2f mychar=%p god=%d dmg=%.2f asr=%ld gas=%ld tmsr=%ld msr2=%ld imm=%ld cd2=%ld mpc=%ld cast=%ld cmul=%.2f shp2=%ld ad2=%ld sk1=%ld sk2=%ld tgh=%ld oct=%ld",
            g_nasm, g_sing_n, g_role_n, g_hit_n, g_shp_n, g_team_calls, g_hit_calls, g_gethp_calls,
            find_singleton("TimeScaleManager") ? *(float *)((char *)find_singleton("TimeScaleManager") + 0x24) : -1.0f,
            g_my_char, g_god, g_dmg_mul, g_asr_calls, g_gas_calls, g_tmsr_calls, g_msr2_calls, g_immune_calls, g_cd2_calls, g_mpc_calls, g_cast_calls, g_cast_mul, g_synchp_calls, g_adddmg_calls, g_skadd_calls, g_skdam_calls, g_toughadd_calls, g_oct_calls);
    } else if (!strcmp(a, "h1")) {
        hook_h1();
    } else if (!strcmp(a, "h2")) {
        hook_h2();
    } else if (!strcmp(a, "h3")) {
        hook_h3();
    } else if (!strcmp(a, "h4")) {
        hook_h4();
    } else if (!strcmp(a, "h5")) {
        hook_h5();
    } else if (!strcmp(a, "h6")) {
        hook_h6();
    } else if (!strcmp(a, "h7")) {
        hook_h7();
    } else if (!strcmp(a, "h8")) {
        hook_h8();
    } else if (!strcmp(a, "vfn")) {
        cmd_vfn(b);
    } else if (!strcmp(a, "vhook")) {
        cmd_vhook();
    } else if (!strcmp(a, "vh1")) {
        cmd_vh1(b);
    } else if (!strcmp(a, "h11")) {
        hook_h11();
    } else if (!strcmp(a, "h12")) {
        hook_h12();
    } else if (!strcmp(a, "h13")) {
        hook_h13();
    } else if (!strcmp(a, "h14")) {
        hook_h14();
    } else if (!strcmp(a, "h15")) {
        hook_h15();
    } else if (!strcmp(a, "h16")) {
        hook_h16();
    } else if (!strcmp(a, "h17")) {
        hook_h17();
    } else if (!strcmp(a, "h18")) {
        hook_h18();
    } else if (!strcmp(a, "h19")) {
        hook_h19();
    } else if (!strcmp(a, "aspd")) {
        float v = 0;
        if (sscanf(b, "%f", &v) == 1) { g_atkspd = (v > 1.0f) ? v : 0.0f; out("aspd: %.2f", g_atkspd); }
    } else if (!strcmp(a, "mspd")) {
        float v = 0;
        if (sscanf(b, "%f", &v) == 1) { g_movespd = (v > 1.0f) ? v : 0.0f; out("mspd: %.2f", g_movespd); }
    } else if (!strcmp(a, "cspd")) {
        float v = 0;
        if (sscanf(b, "%f", &v) == 1) { g_castspd = (v > 1.0f) ? v : 0.0f; out("cspd: %.2f", g_castspd); }
    } else if (!strcmp(a, "h9")) {
        hook_h9();
    } else if (!strcmp(a, "setme")) {
        int i = atoi(b);
        if (i >= 0 && i < g_role_n) { g_my_char = g_role[i]; out("my_char=%p R[%d]", g_my_char, i); }
        else out("setme: bad idx n=%d", g_role_n);
    } else if (!strcmp(a, "nocd")) {
        float v = 0;
        if (sscanf(b, "%f", &v) == 1) { g_nocd = (v > 0.5f) ? 1.0f : 0.0f; out("nocd: %.0f", g_nocd); }
    } else if (!strcmp(a, "h20")) {
        hook_h20();
    } else if (!strcmp(a, "auto")) {
        int v = 0;
        sscanf(b, "%d", &v);
        void *c = (void *)g_last_char;
        if (!c) { out("auto: no char"); return; }
        Il2CppClass *k = find_class("IRDCharacter");
        const MethodInfo *m = k ? p_class_get_method_from_name(k, "set_IsAllClashGmAutoBattle", 1) : NULL;
        if (!m) { out("auto: method not found"); return; }
        void *exc = NULL;
        int arg = v;
        void *params[1] = { &arg };
        p_runtime_invoke(m, c, params, &exc);
        out("auto: set %d exc=%p", v, exc);
    } else if (!strcmp(a, "kill")) {
        int v = 0;
        sscanf(b, "%d", &v);
        g_kill = v;
        out("kill: %d", g_kill);
    } else if (!strcmp(a, "god")) {
        int v = 0;
        sscanf(b, "%d", &v);
        g_god = v;
        out("god: %d", g_god);
    } else if (!strcmp(a, "dmg")) {
        float v = 0;
        if (sscanf(b, "%f", &v) == 1) {
            g_dmg_mul = (v > 1.0f) ? v : 0.0f;
            out("dmg: mul=%.2f", g_dmg_mul);
        }
    } else if (!strcmp(a, "rd")) {
        cmd_rd(b, c);
    } else if (!strcmp(a, "wb")) {
        cmd_wb(b, c, d, e);
    } else if (!strcmp(a, "scan")) {
        cmd_scan(b, c);
    } else if (!strcmp(a, "fp")) {
        cmd_fp(b);
    } else if (!strcmp(a, "rc")) {
        cmd_rc(b);
    } else if (!strcmp(a, "allrc")) {
        cmd_allrc();
    } else if (!strcmp(a, "rl")) {
        out("roles=%d", g_role_n);
        for (int i = 0; i < g_role_n; i++) out("  R[%d] %p team=%d", i, g_role[i], g_role_team[i]);
    } else if (!strcmp(a, "mychar")) {
        out("mychar=%p", g_my_char);
    } else if (!strcmp(a, "who")) {
        out("who: roles=%d hits=%d shp=%d teamcalls=%ld hitcalls=%ld", g_role_n, g_hit_n, g_shp_n, g_team_calls, g_hit_calls);
        for (int i = 0; i < g_role_n && i < 30; i++) out("  R[%d] %p team=%d", i, g_role[i], g_role_team[i]);
        for (int i = 0; i < g_hit_n && i < 30; i++) out("  H[%d] %p dmg=%.1f me=%d", i, g_hit[i], g_hit_dmg[i], g_hit_me[i]);
        for (int i = 0; i < g_shp_n && i < 30; i++) out("  S[%d] app=%p char=%p hp=%.1f", i, g_shp_app[i], g_shp_char[i], g_shp_hp[i]);
    } else if (!strcmp(a, "dumpall")) {
        for (int i = 0; i < g_sing_n; i++) {
            void *o = *(void **)((char *)g_sing_items + 0x20 + 8 * i);
            if (!o) continue;
            Il2CppClass *k = *(Il2CppClass **)o;
            out("SING[%d] %p %s", i, o, p_class_get_name(k) ? p_class_get_name(k) : "?");
        }
    } else {
        out("unknown: %s", a);
    }
}

/* ===== 主循环 ===== */
static void *worker(void *arg) {
    snprintf(g_in, sizeof g_in, "%s/Documents/dnfhack.txt", home_dir());
    snprintf(g_out, sizeof g_out, "%s/Documents/dnfhack.out", home_dir());
    lg("[dnf] v1.6 start pid=%d", getpid());
    int ok = 0;
    for (int i = 0; i < 600; i++) {
        if (resolve_all()) { ok = 1; break; }
        usleep(250000);
    }
    if (!ok) { lg("[dnf] FATAL resolve"); return NULL; }
    sleep(12);
    Il2CppDomain *dom = p_domain_get();
    if (!dom) return NULL;
    if (p_thread_attach) p_thread_attach(dom);
    g_asms = p_domain_get_assemblies(dom, &g_nasm);
    load_singletons();
    out("BOOT v1.6 pid=%d asm=%zu sing=%d", getpid(), g_nasm, g_sing_n);

    hook_h1();
    hook_h2();
    hook_h3();
    hook_h4();
    hook_h5();
    hook_h6();
    hook_h7();
    hook_h8();
    hook_h9();
    hook_h10();
    hook_h11();
    g_auto_h26 = 40;
    g_nocd = 1.0f;
    g_dmg_mul = 100.0f;
    g_kill = 1;
    out("AUTO: nocd=1 dmg=100 kill=1, hooks in 30s");

    char last[2048] = {0};
    int inited = 0;
    for (;;) {
        char buf[2048] = {0};
        FILE *f = fopen(g_in, "r");
        if (f) {
            size_t n = fread(buf, 1, sizeof buf - 1, f);
            buf[n] = 0;
            fclose(f);
        }
        if (g_auto_h26 > 0) {
            g_auto_h26--;
            if (g_auto_h26 == 25) { hook_h26(); out("AUTO hook h26"); }
        }
        if (!inited) { strncpy(last, buf, sizeof last - 1); inited = 1; continue; }
        if (strcmp(buf, last) != 0) {
            strncpy(last, buf, sizeof last - 1);
            char *save = NULL;
            char *ln = strtok_r(buf, "\n", &save);
            while (ln) {
                char tmp[400];
                strncpy(tmp, ln, sizeof tmp - 1);
                tmp[sizeof tmp - 1] = 0;
                handle_line(tmp);
                ln = strtok_r(NULL, "\n", &save);
            }
        }
        usleep(400000);
    }
    return NULL;
}

__attribute__((constructor))
static void dnf_init(void) {
    pthread_t t;
    if (pthread_create(&t, NULL, worker, NULL) == 0) pthread_detach(t);
}
