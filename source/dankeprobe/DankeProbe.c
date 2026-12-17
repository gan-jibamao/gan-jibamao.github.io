// DankeProbe.c v0.20 — 弹壳特攻队 IL2CPP 探针（重建版）
// 功能：无敌 / 攻击力 / 移速 / ACE 绕过 / 命令通道
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <dlfcn.h>
#include <syslog.h>
#include <sys/mman.h>

typedef struct Il2CppDomain Il2CppDomain;
typedef struct Il2CppImage Il2CppImage;
typedef struct Il2CppClass Il2CppClass;
typedef struct Il2CppAssembly Il2CppAssembly;
typedef struct Il2CppType Il2CppType;
typedef struct MethodInfo MethodInfo;
typedef struct FieldInfo FieldInfo;

#define RTLD_DEF ((void *)-2)

extern uint32_t _dyld_image_count(void);
extern const char *_dyld_get_image_name(uint32_t index);
extern const void *_dyld_get_image_header(uint32_t index);

typedef void (*MSHookFn)(void *, void *, void **);

// ---------- 日志 ----------
static const char *p_home(void) {
    const char *h = getenv("HOME");
    return (h && *h) ? h : "/var/mobile";
}
static void mkpath(char *out, size_t n, const char *f) {
    snprintf(out, n, "%s/Documents/%s", p_home(), f);
}
static void lg(const char *fmt, ...) {
    char path[700]; mkpath(path, sizeof path, "danke_probe.txt");
    FILE *f = fopen(path, "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f); fclose(f);
}

// ---------- il2cpp API ----------
static Il2CppDomain *(*p_domain_get)(void);
static const Il2CppAssembly **(*p_domain_get_assemblies)(const Il2CppDomain *, size_t *);
static Il2CppImage *(*p_assembly_get_image)(const Il2CppAssembly *);
static const char *(*p_image_get_name)(Il2CppImage *);
static int (*p_image_get_class_count)(Il2CppImage *);
static Il2CppClass *(*p_image_get_class)(Il2CppImage *, int);
static Il2CppClass *(*p_class_from_name)(const Il2CppImage *, const char *, const char *);
static const char *(*p_class_get_name)(Il2CppClass *);
static const char *(*p_class_get_namespace)(Il2CppClass *);
static FieldInfo *(*p_class_get_fields)(Il2CppClass *, void **);
static const char *(*p_field_get_name)(FieldInfo *);
static size_t (*p_field_get_offset)(FieldInfo *);
static const Il2CppType *(*p_field_get_type)(FieldInfo *);
static const MethodInfo *(*p_class_get_methods)(Il2CppClass *, void **);
static const char *(*p_method_get_name)(const MethodInfo *);
static int (*p_method_get_param_count)(const MethodInfo *);
static const Il2CppType *(*p_method_get_param)(const MethodInfo *, uint32_t);
static const Il2CppType *(*p_method_get_return_type)(const MethodInfo *);
static const char *(*p_type_get_name)(const Il2CppType *);
static int (*p_thread_attach)(Il2CppDomain *);

static Il2CppImage *g_cs = NULL;
static int g_cs_count = 0;
static Il2CppImage *g_imgs[600];
static int g_nimgs = 0;

// ---------- 开关 ----------
static volatile float g_range = 50.0f;   // 收集范围基准
static volatile int   g_god = 1;
static volatile int   g_max = 1;
static volatile float g_ap = 5000000.0f;  // 攻击力数值（滑块可调，上限 5e7）
static volatile float g_speed = 0.0f;   // >0 时每帧写 MoveSpeed
static volatile int   g_pick = 1;       // 自动拾取
static volatile float g_spdmul = 0.0f;  // 加载时移速倍率（改一次）
static volatile int   g_spd_done = 0;
static volatile int   g_stealth = 1;

static void *g_last_hero = NULL;
static float g_prev_pos[3] = {0};
static int g_has_prev = 0;
static volatile unsigned long g_hero_hits = 0;
static volatile unsigned long g_gv_hits = 0;
static volatile unsigned long g_hp_hits = 0;
static int g_hook_ok = 0;
static float (*g_orig_getvalue)(void *, int) = NULL;

static int resolve_api(void) {
    void *h = RTLD_DEF;
#define R(f, n) (*(void **)&f = dlsym(h, n))
    R(p_domain_get, "il2cpp_domain_get");
    R(p_domain_get_assemblies, "il2cpp_domain_get_assemblies");
    R(p_assembly_get_image, "il2cpp_assembly_get_image");
    R(p_image_get_name, "il2cpp_image_get_name");
    R(p_image_get_class_count, "il2cpp_image_get_class_count");
    R(p_image_get_class, "il2cpp_image_get_class");
    R(p_class_from_name, "il2cpp_class_from_name");
    R(p_class_get_name, "il2cpp_class_get_name");
    R(p_class_get_namespace, "il2cpp_class_get_namespace");
    R(p_class_get_fields, "il2cpp_class_get_fields");
    R(p_field_get_name, "il2cpp_field_get_name");
    R(p_field_get_offset, "il2cpp_field_get_offset");
    R(p_field_get_type, "il2cpp_field_get_type");
    R(p_class_get_methods, "il2cpp_class_get_methods");
    R(p_method_get_name, "il2cpp_method_get_name");
    R(p_method_get_param_count, "il2cpp_method_get_param_count");
    R(p_method_get_param, "il2cpp_method_get_param");
    R(p_method_get_return_type, "il2cpp_method_get_return_type");
    R(p_type_get_name, "il2cpp_type_get_name");
    R(p_thread_attach, "il2cpp_thread_attach");
#undef R
    return p_domain_get && p_class_get_methods && p_image_get_class;
}

// ---------- 输出缓冲 ----------
typedef struct { char *b; int cap; int off; } Buf;
static void ap(Buf *o, const char *fmt, ...) {
    if (o->off >= o->cap - 1) return;
    va_list va; va_start(va, fmt);
    int n = vsnprintf(o->b + o->off, o->cap - o->off, fmt, va);
    va_end(va);
    o->off = (n < 0 || o->off + n >= o->cap) ? o->cap - 1 : o->off + n;
}

// ---------- 反检测 ----------
static const char *(*o_image_name)(uint32_t) = NULL;
static int (*o_access)(const char *, int) = NULL;
static int (*o_stat)(const char *, void *) = NULL;
static int (*o_lstat)(const char *, void *) = NULL;

static int bad_path(const char *p) {
    if (!p) return 0;
    return strstr(p, "TweakInject") || strstr(p, "DankeProbe") ||
           strstr(p, "ellekit") || strstr(p, ".jbroot") ||
           strstr(p, "MobileSubstrate") || strstr(p, "/var/jb");
}
static const char *my_image_name(uint32_t i) {
    const char *n = o_image_name ? o_image_name(i) : NULL;
    if (g_stealth && bad_path(n)) return "/usr/lib/libz.1.dylib";
    return n;
}
static int my_access(const char *p, int m) {
    if (g_stealth && bad_path(p)) return -1;
    return o_access ? o_access(p, m) : -1;
}
static int my_stat(const char *p, void *b) {
    if (g_stealth && bad_path(p)) return -1;
    return o_stat ? o_stat(p, b) : -1;
}
static int my_lstat(const char *p, void *b) {
    if (g_stealth && bad_path(p)) return -1;
    return o_lstat ? o_lstat(p, b) : -1;
}
static void install_stealth(void) {
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return;
    MSHookFn fn = (MSHookFn)msh;
    void *t;
    t = dlsym(RTLD_DEF, "_dyld_get_image_name"); if (t) fn(t, (void *)my_image_name, (void **)&o_image_name);
    t = dlsym(RTLD_DEF, "access");               if (t) fn(t, (void *)my_access, (void **)&o_access);
    t = dlsym(RTLD_DEF, "stat");                 if (t) fn(t, (void *)my_stat, (void **)&o_stat);
    t = dlsym(RTLD_DEF, "lstat");                if (t) fn(t, (void *)my_lstat, (void **)&o_lstat);
}

// ---------- 游戏 hook ----------
// StatsGroup::GetValue(this, index) —— 属性唯一读出口
static volatile int g_f2_seen[512];
static volatile float g_f2_last[512];
static volatile int g_f2_n = 0;
/* 运行时属性覆盖表：f2set <idx> <val> 写入，f2off 清除 */
static volatile float g_f2_ovr[512];
static volatile int   g_f2_ovr_on[512];

static float f2(void *self, int index) {
    float r;
    if (index >= 0 && index < 512) {
        if (!g_f2_seen[index]) { g_f2_seen[index] = 1; if (g_f2_n < 512) g_f2_n++; }
    }
    g_gv_hits++;
    /* 优先：运行时覆盖表 */
    if (index >= 0 && index < 512 && g_f2_ovr_on[index]) {
        r = g_f2_ovr[index];
        g_f2_last[index] = r;
        return r;
    }
    if (g_max) {
        switch (index) {
            case 39: { g_f2_last[39] = g_ap; return g_ap; }
            case 40: { g_f2_last[40] = 2.0f; return 2.0f; }
        }
    }
    r = g_orig_getvalue ? g_orig_getvalue(self, index) : 0.0f;
    /* 记录每个 index 的真实值，供 hookstat 输出（纯读，不改行为） */
    if (index >= 0 && index < 512) g_f2_last[index] = r;
    return r;
}

// CombatHero::OnUpdate(this, dt) —— 每帧
static void *g_orig_hero_upd = NULL;
static float g_hp_min = 1e9f, g_hp_max_seen = 0.0f, g_maxhp_seen = 0.0f, g_v4 = 0.0f, g_v4_min = 1e9f, g_max04 = 0.0f;
static void f0(void *hero, float dt) {
    g_hero_hits++;
    g_last_hero = hero;
    if (g_god && hero) {
        void *st = *(void **)((char *)hero + 0x270);   // Ptr -> CombatHeroEcsStats*
        if (st) {
            float hp = *(float *)((char *)st + 0x18);
            float mx = *(float *)((char *)st + 0x14);
            float v4 = *(float *)((char *)st + 0x04);
            if (hp < g_hp_min) g_hp_min = hp;
            if (hp > g_hp_max_seen) g_hp_max_seen = hp;
            if (mx > g_maxhp_seen) g_maxhp_seen = mx;
            g_v4 = v4;
            if (v4 < g_v4_min) g_v4_min = v4;
            // 只读追踪，不写对象头（+0x04 是 klass 高位，写入会毁对象）
            if (v4 > g_max04) g_max04 = v4;
            if (g_max04 < 1.0f) g_max04 = 100.0f;
        }
    }
    if (g_orig_hero_upd) ((void (*)(void *, float))g_orig_hero_upd)(hero, dt);
    if (hero && !g_spd_done && g_spdmul > 1.05f) {
        void *st0 = *(void **)((char *)hero + 0x270);
        if (st0) {
            float cur = *(float *)((char *)st0 + 0x24);
            if (cur > 0.1f) {
                *(float *)((char *)st0 + 0x24) = cur * g_spdmul;
                g_spd_done = 1;
                lg("SPD %.3f -> %.3f (x%.1f)", (double)cur, (double)(cur * g_spdmul), (double)g_spdmul);
            }
        }
    }
    if (hero) {
        void *st = *(void **)((char *)hero + 0x270);
        if (st && g_speed > 1.05f) {
            // 放大玩家自身位移：检测 Position 增量，按倍率额外叠加
            float *pos = (float *)((char *)st + 0x2c);
            if (g_has_prev) {
                float dx = pos[0] - g_prev_pos[0];
                float dy = pos[1] - g_prev_pos[1];
                float mag2 = dx*dx + dy*dy;
                if (mag2 > 1e-8f && mag2 < 100.0f) {
                    float k = g_speed - 1.0f;
                    pos[0] += dx * k;
                    pos[1] += dy * k;
                }
            }
            g_prev_pos[0] = pos[0];
            g_prev_pos[1] = pos[1];
            g_has_prev = 1;
        }
    }
}

// HandleHpDamageTaken(flow, lifecycle, x2, float hp, flag)
static void *g_orig_hp = NULL;
static void f1(void *flow, void *life, long x2, float hp, int flag) {
    g_hp_hits++;
    if (g_god) return;
    if (g_orig_hp) ((void (*)(void *, void *, long, float, int))g_orig_hp)(flow, life, x2, hp, flag);
}

// EntityQuery::CalculateEntityCount —— 看 query 匹配多少实体
static int (*g_orig_ecount)(void *, void *) = NULL;
static volatile unsigned long g_ec_hits = 0;
static volatile int g_ec_last = -1;
static volatile int g_ec_max = -1;

static void *g_last_caller = NULL;
static void *g_max_caller = NULL;

static int h_ecount(void *self, void *m) {
    int r = g_orig_ecount ? g_orig_ecount(self, m) : 0;
    g_ec_hits++;
    g_ec_last = r;
    if (r > g_ec_max) { g_ec_max = r; g_max_caller = __builtin_return_address(0); }
    return r;
}

// SItemFly::AddRangeFly(this, int type, float radius, float w, float h, float3 pos)
static void (*g_orig_ar)(void *, int, float, float, float, void *) = NULL;
static volatile unsigned long g_ar_hits = 0;
static volatile float g_ar_r = 0, g_ar_w = 0, g_ar_h = 0;

static void h_ar(void *self, int type, float r, float w, float h, void *pos) {
    g_ar_hits++;
    g_ar_r = r; g_ar_w = w; g_ar_h = h;
    if (g_orig_ar) g_orig_ar(self, type, r, w, h, pos);
}

// SItemCollectorMark::<OnUpdate>b__5_0(CDestroy&, CItemMoveData&, CItemCollectorMark&, CId&)
static void (*g_orig_mark)(void *, void *, void *, void *) = NULL;
static volatile unsigned long g_mark_hits = 0, g_mark_set = 0;

static void h_mark(void *destroy, void *moveData, void *mark, void *id) {
    g_mark_hits++;
    if (g_pick && moveData && g_last_hero) {
        void *st = *(void **)((char *)g_last_hero + 0x270);
        if (st) {
            int playerGo = *(int *)((char *)st + 0x10);    // CombatHeroEcsStats.GoIndex
            if (playerGo > 0) {
                *(char *)((char *)moveData + 0x10) = 1;    // Collect = true
                *(int *)((char *)moveData + 0x14) = playerGo;  // FlyToGoIndex
                g_mark_set++;
            }
        }
    }
    if (g_orig_mark) g_orig_mark(destroy, moveData, mark, id);
}

// CItemMoveData::set_Position(this, float3 x,y,z)
static void (*g_orig_setpos)(void *, float, float, float) = NULL;
static volatile unsigned long g_sp_hits = 0;

static void h_setpos(void *self, float x, float y, float z) {
    g_sp_hits++;
    if (g_pick && g_last_hero) {
        void *st = *(void **)((char *)g_last_hero + 0x270);
        if (st) {
            float *pp = (float *)((char *)st + 0x2c);   // 玩家 Position
            if (g_orig_setpos) g_orig_setpos(self, pp[0], pp[1], pp[2]);
            return;
        }
    }
    if (g_orig_setpos) g_orig_setpos(self, x, y, z);
}

// IJobChunk.Execute —— Burst Job 的实际接口入口
static void (*g_orig_ijc)(void *, void *, int, void *) = NULL;
static volatile unsigned long g_ijc_hits = 0;
static void *g_ijc_chunk = NULL;

static void h_ijc(void *self, void *chunk, int idx, void *a) {
    g_ijc_hits++;
    g_ijc_chunk = chunk;
    if (g_orig_ijc) g_orig_ijc(self, chunk, idx, a);
}

// SEntityMoveCalculate LambdaJob_0_Execute（同步执行，非 ScheduleParallel）
static void (*g_orig_movejob)(void *, void *) = NULL;
static volatile unsigned long g_mv_hits = 0;
static void *g_mv_last = NULL;

static void h_movejob(void *self, void *a) {
    g_mv_hits++;
    g_mv_last = self;
    if (g_orig_movejob) g_orig_movejob(self, a);
}

// ==== 敌人移速劫持 ====
static float (*g_orig_cms)(void *, int) = NULL;
static volatile unsigned long g_cms = 0, g_cms_fix = 0;
static volatile float g_cms_last = 0.0f, g_cms_min = 1e9f, g_cms_max = 0.0f;
static float g_emult = 2.0f;   // 敌人移速倍率
static float h_cms(void *self, int flag) {
    g_cms++;
    float r = 0.0f;
    if (g_orig_cms) r = g_orig_cms(self, flag);
    g_cms_last = r;
    if (r < g_cms_min) g_cms_min = r;
    if (r > g_cms_max) g_cms_max = r;
    if (g_emult > 1.0f && r > 0.01f) {
        g_cms_fix++;
        return r * g_emult;
    }
    return r;
}

// ==== 实体遍历探测 ====
static void *g_img_base = NULL;
typedef struct { void *ptr; long len; } Narr;
static void *g_getall = NULL;
static volatile long g_ent_cnt = -1;
static volatile int  g_ent_tried = 0;
static volatile long g_world = 0, g_unm = 0, g_em = 0;
static void probe_entities(void) {
    if (g_ent_tried || !g_getall || !g_img_base) return;
    g_ent_tried = 1;
    void *cls = *(void **)((char *)g_img_base + 0xf25d960);
    if (!cls) return;
    void *world = *(void **)((char *)cls + 0x8);
    if (!world) return;
    g_world = (long)world;
    void *unm = *(void **)((char *)world + 0x28);
    if (!unm) return;
    g_unm = (long)unm;
    void *em = (char *)unm + 0x118;
    g_em = (long)em;
    Narr (*fn)(void *, int) = (Narr (*)(void *, int))g_getall;
    Narr arr = fn(em, 2);
    g_ent_cnt = arr.len;
}

// ==== CalculateCollectRange 劫持 ====
static float (*g_orig_ccr)(void *) = NULL;
static volatile unsigned long g_ccr = 0;
static volatile float g_ccr_last = 0.0f;
static float f4(void *self) {
    g_ccr++;
    float r = 0.0f;
    if (g_orig_ccr) r = g_orig_ccr(self);
    g_ccr_last = r;
    if (g_range > 0.0f) return 30.0f;
    return r;
}

// ==== MonoEntityController 更新探针 ====
static void (*g_orig_mec_upd)(void *) = NULL;
static volatile unsigned long g_mec_upd = 0;
static void h_mec_upd(void *s) { g_mec_upd++; if (g_orig_mec_upd) g_orig_mec_upd(s); }

// ==== 吸敌（SEntityModifierMoveAddForce）====
static void (*g_orig_af_body)(void*,void*,void*,void*) = NULL;
static volatile unsigned long g_af_body = 0, g_af_fix = 0;
static volatile int g_esuck = 1;

static void h_af_body(void *a, void *b, void *c, void *d) {
    g_af_body++;
    if (g_esuck && c && g_last_hero) {
        void *st = *(void **)((char *)g_last_hero + 0x270);
        if (st) {
            float *hp = (float *)((char *)st + 0x2c);
            float *tgt = (float *)((char *)c + 0x18);
            if (hp[0] == hp[0] && hp[2] == hp[2]) {
                tgt[0] = hp[0];
                tgt[1] = hp[1];
                tgt[2] = hp[2];
                g_af_fix++;
            }
        }
    }
    if (g_orig_af_body) g_orig_af_body(a,b,c,d);
}

// ==== 贝塞尔调度器参数记录 ====
static volatile long g_bez_args[6] = {0,0,0,0,0,0};
static volatile unsigned long g_bez_exec2 = 0;
static void (*g_orig_bez_exec)(void*,void*,void*,void*,void*,void*) = NULL;
static void h_bez_exec(void *a,void *b,void *c,void *d,void *e,void *f) {
    g_bez_exec2++;
    if (g_bez_exec2 == 3) {
        g_bez_args[0]=(long)a; g_bez_args[1]=(long)b; g_bez_args[2]=(long)c;
        g_bez_args[3]=(long)d; g_bez_args[4]=(long)e; g_bez_args[5]=(long)f;
    }
    if (g_orig_bez_exec) g_orig_bez_exec(a,b,c,d,e,f);
}

// ==== 贝塞尔终点劫持 ====
static void (*g_orig_bez_body)(void*,void*,void*,void*,void*,void*) = NULL;
static volatile unsigned long g_bez_body = 0, g_bez_fix = 0;
static volatile int g_pick2 = 0;

static void h_bez_body(void *a, void *b, void *c, void *d, void *e, void *f) {
    g_bez_body++;
    if (g_pick2 && d && g_last_hero) {
        void *st = *(void **)((char *)g_last_hero + 0x270);
        if (st) {
            float *pos = (float *)((char *)st + 0x2c);
            float *p2 = (float *)((char *)d + 0x1c);
            if (pos[0] == pos[0] && pos[1] == pos[1]) {
                p2[0] = pos[0];
                p2[1] = pos[1];
                p2[2] = pos[2];
                g_bez_fix++;
            }
        }
    }
    if (g_orig_bez_body) g_orig_bez_body(a,b,c,d,e,f);
}

// ==== 拾取链探活 3 ====
static void (*g_orig_bez_job)(void*,void*,void*,void*,void*,void*) = NULL;
static void (*g_orig_upd_job)(void*,void*,void*,void*,void*,void*) = NULL;
static volatile unsigned long g_bez_job = 0, g_upd_job = 0;
static void h_bez_job(void*a,void*b,void*c,void*d,void*e,void*f){ g_bez_job++; if(g_orig_bez_job) g_orig_bez_job(a,b,c,d,e,f); }
static void h_upd_job(void*a,void*b,void*c,void*d,void*e,void*f){ g_upd_job++; if(g_orig_upd_job) g_orig_upd_job(a,b,c,d,e,f); }

// ==== 拾取链探活 2 ====
static void (*g_orig_mark_upd)(void *) = NULL;
static volatile unsigned long g_mark_upd = 0, g_fly_upd = 0;
static void h_mark_upd(void *s) { g_mark_upd++; if (g_orig_mark_upd) g_orig_mark_upd(s); }

static void (*g_orig_fly_upd)(void *) = NULL;
static void h_fly_upd(void *s) { g_fly_upd++; if (g_orig_fly_upd) g_orig_fly_upd(s); }

// ==== 拾取链探活 ====
static void (*g_orig_ic_upd)(void *) = NULL;
static volatile unsigned long g_ic_upd = 0, g_ic_job = 0, g_ic_body = 0, g_collect = 0;
static void h_ic_upd(void *s) { g_ic_upd++; if (g_orig_ic_upd) g_orig_ic_upd(s); }

static void (*g_orig_ic_job)(void*,void*,void*,void*,void*,void*) = NULL;
static void h_ic_job(void*a,void*b,void*c,void*d,void*e,void*f) { g_ic_job++; if (g_orig_ic_job) g_orig_ic_job(a,b,c,d,e,f); }

static void (*g_orig_ic_body)(void*,void*,void*,void*) = NULL;
static void h_ic_body(void*a,void*b,void*c,void*d) { g_ic_body++; if (g_orig_ic_body) g_orig_ic_body(a,b,c,d); }

static void (*g_orig_collect)(void*,void*,void*,void*) = NULL;
static void h_collect(void*a,void*b,void*c,void*d) { g_collect++; if (g_orig_collect) g_orig_collect(a,b,c,d); }

// CombatComponentMove::Move @ 0x459cce0 —— 所有实体（含玩家）的最终位移执行
// 位移 = dir * dt(v3) * (1+0.23y^2) * speed * speedRate
typedef struct { float x, y, z, w; } f4_t;

static void (*g_orig_move)(void *, f4_t, f4_t, f4_t, f4_t) = NULL;
static volatile unsigned long g_move_hits = 0;
static volatile unsigned long g_move_hero = 0;
static float g_movespd = 3.0f;   // 默认 3 倍速

static float g_mv_dt = 0.0f, g_mv_dir = 0.0f, g_mv_age = 0.0f;
static float g_dt_before = 0, g_dt_after = 0;
static float g_pv[16];
static void f3(void *self, f4_t a, f4_t b, f4_t c, f4_t d) {
    g_move_hits++;
    g_mv_dt = d.x;
    g_mv_dir = a.x * a.x + a.y * a.y + a.z * a.z;
    g_mv_age = b.y;
    {
        void *ow = self ? *(void **)((char *)self + 0x10) : NULL;
        if (ow && ow == g_last_hero) {
            g_pv[0]=a.x; g_pv[1]=a.y; g_pv[2]=a.z; g_pv[3]=a.w;
            g_pv[4]=b.x; g_pv[5]=b.y; g_pv[6]=b.z; g_pv[7]=b.w;
            g_pv[8]=c.x; g_pv[9]=c.y; g_pv[10]=c.z; g_pv[11]=c.w;
            g_pv[12]=d.x; g_pv[13]=d.y; g_pv[14]=d.z; g_pv[15]=d.w;
        }
    }
    if (g_movespd > 0.0f && self) {
        void *owner = *(void **)((char *)self + 0x10);
        if (owner && owner == g_last_hero) {
            g_dt_before = a.w;
            a.w *= g_movespd;   // dt 在 a.w
            g_dt_after = a.w;
            g_move_hero++;
        }
    }
    if (g_orig_move) g_orig_move(self, a, b, c, d);
}

// SEntityMoveGoUpdate::OnUpdate —— 执行位移
static void (*g_orig_mgu)(void *) = NULL;
static volatile unsigned long g_mgu_hits = 0;

static void *g_mgu_self = NULL;

static void h_mgu(void *self) {
    g_mgu_hits++;
    g_mgu_self = self;
    if (g_orig_mgu) g_orig_mgu(self);
}

// SEntityMoveGoUpdate LambdaJob_0_Execute(NativeList<SpeedRateDataParam>, JobHandle)
static void (*g_orig_mgojob)(void *, void *) = NULL;
static volatile unsigned long g_mgo_hits = 0;
static void *g_mgo_p0 = NULL, *g_mgo_p1 = NULL;

static void h_mgojob(void *a, void *b) {
    g_mgo_hits++;
    g_mgo_p0 = a; g_mgo_p1 = b;
    if (g_orig_mgojob) g_orig_mgojob(a, b);
}

// JobChunkInterface::Schedule<SEntityMoveGoUpdate Job>
static void (*g_orig_sched)(void *, void *, void *, void *, void *, void *) = NULL;
static volatile unsigned long g_sc_hits = 0;
static void *g_sc_a0 = NULL, *g_sc_a1 = NULL, *g_sc_a2 = NULL;

static void h_sched(void *a0, void *a1, void *a2, void *a3, void *a4, void *a5) {
    g_sc_hits++;
    g_sc_a0 = a0; g_sc_a1 = a1; g_sc_a2 = a2;
    if (g_orig_sched) g_orig_sched(a0, a1, a2, a3, a4, a5);
}

// ================= 广告跳过（v0.35） =================
// AdsPlatformHelper::TryShow(AdsShowType, Action, Action, Action, Action, string, int)
// 观测：记录 8 个入参里哪些是 System.Action 委托 + 方法名
// adskip=1：不播广告，直接 invoke 第一个委托（成功回调待定序）
static const MethodInfo *mi_tryshow = NULL;
static void (*g_orig_tryshow)(void*,void*,void*,void*,void*,void*,void*,void*) = NULL;
static volatile int g_adskip = 0;   // 观测模式：只记录
static volatile unsigned long g_ad_hits = 0;
static volatile unsigned long g_ad_skip_ok = 0, g_ad_skip_fail = 0;
static volatile int g_ad_last_type = -1;
static volatile int g_ad_last_idx = -1;
static volatile int g_ad_force_idx = -1;   // >=0 时强制用这个下标
static char g_ad_names[8][128];
static void *g_ad_ptrs[8];
static volatile unsigned long g_ad_call_seq = 0;

typedef struct { void *klass; void *monitor; void *method_ptr; void *invoke_impl; void *target; const MethodInfo *method; } DelT;

static void *(*p_runtime_invoke)(const MethodInfo *, void *, void **, void **) = NULL;

static int is_delegate(void *p) {
    uintptr_t u = (uintptr_t)p;
    if (u < 0x100000000ULL || u > 0x1FFFFFFFFFFFULL) return 0;
    if (u & 7) return 0;
    void *k = *(void **)p;
    uintptr_t ku = (uintptr_t)k;
    if (ku < 0x100000000ULL || ku > 0x1FFFFFFFFFFFULL || (ku & 7)) return 0;
    const char *n = *(const char **)((char *)k + 0x10);
    if (!n) return 0;
    uintptr_t nu = (uintptr_t)n;
    if (nu < 0x100000000ULL || nu > 0x1FFFFFFFFFFFULL) return 0;
    if (!strcmp(n, "Action") || !strcmp(n, "MulticastDelegate") || !strcmp(n, "Delegate")) return 1;
    if (!strncmp(n, "Action`", 7)) return 1;
    return 0;
}

static int del_invoke(void *p) {
    DelT *d = (DelT *)p;
    if (!d->method) return -1;
    if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
    if (!p_runtime_invoke) return -2;
    void *exc = NULL;
    p_runtime_invoke(d->method, d->target, NULL, &exc);
    return exc ? -3 : 0;
}

static int pb_try_reward(int type);
static void h_tryshow(void *a0, void *a1, void *a2, void *a3, void *a4, void *a5, void *a6, void *a7) {
    g_ad_hits++;
    g_ad_call_seq++;
    void *args[8] = {a0,a1,a2,a3,a4,a5,a6,a7};
    int first = -1;
    for (int i = 0; i < 8; i++) {
        g_ad_ptrs[i] = args[i];
        g_ad_names[i][0] = 0;
        if (is_delegate(args[i])) {
            DelT *d = (DelT *)args[i];
            const char *n = (d->method && p_method_get_name) ? p_method_get_name(d->method) : "?";
            snprintf(g_ad_names[i], sizeof g_ad_names[i], "%s", n ? n : "?");
            if (first < 0) first = i;
        }
    }
    g_ad_last_type = (int)(intptr_t)a0;
    g_ad_last_idx = first;
    if ((int)(intptr_t)a0 == 4 && pb_try_reward(4)) {
        lg("ADS: type=4 intercepted -> PB reward");
        return;
    }
    if (g_ad_call_seq < 400) {
        void *lr = __builtin_return_address(0);
        lg("ADS: hit #%lu type=%d lrRVA=0x%llx a1=[%s] a2=[%s] a3=[%s] a4=[%s]",
           g_ad_call_seq, (int)(intptr_t)a0,
           (unsigned long long)((char *)lr - (char *)g_img_base),
           g_ad_names[1], g_ad_names[2], g_ad_names[3], g_ad_names[4]);
    }
    if (g_adskip) {
        int idx = (g_ad_force_idx >= 0) ? g_ad_force_idx : first;
        if (idx >= 0 && args[idx] && is_delegate(args[idx])) {
            if (del_invoke(args[idx]) == 0) g_ad_skip_ok++;
            else g_ad_skip_fail++;
            return;   // 不调原函数，不播广告
        }
        return;
    }
    if (g_orig_tryshow) g_orig_tryshow(a0,a1,a2,a3,a4,a5,a6,a7);
}

static int install_ads_hooks(void) {
    Il2CppClass *k = NULL;
    for (int i = 0; i < g_nimgs && !k; i++) k = p_class_from_name(g_imgs[i], "", "AdsPlatformHelper");
    if (!k) { lg("ADS: class not found"); return -1; }
    void *it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (n && !strcmp(n, "TryShow")) { mi_tryshow = mi; break; }
    }
    if (!mi_tryshow) { lg("ADS: TryShow not found"); return -2; }
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) { lg("ADS: no MSHookFunction"); return -3; }
    ((MSHookFn)msh)(*(void **)mi_tryshow, (void *)h_tryshow, (void **)&g_orig_tryshow);
    lg("ADS: TryShow hooked fn=%p", *(void **)mi_tryshow);
    return 0;
}

// ================= 每日商店：直接发奖（v0.37） =================
// ShopDailyStoreOneCtrl.OnExchangeClick -> 直接调 RequestAdReward，跳过广告
static const MethodInfo *mi_oe = NULL, *mi_reward = NULL;
static void (*g_orig_oe)(void *) = NULL;
static volatile int g_adreward = 1;   // 默认开启：商店看广告 -> 直接发奖
static volatile unsigned long g_oe_hits = 0, g_rw_ok = 0, g_rw_fail = 0;

static void h_oe(void *self) {
    g_oe_hits++;
    lg("RW: oe hit #%lu self=%p skip=%d", g_oe_hits, self, g_adreward);
    if (g_adreward && mi_reward && self) {
        *(volatile unsigned char *)((char *)self + 0xbe) = 1;  // _isAdRewardGet
        *(volatile unsigned char *)((char *)self + 0xbf) = 1;  // _isAdClose
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        if (p_runtime_invoke) {
            void *exc = NULL;
            p_runtime_invoke(mi_reward, self, NULL, &exc);
            if (exc) g_rw_fail++; else g_rw_ok++;
            lg("RW: reward exc=%p ok=%lu fail=%lu", exc, g_rw_ok, g_rw_fail);
            return;
        }
    }
    if (g_orig_oe) g_orig_oe(self);
}

static int install_reward_hook(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "ShopDailyStoreOneCtrl");
    if (!k) { lg("RW: class not found"); return -1; }
    void *it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (!n) continue;
        if (!strcmp(n, "OnExchangeClick")) mi_oe = mi;
        else if (!strcmp(n, "RequestAdReward")) mi_reward = mi;
    }
    if (!mi_oe || !mi_reward) { lg("RW: missing oe=%p rw=%p", (void*)mi_oe, (void*)mi_reward); return -2; }
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)mi_oe, (void *)h_oe, (void **)&g_orig_oe);
    lg("RW: hooked oe=%p reward=%p", *(void **)mi_oe, *(void **)mi_reward);
    return 0;
}

// ================= 补给箱：eAd -> eFree（v0.38） =================
// ShopUpBoxBase.RequestOpenNormalBox(ShopBoxType, ShopCostType, OpenRewardType)
// ShopCostType: eAd=0, eKey=1, eDiamond=2, eFree=3
static const MethodInfo *mi_ronb = NULL;
static void (*g_orig_ronb)(void *, int, int, int) = NULL;
static volatile int g_boxfree = 0;   // 不改写 eAd：服务端只认原参数
static volatile unsigned long g_box_hits = 0, g_box_conv = 0;

static void h_ronb(void *self, int a1, int a2, int a3) {
    g_box_hits++;
    int orig = a2;
    if (g_boxfree && a2 == 0) { a2 = 3; g_box_conv++; }
    lg("BOX: #%lu self=%p boxType=%d cost=%d->%d reward=%d", g_box_hits, self, a1, orig, a2, a3);
    if (g_orig_ronb) g_orig_ronb(self, a1, a2, a3);
}

static int install_box_hook(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "ShopUpBoxBase");
    if (!k) { lg("BOX: class not found"); return -1; }
    void *it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (n && !strcmp(n, "RequestOpenNormalBox")) { mi_ronb = mi; break; }
    }
    if (!mi_ronb) { lg("BOX: method missing"); return -2; }
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)mi_ronb, (void *)h_ronb, (void **)&g_orig_ronb);
    lg("BOX: hooked fn=%p", *(void **)mi_ronb);
    return 0;
}

// ================= 补给箱广告开箱（v0.39） =================
// ShopDiamondBoxSmallCtrl(0xf4/0xf5) / LargeCtrl(0xe4/0xe5) .OnAdBtnClick -> RequestAdReward
static const MethodInfo *mi_sm_ad = NULL, *mi_sm_rw = NULL;
static const MethodInfo *mi_lg_ad = NULL, *mi_lg_rw = NULL;
static void (*g_orig_sm_ad)(void *) = NULL;
static void (*g_orig_lg_ad)(void *) = NULL;
static volatile int g_boxad = 1;
static volatile unsigned long g_ba_small = 0, g_ba_large = 0, g_ba_ok = 0, g_ba_fail = 0;

static void h_sm_ad(void *self) {
    g_ba_small++;
    if (g_boxad && self && mi_sm_rw) {
        *(volatile uint32_t *)((char *)self + 0xf0) = 999;       // remainTimes
        *(volatile unsigned char *)((char *)self + 0xf4) = 1;  // _isAdRewardGet
        *(volatile unsigned char *)((char *)self + 0xf5) = 1;  // _isAdClose
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        void *exc = NULL;
        p_runtime_invoke(mi_sm_rw, self, NULL, &exc);
        if (exc) g_ba_fail++; else g_ba_ok++;
        lg("BOXAD: small #%lu exc=%p ok=%lu fail=%lu", g_ba_small, exc, g_ba_ok, g_ba_fail);
        return;
    }
    if (g_orig_sm_ad) g_orig_sm_ad(self);
}

static void h_lg_ad(void *self) {
    g_ba_large++;
    if (g_boxad && self && mi_lg_rw) {
        *(volatile uint32_t *)((char *)self + 0xe0) = 999;       // remainTimes
        *(volatile unsigned char *)((char *)self + 0xe4) = 1;
        *(volatile unsigned char *)((char *)self + 0xe5) = 1;
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        void *exc = NULL;
        p_runtime_invoke(mi_lg_rw, self, NULL, &exc);
        if (exc) g_ba_fail++; else g_ba_ok++;
        lg("BOXAD: large #%lu exc=%p ok=%lu fail=%lu", g_ba_large, exc, g_ba_ok, g_ba_fail);
        return;
    }
    if (g_orig_lg_ad) g_orig_lg_ad(self);
}

static void grab2(Il2CppClass *k, const char *adn, const char *rwn,
                  const MethodInfo **ad, const MethodInfo **rw) {
    void *it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (!n) continue;
        if (!strcmp(n, adn)) *ad = mi;
        else if (!strcmp(n, rwn)) *rw = mi;
    }
}

static int install_boxad_hooks(void) {
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -1;
    MSHookFn fn = (MSHookFn)msh;
    Il2CppClass *ks = p_class_from_name(g_cs, "Survivor.UI", "ShopDiamondBoxSmallCtrl");
    Il2CppClass *kl = p_class_from_name(g_cs, "Survivor.UI", "ShopDiamondBoxLargeCtrl");
    if (ks) {
        grab2(ks, "OnAdBtnClick", "RequestAdReward", &mi_sm_ad, &mi_sm_rw);
        if (mi_sm_ad && mi_sm_rw) {
            fn(*(void **)mi_sm_ad, (void *)h_sm_ad, (void **)&g_orig_sm_ad);
            lg("BOXAD: small hooked ad=%p rw=%p", *(void **)mi_sm_ad, *(void **)mi_sm_rw);
        } else lg("BOXAD: small missing ad=%p rw=%p", (void*)mi_sm_ad, (void*)mi_sm_rw);
    }
    if (kl) {
        grab2(kl, "OnAdBtnClick", "RequestAdReward", &mi_lg_ad, &mi_lg_rw);
        if (mi_lg_ad && mi_lg_rw) {
            fn(*(void **)mi_lg_ad, (void *)h_lg_ad, (void **)&g_orig_lg_ad);
            lg("BOXAD: large hooked ad=%p rw=%p", *(void **)mi_lg_ad, *(void **)mi_lg_rw);
        } else lg("BOXAD: large missing ad=%p rw=%p", (void*)mi_lg_ad, (void*)mi_lg_rw);
    }
    return 0;
}

// ================= 快速巡逻/快速收益：直发奖（v0.41） =================
// QuickEarningsUIPanelCtrl.AdClick -> RequestAdReward（字段偏移按名动态取）
static Il2CppClass *g_gen_k = NULL;
static int g_gen_rw = -1, g_gen_cl = -1, g_gen_rm = -1;
static const MethodInfo *g_gen_mi = NULL;
static void (*g_orig_gen)(void *) = NULL;
static volatile int g_gen_on = 1;
static volatile unsigned long g_gen_hits = 0, g_gen_ok = 0, g_gen_fail = 0;

static void h_gen(void *self) {
    g_gen_hits++;
    if (g_gen_on && self && g_gen_mi && g_gen_rw >= 0 && g_gen_cl >= 0) {
        if (g_gen_rm >= 0) *(volatile uint32_t *)((char *)self + g_gen_rm) = 999;
        *(volatile unsigned char *)((char *)self + g_gen_rw) = 1;
        *(volatile unsigned char *)((char *)self + g_gen_cl) = 1;
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        void *exc = NULL;
        p_runtime_invoke(g_gen_mi, self, NULL, &exc);
        if (exc) g_gen_fail++; else g_gen_ok++;
        lg("GENAD: hit #%lu exc=%p ok=%lu fail=%lu", g_gen_hits, exc, g_gen_ok, g_gen_fail);
        return;
    }
    if (g_orig_gen) g_orig_gen(self);
}

static int install_generic_ad(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "QuickEarningsUIPanelCtrl");
    if (!k) { lg("GENAD: class not found"); return -1; }
    g_gen_k = k;
    void *it = NULL; FieldInfo *fi;
    while ((fi = p_class_get_fields(k, &it))) {
        const char *n = p_field_get_name(fi);
        if (!n) continue;
        if (!strcmp(n, "_isAdRewardGet")) g_gen_rw = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "_isAdClose")) g_gen_cl = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "remainTimes")) g_gen_rm = (int)p_field_get_offset(fi);
    }
    const MethodInfo *ad = NULL, *rw = NULL;
    it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (!n) continue;
        int na = p_method_get_param_count ? p_method_get_param_count(mi) : 0;
        if (!strcmp(n, "AdClick") && na == 0) ad = mi;
        else if (!strcmp(n, "RequestAdReward")) rw = mi;
    }
    if (!ad || !rw) { lg("GENAD: methods ad=%p rw=%p", (void *)ad, (void *)rw); return -2; }
    g_gen_mi = rw;
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)ad, (void *)h_gen, (void **)&g_orig_gen);
    lg("GENAD: hooked fn=%p rw=%p rwOff=%d clOff=%d rmOff=%d", *(void **)ad, *(void **)rw, g_gen_rw, g_gen_cl, g_gen_rm);
    return 0;
}

// ================= 商店金币（钻石换金币）直发奖（v0.42） =================
static Il2CppClass *g_d2c_k = NULL;
static int g_d2c_rw = -1, g_d2c_cl = -1, g_d2c_rm = -1;
static const MethodInfo *g_d2c_mi = NULL;
static void (*g_orig_d2c)(void *) = NULL;
static volatile unsigned long g_d2c_hits = 0, g_d2c_ok = 0, g_d2c_fail = 0;

static void h_d2c(void *self) {
    g_d2c_hits++;
    if (self && g_d2c_mi && g_d2c_rw >= 0 && g_d2c_cl >= 0) {
        if (g_d2c_rm >= 0) *(volatile uint32_t *)((char *)self + g_d2c_rm) = 999;
        *(volatile unsigned char *)((char *)self + g_d2c_rw) = 1;
        *(volatile unsigned char *)((char *)self + g_d2c_cl) = 1;
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        void *exc = NULL;
        p_runtime_invoke(g_d2c_mi, self, NULL, &exc);
        if (exc) g_d2c_fail++; else g_d2c_ok++;
        lg("D2C: hit #%lu exc=%p ok=%lu fail=%lu", g_d2c_hits, exc, g_d2c_ok, g_d2c_fail);
        return;
    }
    if (g_orig_d2c) g_orig_d2c(self);
}

static int install_d2c_ad(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "DiamondToCoinOneCtrl");
    if (!k) { lg("D2C: class not found"); return -1; }
    g_d2c_k = k;
    void *it = NULL; FieldInfo *fi;
    while ((fi = p_class_get_fields(k, &it))) {
        const char *n = p_field_get_name(fi);
        if (!n) continue;
        if (!strcmp(n, "_isAdRewardGet")) g_d2c_rw = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "_isAdClose")) g_d2c_cl = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "remainTimes")) g_d2c_rm = (int)p_field_get_offset(fi);
    }
    const MethodInfo *ad = NULL, *ad_ex = NULL, *rw = NULL;
    it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (!n) continue;
        int na = p_method_get_param_count ? p_method_get_param_count(mi) : 0;
        if (!strcmp(n, "OnAdClick") && na == 0) ad = mi;           // 优先广告入口
        else if (!strcmp(n, "OnExchangeClick") && na == 0) ad_ex = mi;
        else if (!strcmp(n, "RequestAdReward")) rw = mi;
    }
    if (!ad) ad = ad_ex;
    if (!ad || !rw) { lg("D2C: methods ad=%p rw=%p", (void *)ad, (void *)rw); return -2; }
    g_d2c_mi = rw;
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)ad, (void *)h_d2c, (void **)&g_orig_d2c);
    lg("D2C: hooked fn=%p rw=%p rwOff=%d clOff=%d rmOff=%d", *(void **)ad, *(void **)rw, g_d2c_rw, g_d2c_cl, g_d2c_rm);
    return 0;
}

// ================= 日/周/月礼包：直发奖（v0.43） =================
static Il2CppClass *g_gift_k = NULL;
static int g_gift_rw = -1, g_gift_cl = -1;
static const MethodInfo *g_gift_mi = NULL;
static void (*g_orig_gift)(void *, void *, void *) = NULL;
static volatile unsigned long g_gift_hits = 0, g_gift_ok = 0, g_gift_fail = 0;
static char g_gift_click[64] = {0};

static void h_gift(void *self, void *a1, void *a2) {
    g_gift_hits++;
    if (self && g_gift_mi && g_gift_rw >= 0 && g_gift_cl >= 0) {
        *(volatile unsigned char *)((char *)self + g_gift_rw) = 1;
        *(volatile unsigned char *)((char *)self + g_gift_cl) = 1;
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        void *exc = NULL;
        p_runtime_invoke(g_gift_mi, self, NULL, &exc);
        if (exc) g_gift_fail++; else g_gift_ok++;
        lg("GIFT: hit #%lu exc=%p ok=%lu fail=%lu", g_gift_hits, exc, g_gift_ok, g_gift_fail);
        return;
    }
    if (g_orig_gift) g_orig_gift(self, a1, a2);
}

static int install_gift_ad(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "MonthGiftPackItemCtrl");
    if (!k) { lg("GIFT: class not found"); return -1; }
    g_gift_k = k;
    void *it = NULL; FieldInfo *fi;
    while ((fi = p_class_get_fields(k, &it))) {
        const char *n = p_field_get_name(fi);
        if (!n) continue;
        if (!strcmp(n, "_isAdRewardGet")) g_gift_rw = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "_isAdClose")) g_gift_cl = (int)p_field_get_offset(fi);
    }
    const MethodInfo *ad = NULL, *alt1 = NULL, *alt2 = NULL, *rw = NULL;
    it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (!n) continue;
        int na = p_method_get_param_count ? p_method_get_param_count(mi) : 0;
        if (!strcmp(n, "RequestAdReward")) rw = mi;
        else if ((!strcmp(n, "onClickAd") || !strcmp(n, "OnAdClick")) && na == 0) ad = mi;
        else if (!strcmp(n, "OnAdBtnClicked") && na == 0) alt1 = mi;
        else if (!strcmp(n, "OnClickPurchaseInner")) alt2 = mi;
    }
    const MethodInfo *use = ad ? ad : (alt1 ? alt1 : alt2);
    const char *un = ad ? "OnAdClick" : (alt1 ? "OnAdBtnClicked" : (alt2 ? "OnClickPurchaseInner" : "none"));
    if (!use || !rw) { lg("GIFT: missing use=%p rw=%p", (void *)use, (void *)rw); return -2; }
    g_gift_mi = rw;
    snprintf(g_gift_click, sizeof g_gift_click, "%s", un);
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)use, (void *)h_gift, (void **)&g_orig_gift);
    lg("GIFT: hooked %s fn=%p rw=%p rwOff=%d clOff=%d", un, *(void **)use, *(void **)rw, g_gift_rw, g_gift_cl);
    return 0;
}

// ================= 格子铺特惠：直发奖（v0.44） =================
static Il2CppClass *g_so_k = NULL;
static int g_so_rw = -1, g_so_cl = -1;
static const MethodInfo *g_so_mi = NULL;
static void (*g_orig_so)(void *) = NULL;
static volatile unsigned long g_so_hits = 0, g_so_ok = 0, g_so_fail = 0;

static void h_so(void *self) {
    g_so_hits++;
    if (self && g_so_mi && g_so_rw >= 0 && g_so_cl >= 0) {
        *(volatile unsigned char *)((char *)self + g_so_rw) = 1;
        *(volatile unsigned char *)((char *)self + g_so_cl) = 1;
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        void *exc = NULL;
        p_runtime_invoke(g_so_mi, self, NULL, &exc);
        if (exc) g_so_fail++; else g_so_ok++;
        lg("SO: hit #%lu exc=%p ok=%lu fail=%lu", g_so_hits, exc, g_so_ok, g_so_fail);
        return;
    }
    if (g_orig_so) g_orig_so(self);
}

static int install_special_offer_ad(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "", "SpecialOfferGiftPageItem");
    if (!k) k = p_class_from_name(g_cs, "Survivor.UI", "SpecialOfferGiftPageItem");
    if (!k) { lg("SO: class not found"); return -1; }
    g_so_k = k;
    void *it = NULL; FieldInfo *fi;
    while ((fi = p_class_get_fields(k, &it))) {
        const char *n = p_field_get_name(fi);
        if (!n) continue;
        if (!strcmp(n, "_isAdRewardGet")) g_so_rw = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "_isAdClose")) g_so_cl = (int)p_field_get_offset(fi);
    }
    const MethodInfo *ad = NULL, *rw = NULL;
    it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (!n) continue;
        int na = p_method_get_param_count ? p_method_get_param_count(mi) : 0;
        if (!strcmp(n, "RequestAdReward")) rw = mi;
        else if ((!strcmp(n, "OnAdBtnClicked") || !strcmp(n, "onClickAd") || !strcmp(n, "OnAdClick")) && na == 0) ad = mi;
    }
    if (!ad || !rw) { lg("SO: methods ad=%p rw=%p", (void *)ad, (void *)rw); return -2; }
    g_so_mi = rw;
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)ad, (void *)h_so, (void **)&g_orig_so);
    lg("SO: hooked fn=%p rw=%p rwOff=%d clOff=%d", *(void **)ad, *(void **)rw, g_so_rw, g_so_cl);
    return 0;
}

// ================= 节日礼包/格子铺：直发奖（v0.45） =================
static Il2CppClass *g_fg_k = NULL;
static int g_fg_rw = -1, g_fg_cl = -1, g_fg_rm = -1;
static const MethodInfo *g_fg_mi = NULL;
static void (*g_orig_fg)(void *) = NULL;
static volatile unsigned long g_fg_hits = 0, g_fg_ok = 0, g_fg_fail = 0;

static void h_fg(void *self) {
    g_fg_hits++;
    if (self && g_fg_mi && g_fg_rw >= 0 && g_fg_cl >= 0) {
        if (g_fg_rm >= 0) *(volatile uint32_t *)((char *)self + g_fg_rm) = 999;
        *(volatile unsigned char *)((char *)self + g_fg_rw) = 1;
        *(volatile unsigned char *)((char *)self + g_fg_cl) = 1;
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        void *exc = NULL;
        p_runtime_invoke(g_fg_mi, self, NULL, &exc);
        if (exc) g_fg_fail++; else g_fg_ok++;
        lg("FG: hit #%lu exc=%p ok=%lu fail=%lu", g_fg_hits, exc, g_fg_ok, g_fg_fail);
        return;
    }
    if (g_orig_fg) g_orig_fg(self);
}

static int install_festival_ad(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "FestivalGiftItemCellCtrl");
    if (!k) { lg("FG: class not found"); return -1; }
    g_fg_k = k;
    void *it = NULL; FieldInfo *fi;
    while ((fi = p_class_get_fields(k, &it))) {
        const char *n = p_field_get_name(fi);
        if (!n) continue;
        if (!strcmp(n, "_isAdRewardGet")) g_fg_rw = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "_isAdClose")) g_fg_cl = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "remainTimes")) g_fg_rm = (int)p_field_get_offset(fi);
    }
    const MethodInfo *ad = NULL, *rw = NULL;
    it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (!n) continue;
        int na = p_method_get_param_count ? p_method_get_param_count(mi) : 0;
        if (!strcmp(n, "RequestAdReward")) rw = mi;
        else if ((!strcmp(n, "OnAdsButtonClick") || !strcmp(n, "OnAdBtnClicked")) && na == 0) ad = mi;
    }
    if (!ad || !rw) { lg("FG: methods ad=%p rw=%p", (void *)ad, (void *)rw); return -2; }
    g_fg_mi = rw;
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)ad, (void *)h_fg, (void **)&g_orig_fg);
    lg("FG: hooked fn=%p rw=%p rwOff=%d clOff=%d rmOff=%d", *(void **)ad, *(void **)rw, g_fg_rw, g_fg_cl, g_fg_rm);
    return 0;
}

// ================= 体力购买：直发奖（v0.46） =================
static Il2CppClass *g_pb_k = NULL;
static int g_pb_rw = -1, g_pb_cl = -1;
static const MethodInfo *g_pb_mi = NULL;
static volatile unsigned long g_pb_hits = 0, g_pb_ok = 0, g_pb_fail = 0;
static volatile int g_pb_hooked = 0;

static void h_pb(void *self, void *a1, void *a2) {
    g_pb_hits++;
    if (self && g_pb_mi && g_pb_rw >= 0 && g_pb_cl >= 0) {
        *(volatile unsigned char *)((char *)self + g_pb_rw) = 1;
        *(volatile unsigned char *)((char *)self + g_pb_cl) = 1;
        if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
        void *exc = NULL;
        p_runtime_invoke(g_pb_mi, self, NULL, &exc);
        if (exc) g_pb_fail++; else g_pb_ok++;
        lg("PB: hit #%lu exc=%p ok=%lu fail=%lu", g_pb_hits, exc, g_pb_ok, g_pb_fail);
        return;
    }
}

static void *g_pb_self = NULL;
static unsigned int g_pb_handle = 0;
static void (*g_orig_pb_init)(void *) = NULL;

/* 原型留空：OnClose 可能带参数，原样透传 */
static void (*g_orig_pb_close)() = NULL;

/* IL2CPP GC handle：对象被 GC 移动/回收后 get_target 返回 NULL，从根上消除悬空写 */
static void *(*p_gch_new)(void *, int) = NULL;
static void *(*p_gch_target)(unsigned int) = NULL;
static void  (*p_gch_free)(unsigned int) = NULL;

static void pb_gch_init(void) {
    if (p_gch_new || p_gch_target) return;
    p_gch_new    = dlsym(RTLD_DEF, "il2cpp_gchandle_new");
    p_gch_target = dlsym(RTLD_DEF, "il2cpp_gchandle_get_target");
    p_gch_free   = dlsym(RTLD_DEF, "il2cpp_gchandle_free");
    if (!p_gch_new)    p_gch_new    = dlsym(RTLD_DEF, "il2cpp_gchandle_new_v2");
    if (!p_gch_target) p_gch_target = dlsym(RTLD_DEF, "il2cpp_gchandle_get_target_v2");
    if (!p_gch_free)   p_gch_free   = dlsym(RTLD_DEF, "il2cpp_gchandle_free_v2");
    lg("PB: gch new=%p target=%p free=%p", p_gch_new, p_gch_target, p_gch_free);
}

static void h_pb_init(void *self) {
    pb_gch_init();
    g_pb_self = self;
    if (p_gch_new) {
        if (g_pb_handle && p_gch_free) p_gch_free(g_pb_handle);
        g_pb_handle = (unsigned int)(uintptr_t)p_gch_new(self, 0);
    }
    lg("PB: OnInit captured self=%p klass=%p gch=%u", self, self ? *(void **)self : NULL, g_pb_handle);
    if (g_orig_pb_init) g_orig_pb_init(self);
}

static void h_pb_close(void *self, void *a1, void *a2) {
    if (g_pb_handle && p_gch_free) { p_gch_free(g_pb_handle); g_pb_handle = 0; }
    if (g_pb_self == self) g_pb_self = NULL;
    lg("PB: self cleared on close self=%p", self);
    if (g_orig_pb_close) g_orig_pb_close(self, a1, a2);
}

static int pb_try_reward(int type) {
    if (type != 4) return 0;
    void *obj = NULL;
    if (p_gch_target && g_pb_handle) obj = p_gch_target(g_pb_handle);
    if (!obj) obj = g_pb_self;              /* 无 gchandle 时回退到裸指针 */
    if (!obj) { lg("PB: try no self"); return 0; }
    uintptr_t pu = (uintptr_t)obj;
    if (pu < 0x100000000ULL || pu > 0x1FFFFFFFFFFFULL || (pu & 7)) { g_pb_self = NULL; return 0; }
    if (!g_pb_mi) { lg("PB: try no rw"); return 0; }
    if (*(void **)obj != g_pb_k) {
        lg("PB: try klass mismatch self=%p k=%p want=%p", obj, *(void **)obj, g_pb_k);
        return 0;
    }
    *(volatile unsigned char *)((char *)obj + g_pb_rw) = 1;
    *(volatile unsigned char *)((char *)obj + g_pb_cl) = 1;
    if (!p_runtime_invoke) p_runtime_invoke = dlsym(RTLD_DEF, "il2cpp_runtime_invoke");
    void *exc = NULL;
    p_runtime_invoke(g_pb_mi, obj, NULL, &exc);
    if (exc) g_pb_fail++; else g_pb_ok++;
    lg("PB: via tryshow exc=%p ok=%lu fail=%lu", exc, g_pb_ok, g_pb_fail);
    return 1;
}

static int install_powerbuy_ad(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "PowerBuyUICtrl");
    if (!k) { lg("PB: class not found"); return -1; }
    g_pb_k = k;
    void *it = NULL; FieldInfo *fi;
    while ((fi = p_class_get_fields(k, &it))) {
        const char *n = p_field_get_name(fi);
        if (!n) continue;
        if (!strcmp(n, "_isAdRewardGet")) g_pb_rw = (int)p_field_get_offset(fi);
        else if (!strcmp(n, "_isAdClose")) g_pb_cl = (int)p_field_get_offset(fi);
    }
    const MethodInfo *m1 = NULL, *m2 = NULL, *m3 = NULL, *rw = NULL, *mi_init = NULL, *mi_close = NULL;
    it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (!n) continue;
        if (!strcmp(n, "RequestAdReward")) rw = mi;
        else if (!strcmp(n, "OnInit") && p_method_get_param_count(mi) == 0) mi_init = mi;
        else if (!strcmp(n, "OnClose")) mi_close = mi;
        else if (!strcmp(n, "OnAdSure")) m1 = mi;
        else if (!strcmp(n, "OnPowerBuyAdSure")) m2 = mi;
        else if (!strcmp(n, "OnPowerBuySure")) m3 = mi;
    }
    if (!rw) { lg("PB: no RequestAdReward"); return -2; }
    g_pb_mi = rw;
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    MSHookFn fn = (MSHookFn)msh;
    int n = 0;
    if (mi_init) { fn(*(void **)mi_init, (void *)h_pb_init, (void **)&g_orig_pb_init); n++; }
    if (mi_close) { fn(*(void **)mi_close, (void *)h_pb_close, (void **)&g_orig_pb_close); n++; }
    (void)m1; (void)m2; (void)m3;   // 按钮逻辑保持原生，只在 TryShow 处拦截
    g_pb_hooked = n;
    lg("PB: hooked %d methods rw=%p rwOff=%d clOff=%d", n, *(void **)rw, g_pb_rw, g_pb_cl);
    return 0;
}

// ================= 英雄属性（v0.47 观测版） =================
static const MethodInfo *mi_setstats = NULL;
static void (*g_orig_setstats)(void *, void *) = NULL;
static volatile unsigned long g_ss_hits = 0;

static volatile int g_stats_write = 0;   // 默认关闭，只观测

static const char *fmt_f(const unsigned char *b, int n) {
    static __thread char buf[64];
    float f = *(const float *)b;
    snprintf(buf, sizeof buf, "%.3f", (double)f);
    return buf;
}

static void h_setstats(void *a0, void *a1) {
    g_ss_hits++;
    if (g_ss_hits <= 8 && a0 && a1) {
        lg("SS#%lu a0=%p ap=%s ap+4=%s bs=%s bs+4=%s bs+5=%s",
           g_ss_hits, a0,
           fmt_f((const unsigned char *)a0 + 0x54, 4),
           fmt_f((const unsigned char *)a0 + 0x58, 4),
           fmt_f((const unsigned char *)a1 + 0x54, 4),
           fmt_f((const unsigned char *)a1 + 0x58, 4),
           fmt_f((const unsigned char *)a1 + 0x5c, 4));
    }
    if (g_stats_write && a1) {
        *(float *)((char *)a1 + 0x54) = 50000.0f;
    }
    if (g_orig_setstats) g_orig_setstats(a0, a1);
}

static int install_stats_hook(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.Game", "ObscuredCombatHeroEcsStats");
    if (!k) { lg("SS: class not found"); return -1; }
    void *it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (n && !strcmp(n, "SetStats")) { mi_setstats = mi; break; }
    }
    if (!mi_setstats) { lg("SS: SetStats not found"); return -2; }
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)mi_setstats, (void *)h_setstats, (void **)&g_orig_setstats);
    lg("SS: hooked fn=%p", *(void **)mi_setstats);
    return 0;
}

// ================= 宠物小箱子 / 装备箱（v0.21） =================
static Il2CppClass *g_pet_k = NULL;
static MethodInfo  *g_pet_mi = NULL;
static void (*g_orig_pet_open)(int, unsigned int, int) = NULL;
static volatile unsigned long g_pet_hits = 0;
static volatile int g_pet_on = 1;

/* OnRequestOpenBox 是静态方法：x0=BoxOpenType（不是 self） */
static void h_pet_open(int boxType, unsigned int count, int costType) {
    g_pet_hits++;
    int orig = costType;
    if (g_pet_on && costType == 0) costType = 3;   /* eAd -> eFree */
    lg("PET: box=%d cnt=%u cost=%d->%d", boxType, (unsigned)count, orig, costType);
    if (g_orig_pet_open) g_orig_pet_open(boxType, count, costType);
}

static int install_pet_hook(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "PetSmallBoxUtil");
    if (!k) { lg("PET: class not found"); return -1; }
    g_pet_k = k;
    void *it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (n && !strcmp(n, "OnRequestOpenBox")) { g_pet_mi = mi; break; }
    }
    if (!g_pet_mi) { lg("PET: method not found"); return -2; }
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)g_pet_mi, (void *)h_pet_open, (void **)&g_orig_pet_open);
    lg("PET: hooked fn=%p", *(void **)g_pet_mi);
    return 0;
}

// 装备箱：只观测，先拿真实参数
static MethodInfo *g_acc_mi = NULL;
static void (*g_orig_acc)(void *, unsigned int, int, int, int, void *, void *, int, int) = NULL;
static volatile unsigned long g_acc_hits = 0;
static volatile int g_acc_on = 1;

static void h_acc(void *self, unsigned int a0, int boxType, int rewardType, int costType,
                  void *a4, void *a5, int a6, int a7) {
    g_acc_hits++;
    int orig = costType;
    if (g_acc_on && costType == 0) costType = 3;   /* eAd -> eFree */
    if (g_acc_hits <= 8)
        lg("ACC: a0=%u box=%d rw=%d cost=%d->%d b1=%d b2=%d self=%p", a0, boxType, rewardType, orig, costType, a6, a7, self);
    if (g_orig_acc) g_orig_acc(self, a0, boxType, rewardType, costType, a4, a5, a6, a7);
}

static int install_acc_hook(void) {
    Il2CppClass *k = p_class_from_name(g_cs, "Survivor.UI", "ShopUpBoxBase");
    if (!k) { lg("ACC: class not found"); return -1; }
    void *it = NULL; const MethodInfo *mi;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        if (n && !strcmp(n, "RequestOpenAccessoryBox")) { g_acc_mi = mi; break; }
    }
    if (!g_acc_mi) { lg("ACC: method not found"); return -2; }
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) return -3;
    ((MSHookFn)msh)(*(void **)g_acc_mi, (void *)h_acc, (void **)&g_orig_acc);
    lg("ACC: hooked fn=%p", *(void **)g_acc_mi);
    return 0;
}

// ================= A1: 打洞地址安全性判定（v0.47） =================
// 5.4.1 重编译后 UnityFramework 全部函数 RVA 前移约 +0xA2D4~+0x10E98，
// install_god_hooks 里的 5 个硬编码 RVA 在新版本上落进别人函数中部。
// 在函数中部写 16 字节跳转（ldr x16,#8 / br x16 / .quad handler）会捅穿邻居，
// 被误伤的代码路径跳进我们的 handler，再经 ElleKit 的 orig 页执行 → SIGBUS。
// 判定：首指令是 adrp/adr/bl/blr/cbz/stur/ldur 或前后三条同目标 b（跳转表）→ 拒绝。
// 交叉验证：5.4.0 的 5 个落点（mov 桩 + stp d*,d* 序言）全部放行；
//           5.4.1 的 5 个错误落点（b 连桩 / stur / adrp / adrp / bl）全部拒绝。
static uint32_t god_rd32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }

static int god_addr_ok(void *uf, unsigned long rva, int needMov) {
    unsigned char *p;
    uint32_t a, m, n;
    if (!uf || rva < 0x4000 || rva >= 0x0E290000UL) return 0;
    p = (unsigned char *)uf + rva;
    a = god_rd32(p); m = god_rd32(p - 4); n = god_rd32(p + 4);

    // f0(CombatHero.OnUpdate) 的真身是 mov x1,#imm 参数桩。
    // 跳转表里的 b 指令目标偏移各不相同，用"编码相同"判不出来，必须认 mov。
    if (needMov) {
        if ((a & 0xFFE0001Fu) == 0xD2800001u) return 1;   // mov x1, #imm
        if ((a & 0xFFE0001Fu) == 0x52800001u) return 1;   // mov w1, #imm
        return 0;
    }

    if ((a & 0xFC000000u) == 0x14000000u && a == m && a == n) return 0;  // 跳转表/padding
    if ((a & 0x9F000000u) == 0x90000000u) return 0;                      // adrp
    if ((a & 0x1F000000u) == 0x10000000u) return 0;                      // adr
    if ((a & 0xFC000000u) == 0x94000000u) return 0;                      // bl
    if ((a & 0xFFFFFC1Fu) == 0xD63F0000u) return 0;                      // blr
    if ((a & 0x7E000000u) == 0x34000000u) return 0;                      // cbz/cbnz
    if ((a & 0x3B200C00u) == 0x38000000u) return 0;                      // stur/ldur
    return 1;
}

// ================= A3: 按名字兜底重挂（v0.49.1） =================
// 5.4.1 重编译后硬编码 RVA 失效，god_addr_ok() 会把危险落点拒掉。
// 拒掉之后用运行时符号查找把功能挂回去，类名由 scanm 实测得出：
//   HandleHpDamageTaken  -> Survivor.Game::SurvivalMechanismBase
//   GetValue             -> Survivor.Game::StatsGroup
//   CalculateCollectRange-> Survivor.Game::StatsGroup
// 只有 RVA 那条路失败（*orig 仍为 NULL）时才走这里，5.4.0 不受影响。
static void god_rebind_name(const char *ns, const char *cls, const char *mth, int wantArgs,
                            void *repl, void **orig, const char *tag) {
    Il2CppClass *k;
    void *it = NULL;
    const MethodInfo *mi;
    void *msh;
    int seen = 0;

    if (!orig || *orig) return;                 /* RVA 已成功，绝不重复挂 */
    if (!p_class_from_name || !p_class_get_methods) { lg("GODN %s: api missing", tag); return; }
    k = p_class_from_name(g_cs, ns, cls);
    if (!k) { lg("GODN %s: no class %s::%s", tag, ns, cls); return; }
    while ((mi = p_class_get_methods(k, &it))) {
        const char *n = p_method_get_name(mi);
        int na;
        if (!n || strcmp(n, mth)) continue;
        na = (p_method_get_param_count) ? p_method_get_param_count(mi) : -1;
        seen++;
        if (wantArgs >= 0 && na != wantArgs) { lg("GODN %s: skip %s::%s args=%d", tag, cls, mth, na); continue; }
        msh = dlsym(RTLD_DEF, "MSHookFunction");
        if (!msh) { lg("GODN %s: no MSHookFunction", tag); return; }
        ((MSHookFn)msh)(*(void **)mi, repl, orig);
        lg("GODN %s: %s::%s fn=%p args=%d seen=%d", tag, cls, mth, *(void **)mi, na, seen);
        return;
    }
    lg("GODN %s: miss %s::%s seen=%d", tag, cls, mth, seen);
}

// ================= 具名属性方法直改（v0.52） =================
// Survivor.Game::StatsGroup 的 0 参 getter，内部都走 GetValue(index)：
//   GetExpRate / GetGoldPlusRate / GetCritProb / GetCritValuePlus / GetSuperCritProb
// 直接 hook 方法本身比猜 index 精确，且不依赖 index 表。
// 全部 0 参 float 返回，不碰结构体 ABI，也不需要调 orig。
#define RATE_SLOTS 16
static volatile float g_rate_val[RATE_SLOTS];
static void *g_orig_rate[RATE_SLOTS];
static void *g_rate_fn[RATE_SLOTS];
static volatile int g_rate_on[RATE_SLOTS];   /* 1=该槽已启用覆盖 */

// 每个 handler：只有显式 rate 设过值才覆盖，否则调 orig 返回游戏原值。
// 不这么做的话，未启用的槽位会返回 0（= 生命上限 x0 / 移速 x0），直接破坏游戏。
typedef float (*RateOrigFn)(void *);
#define RATE_HANDLER(n) \
static float rt##n(void *s) { \
    if (!g_rate_on[n]) { \
        RateOrigFn f = (RateOrigFn)g_orig_rate[n]; \
        return f ? f(s) : 0.0f; \
    } \
    return g_rate_val[n]; \
}
RATE_HANDLER(1)  RATE_HANDLER(2)  RATE_HANDLER(3)
RATE_HANDLER(4)  RATE_HANDLER(5)  RATE_HANDLER(6)
RATE_HANDLER(7)  RATE_HANDLER(8)  RATE_HANDLER(9)
RATE_HANDLER(10) RATE_HANDLER(11) RATE_HANDLER(12)
RATE_HANDLER(13) RATE_HANDLER(14) RATE_HANDLER(15)

// 槽位表：序号 -> StatsGroup 方法名
//  1 经验  2 金币  3 暴击率  4 暴击伤害  5 超暴击
//  6 秒杀  7 CD倍率  8 CD缩减  9 生命上限倍率  10 拾取范围倍率
// 11 移速倍率  12 自动回血  13 濒死无敌  14 对Boss/精英增伤  15 全恢复
static const char *g_rate_name[RATE_SLOTS] = {
    "", "GetExpRate", "GetGoldPlusRate", "GetCritProb", "GetCritValuePlus", "GetSuperCritProb",
    "GetSeckillProb", "GetCdTimeRate", "GetCdTimeRateReduce", "GetMaxHpRate", "GetCollectRangeRate",
    "GetEntityMoveSpeedRate", "GetHpAutoRecoverPercent", "GetDyingInvincible",
    "GetApFinalAdditionPercent_BossElite", "GetAllRecoverUp"
};
static void *g_rate_repl[RATE_SLOTS] = {
    0, (void *)rt1, (void *)rt2, (void *)rt3, (void *)rt4, (void *)rt5,
    (void *)rt6, (void *)rt7, (void *)rt8, (void *)rt9, (void *)rt10,
    (void *)rt11, (void *)rt12, (void *)rt13, (void *)rt14, (void *)rt15
};

static int install_rate_hooks(void) {
    Il2CppClass *k;
    void *it = NULL;
    const MethodInfo *mi;
    MSHookFn msh;
    int i, n = 0;

    if (!p_class_from_name || !p_class_get_methods) return -1;
    if (!(msh = (MSHookFn)dlsym(RTLD_DEF, "MSHookFunction"))) return -2;
    k = p_class_from_name(g_cs, "Survivor.Game", "StatsGroup");
    if (!k) return -3;

    while ((mi = p_class_get_methods(k, &it))) {
        const char *nm = p_method_get_name(mi);
        int na;
        if (!nm) continue;
        na = p_method_get_param_count ? p_method_get_param_count(mi) : -1;
        if (na != 0) continue;
        for (i = 1; i < RATE_SLOTS; i++) {
            if (g_rate_fn[i]) continue;
            if (!g_rate_name[i] || !g_rate_name[i][0] || strcmp(nm, g_rate_name[i])) continue;
            msh(*(void **)mi, g_rate_repl[i], &g_orig_rate[i]);
            g_rate_fn[i] = *(void **)mi;
            n++;
        }
    }
    {
        int ok = 0;
        for (i = 1; i < RATE_SLOTS; i++) if (g_rate_fn[i]) ok++;
        lg("RATE: installed %d new, total %d/%d", n, ok, RATE_SLOTS - 1);
    }
    return n;
}

static void *g_orig_c1max = NULL;
static void *g_orig_c2max = NULL;
static volatile int g_c1max_on = 0;
static volatile int g_c2max_on = 0;
static int g_c1hits = 0, g_c2hits = 0;
static void *g_orig_c2only = NULL;
static volatile int g_c2only_on = 0;
static int g_c2only_hits = 0;
// 候选池过滤器：1=挡普通升级 2=挡解锁新技能 3=两者都挡
static void *g_orig_lvcnt = NULL;
static volatile int g_lvcnt = 0;      /* >0 = 强制升级选项数 */
static int g_lvcnt_hits = 0;
static void *g_orig_addlv = NULL;
static void *g_orig_addunlock = NULL;
static volatile int g_skfilter = 0;
static int g_skf_hits = 0;
static int install_chain_hooks(void);

// ================= 满配预设（v0.53） =================
// 进程启动时自动应用；状态写 danke_preset.txt 持久化（1=开，0=关）。
// 全部战斗内属性 + 经验；金币永不进入预设（会触发服务端数据异常检测）。
static int g_preset = 1;

static int preset_load(void) {
    char p[700];
    int v = 1;
    FILE *f;
    mkpath(p, sizeof p, "danke_preset.txt");
    f = fopen(p, "r");
    if (!f) return 1;
    if (fscanf(f, "%d", &v) != 1) v = 1;
    fclose(f);
    return v ? 1 : 0;
}

static void preset_save(int v) {
    char p[700];
    FILE *f;
    mkpath(p, sizeof p, "danke_preset.txt");
    f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "%d\n", v ? 1 : 0);
    fclose(f);
}

static void apply_preset(void) {
    install_rate_hooks();
    /* 经验 10x / 暴击率 100% / 暴击伤害 +500% / 秒杀 100% / CD 缩减 100% */
    g_rate_val[1] = 10.0f; g_rate_on[1] = 1;
    g_rate_val[3] = 1.0f;  g_rate_on[3] = 1;
    g_rate_val[4] = 5.0f;  g_rate_on[4] = 1;
    g_rate_val[6] = 1.0f;  g_rate_on[6] = 1;
    g_rate_val[8] = 1.0f;  g_rate_on[8] = 1;
    /* 生命加成 99（219000 血）/ 攻击加成 99 / 技能伤害 99 —— 均已面板实测 */
    g_f2_ovr[94] = 99.0f; g_f2_ovr_on[94] = 1;
    g_f2_ovr[93] = 99.0f; g_f2_ovr_on[93] = 1;
    g_f2_ovr[40] = 99.0f; g_f2_ovr_on[40] = 1;
    /* 技能链满级判定：不放进预设。
       原因：chain1 让所有技能恒判满级，长时间运行会进入"突破组合为空"界面死锁
       （实测卡在 03:39 不再推进）。需要进化的场合手动 `chain 1` 打开，
       并在进入突破界面时用 `chain 0` 关掉。 */
    install_chain_hooks();
    g_c1max_on = 0;
    g_c2max_on = 0;
    /* 基础开关 */
    g_god = 1;
    g_max = 1;
    g_range = 200.0f;
    lg("PRESET applied: rate=5 ovr=3 no-chain god=%d max=%d range=%.0f", g_god, g_max, (double)g_range);
}

static void clear_preset(void) {
    int i;
    for (i = 1; i < RATE_SLOTS; i++) { g_rate_val[i] = 0.0f; g_rate_on[i] = 0; }
    for (i = 0; i < 512; i++) g_f2_ovr_on[i] = 0;
    g_c1max_on = 0;
    g_c2max_on = 0;
    g_c2only_on = 0;
    g_skfilter = 0;
    g_lvcnt = 0;
    lg("PRESET cleared");
}

// ================= SkillSelectData.ctor 探针（v0.54） =================
static Il2CppClass *find_class(const char *spec);   /* 定义在后面，先声明 */
// 候选技能生成必经之路。只读打印，绝不写游戏内存。
// ctor(int,int,int,int,int,int, SkillStatusType, bool)
static void *g_orig_skctor = NULL;
static int g_skctor_on = 0;
static int g_skctor_hits = 0;

static void skctor(void *self, int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8) {
    if (g_skctor_on && g_skctor_hits < 200) {
        lg("SKCTOR #%d self=%p a=%d,%d,%d,%d,%d,%d st=%d b=%d",
           g_skctor_hits, self, a1, a2, a3, a4, a5, a6, a7, a8);
        g_skctor_hits++;
    }
    if (g_orig_skctor)
        ((void (*)(void *, int, int, int, int, int, int, int, int))g_orig_skctor)
            (self, a1, a2, a3, a4, a5, a6, a7, a8);
}

// ObscuredInt 12B: key@+0, hidden@+4, fake@+8，真值 = hidden ^ key
static int obf_int(void *base) {
    if (!base) return -1;
    return (*(int *)((char *)base + 4)) ^ (*(int *)((char *)base + 0));
}

static void *g_orig_sklv = NULL;
static int g_sklv_hits = 0;

static int sklv(void *self) {
    if (g_skctor_on && g_sklv_hits < 400) {
        int id  = obf_int((char *)self + 0x28);
        int ig  = obf_int((char *)self + 0x1c);
        int cl  = obf_int((char *)self + 0x34);
        int bi  = obf_int((char *)self + 0x40);
        int bidx= obf_int((char *)self + 0x4c);
        int st  = *(int *)((char *)self + 0x64);
        lg("SKLV #%d self=%p id=%d ig=%d cl=%d bi=%d bidx=%d st=%d",
           g_sklv_hits, self, id, ig, cl, bi, bidx, st);
        g_sklv_hits++;
    }
    if (g_orig_sklv) return ((int (*)(void *))g_orig_sklv)(self);
    return 0;
}

// ---- 链满级判定 hook（v0.55）----
// get_CurrentStatusIsChain1Max / Chain2Max 均为 0 参 bool，返回 1 即让游戏认为已满级/可进化

static int c1max(void *self) {
    if (g_c1max_on) { if (g_c1hits < 50) { lg("C1MAX #%d self=%p -> 1", g_c1hits, self); g_c1hits++; } return 1; }
    if (g_orig_c1max) return ((int (*)(void *))g_orig_c1max)(self);
    return 0;
}
static int c2max(void *self) {
    if (g_c2max_on) { if (g_c2hits < 50) { lg("C2MAX #%d self=%p -> 1", g_c2hits, self); g_c2hits++; } return 1; }
    if (g_orig_c2max) return ((int (*)(void *))g_orig_c2max)(self);
    return 0;
}

// IsChain2OnlyUpgradeableOnLevelUp(int level) -> bool
// 语义：本次升级是否只允许链2（进化）升级。返回 1 = 优先出进化。

static int c2only(void *self, int level) {
    if (g_c2only_on) {
        if (g_c2only_hits < 40) { lg("C2ONLY #%d self=%p lv=%d -> 1", g_c2only_hits, self, level); g_c2only_hits++; }
        return 1;
    }
    if (g_orig_c2only) return ((int (*)(void *, int))g_orig_c2only)(self, level);
    return 0;
}

static int lvcnt(void *self) {
    int orig = 0;
    if (g_orig_lvcnt) orig = ((int (*)(void *))g_orig_lvcnt)(self);
    if (g_lvcnt > 0) {
        if (g_lvcnt_hits < 20) { lg("LVCNT #%d orig=%d -> %d", g_lvcnt_hits, orig, g_lvcnt); g_lvcnt_hits++; }
        return g_lvcnt;
    }
    if (g_lvcnt_hits < 5) { lg("LVCNT #%d orig=%d passthru", g_lvcnt_hits, orig); g_lvcnt_hits++; }
    return orig;
}

static void addlv(void *self, void *list) {
    if (g_skfilter & 1) { g_skf_hits++; return; }
    if (g_orig_addlv) ((void (*)(void *, void *))g_orig_addlv)(self, list);
}
static void addunlock(void *self, void *list, int a, int f, int m) {
    if (g_skfilter & 2) { g_skf_hits++; return; }
    if (g_orig_addunlock) ((void (*)(void *, void *, int, int, int))g_orig_addunlock)(self, list, a, f, m);
}

static int install_chain_hooks(void) {
    Il2CppClass *k;
    void *it = NULL;
    const MethodInfo *mi;
    MSHookFn msh;
    int n = 0;

    if (!p_class_get_methods) return -1;
    if (!(msh = (MSHookFn)dlsym(RTLD_DEF, "MSHookFunction"))) return -2;
    k = find_class("SkillData");
    if (!k) return -3;

    while ((mi = p_class_get_methods(k, &it))) {
        const char *nm = p_method_get_name(mi);
        if (!nm) continue;
        if (!g_orig_c1max && !strcmp(nm, "get_CurrentStatusIsChain1Max")) {
            msh(*(void **)mi, (void *)c1max, &g_orig_c1max); n++;
        } else if (!g_orig_c2max && !strcmp(nm, "get_CurrentStatusIsChain2Max")) {
            msh(*(void **)mi, (void *)c2max, &g_orig_c2max); n++;
        } else if (!g_orig_lvcnt && !strcmp(nm, "GetSkillLevelUpAvailableCount")) {
            msh(*(void **)mi, (void *)lvcnt, &g_orig_lvcnt); n++;
        } else if (!g_orig_addlv && !strcmp(nm, "AddCommonLevelUpSkillSelectData")) {
            msh(*(void **)mi, (void *)addlv, &g_orig_addlv); n++;
        } else if (!g_orig_addunlock && !strcmp(nm, "AddCommonUnlockSkillSelectData")) {
            msh(*(void **)mi, (void *)addunlock, &g_orig_addunlock); n++;
        } else if (!g_orig_c2only && !strcmp(nm, "IsChain2OnlyUpgradeableOnLevelUp")) {
            int na = p_method_get_param_count ? p_method_get_param_count(mi) : -1;
            if (na == 1) { msh(*(void **)mi, (void *)c2only, &g_orig_c2only); n++; }
        }
    }
    lg("CHAIN: installed %d c1=%p c2=%p c2only=%p addlv=%p unlock=%p lvcnt=%p", n, g_orig_c1max, g_orig_c2max, g_orig_c2only, g_orig_addlv, g_orig_addunlock, g_orig_lvcnt);
    return n;
}

static int install_skprobe(void) {
    Il2CppClass *k;
    void *it = NULL;
    const MethodInfo *mi;
    MSHookFn msh;

    if (g_orig_skctor) return 1;
    if (!p_class_get_methods) return -1;
    if (!(msh = (MSHookFn)dlsym(RTLD_DEF, "MSHookFunction"))) return -2;
    k = find_class("SkillSelectData");
    if (!k) return -3;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *nm = p_method_get_name(mi);
        int na;
        if (!nm || strcmp(nm, ".ctor")) continue;
        na = p_method_get_param_count ? p_method_get_param_count(mi) : -1;
        if (na != 8) continue;
        msh(*(void **)mi, (void *)skctor, &g_orig_skctor);
        lg("SKPROBE: ctor hooked fn=%p orig=%p", *(void **)mi, g_orig_skctor);
        break;
    }
    it = NULL;
    while ((mi = p_class_get_methods(k, &it))) {
        const char *nm = p_method_get_name(mi);
        int na;
        if (!nm || strcmp(nm, "GetLevel")) continue;
        na = p_method_get_param_count ? p_method_get_param_count(mi) : -1;
        if (na != 0) continue;
        msh(*(void **)mi, (void *)sklv, &g_orig_sklv);
        lg("SKPROBE: GetLevel hooked fn=%p orig=%p", *(void **)mi, g_orig_sklv);
        break;
    }
    return (g_orig_sklv ? 2 : 1);
}

static int install_god_hooks(void *uf) {
    void *msh = dlsym(RTLD_DEF, "MSHookFunction");
    if (!msh) { lg("HOOK: MSHookFunction missing"); return -1; }
    MSHookFn fn = (MSHookFn)msh;
    char *b = (char *)uf;
    // RVA 双表（UnityFramework 符号表实测，非猜测）：
    //   5.4.0: CombatHero.OnUpdate / SurvivalMechanismBase.HandleHpDamageTaken /
    //          StatsGroup.GetValue / CombatComponentMove.Move / StatsGroup.CalculateCollectRange
    //   5.4.1: 同名方法整体前移，f0/f1/f3 +0x9FAC，f2/f4 +0xA2C4
    // 每个方法先试 5.4.0 表、再试 5.4.1 表，god_addr_ok 通过即挂并 break；
    // 两表都不通过则留给下面的名字兜底。
    {
        static const unsigned long rva[3][5] = {
            { 0x45E86B0u, 0x462CD70u, 0x479EB58u, 0x463BA7Cu, 0x47A1CBCu },   /* 5.5.1 */
            { 0x4554DC8u, 0x4597674u, 0x47260C0u, 0x45A6C8Cu, 0x4729224u },   /* 5.4.1 */
            { 0x454AE1Cu, 0x458D6C8u, 0x471BDFCu, 0x459CCE0u, 0x471EF60u },   /* 5.4.0 */
        };
        static const char *nm[5] = { "f0hero", "f1god", "f2atk", "f3move", "f4rng" };
        void *repl[5] = { (void *)f0, (void *)f1, (void *)f2, (void *)f3, (void *)f4 };
        void **orig[5] = { &g_orig_hero_upd, &g_orig_hp, (void **)&g_orig_getvalue, (void **)&g_orig_move, (void **)&g_orig_ccr };
        int i, v;
        for (i = 0; i < 5; i++) {
            for (v = 0; v < 3; v++) {
                unsigned long t = rva[v][i];
                if (!god_addr_ok(uf, t, i == 0)) {
                    lg("GOD %s: v%d SKIP rva=0x%lx a=%08x", nm[i], v, t, god_rd32(b + t));
                    continue;
                }
                fn((void *)(b + t), repl[i], orig[i]);
                lg("GOD %s: v%d HOOK rva=0x%lx a=%08x", nm[i], v, t, god_rd32(b + t));
                break;
            }
        }
    }
    // ---- 名字兜底（两套 RVA 都失败时）----
    god_rebind_name("Survivor.Game", "SurvivalMechanismBase", "HandleHpDamageTaken", -1, (void *)f1, &g_orig_hp, "f1god");
    god_rebind_name("Survivor.Game", "StatsGroup", "GetValue", -1, (void *)f2, (void **)&g_orig_getvalue, "f2atk");
    god_rebind_name("Survivor.Game", "StatsGroup", "CalculateCollectRange", -1, (void *)f4, (void **)&g_orig_ccr, "f4rng");
    g_getall = (void *)(b + 0xc085fdc);
    g_img_base = b;
    g_hook_ok = 1;
    lg("init %d", g_hook_ok);
    return 0;
}

// ================= A2: orig 页可执行自检（v0.47） =================
// ElleKit 的 getOriginal()（Orig.swift 大函数分支）丢弃了
// mach_vm_protect(VM_PROT_READ|VM_PROT_EXECUTE) 的返回值，页表资源紧张时
// orig 页停在 RW，blr 进去就是 Instruction Abort / SIGBUS。
// 本报告崩溃现场 ktriageinfo 有 5 条 "pmap_enter retried due to resource shortage"。
// 对策：装完 hook 后逐页核对执行权限，能补就补；补不动就把 g_orig 置空降级，
// 让 handler 走"不调原函数"分支，宁可功能异常也绝不把执行流送进 RW 页。
static void orig_page_check(const char *nm, void **slot) {
    void *p;
    long ps;
    if (!slot || !(p = *slot)) return;
    ps = sysconf(_SC_PAGESIZE);
    if (ps <= 0) ps = 16384;
    {
        uintptr_t page = (uintptr_t)p & ~((uintptr_t)ps - 1);
        if (mprotect((void *)page, (size_t)ps, PROT_READ | PROT_EXEC) == 0) {
            lg("ORIG %s: %p RX ok", nm, p);
        } else {
            lg("ORIG %s: %p RX FAIL", nm, p);
            *slot = NULL;
            lg("ORIG %s: DISABLED (orig=NULL, hook 保留但不调原函数)", nm);
        }
    }
}

static void verify_orig_pages(void) {
    orig_page_check("hero_upd", (void **)&g_orig_hero_upd);
    orig_page_check("hp",       (void **)&g_orig_hp);
    orig_page_check("getvalue", (void **)&g_orig_getvalue);
    orig_page_check("move",     (void **)&g_orig_move);
    orig_page_check("ccr",      (void **)&g_orig_ccr);
    orig_page_check("tryshow",  (void **)&g_orig_tryshow);
    orig_page_check("oe",       (void **)&g_orig_oe);
    orig_page_check("ronb",     (void **)&g_orig_ronb);
    orig_page_check("sm_ad",    (void **)&g_orig_sm_ad);
    orig_page_check("lg_ad",    (void **)&g_orig_lg_ad);
    orig_page_check("gen",      (void **)&g_orig_gen);
    orig_page_check("d2c",      (void **)&g_orig_d2c);
    orig_page_check("gift",     (void **)&g_orig_gift);
    orig_page_check("so",       (void **)&g_orig_so);
    orig_page_check("fg",       (void **)&g_orig_fg);
    orig_page_check("pb_init",  (void **)&g_orig_pb_init);
    orig_page_check("pb_close", (void **)&g_orig_pb_close);
    orig_page_check("pet_open", (void **)&g_orig_pet_open);
    orig_page_check("acc",      (void **)&g_orig_acc);
    lg("ORIG: pages verified");
}

// ---------- 类查找 ----------
static Il2CppClass *find_class(const char *spec) {
    char ns[256], nm[256];
    const char *sep = strstr(spec, "::");
    if (sep) {
        size_t l = (size_t)(sep - spec);
        if (l >= sizeof ns) l = sizeof ns - 1;
        memcpy(ns, spec, l); ns[l] = 0;
        snprintf(nm, sizeof nm, "%s", sep + 2);
        for (int i = 0; i < g_nimgs; i++) {
            Il2CppClass *k = p_class_from_name(g_imgs[i], ns, nm);
            if (k) return k;
        }
        return NULL;
    }
    for (int i = 0; i < g_nimgs; i++) {
        int cnt = p_image_get_class_count(g_imgs[i]);
        for (int j = 0; j < cnt; j++) {
            Il2CppClass *k = p_image_get_class(g_imgs[i], j);
            if (!k) continue;
            const char *n = p_class_get_name(k);
            if (n && !strcmp(n, spec)) return k;
        }
    }
    return NULL;
}

static void dump_class(Buf *o, Il2CppClass *k, int with_params) {
    ap(o, "CLASS %s::%s\n", p_class_get_namespace(k), p_class_get_name(k));
    void *it = NULL; FieldInfo *fi; int nf = 0;
    while ((fi = p_class_get_fields(k, &it))) {
        const Il2CppType *ft = p_field_get_type ? p_field_get_type(fi) : NULL;
        const char *tn = (ft && p_type_get_name) ? p_type_get_name(ft) : "?";
        ap(o, "   F %-40s off=0x%zx type=%s\n", p_field_get_name(fi), p_field_get_offset(fi), tn);
        if (++nf > 60) { ap(o, "   F ...\n"); break; }
    }
    it = NULL; const MethodInfo *mi; int nmc = 0;
    while ((mi = p_class_get_methods(k, &it))) {
        int na = p_method_get_param_count ? p_method_get_param_count(mi) : -1;
        ap(o, "   M %-40s ptr=%p nargs=%d", p_method_get_name(mi), *(void **)mi, na);
        if (with_params && na > 0 && p_method_get_param && p_type_get_name) {
            ap(o, " (");
            for (int i = 0; i < na && i < 10; i++) {
                const Il2CppType *t = p_method_get_param(mi, (uint32_t)i);
                ap(o, "%s%s", i ? ", " : "", t ? p_type_get_name(t) : "?");
            }
            ap(o, ")");
        }
        ap(o, "\n");
        if (++nmc > 40) { ap(o, "   M ...\n"); break; }
    }
    ap(o, "   (fields=%d methods=%d)\n", nf, nmc);
}

// ---------- 命令 ----------
static void handle_cmd(Buf *o, char *line) {
    while (*line == ' ' || *line == '\t') line++;
    size_t L = strlen(line);
    while (L && (line[L-1] == '\n' || line[L-1] == '\r' || line[L-1] == ' ')) line[--L] = 0;
    if (!L) return;

    char a[256] = {0}, b[256] = {0}, c[256] = {0};
    sscanf(line, "%255s %255s %255s", a, b, c);

    if (!strcmp(a, "ping"))  { ap(o, "pong classes=%d imgs=%d\n", g_cs_count, g_nimgs); return; }
    if (!strcmp(a, "god"))   { g_god = (b[0] == '1'); ap(o, "god=%d\n", g_god); return; }
    if (!strcmp(a, "max"))   { g_max = (b[0] != '0'); ap(o, "max=%d\n", g_max); return; }
    if (!strcmp(a, "ap"))    { g_ap = (float)atof(b); if (g_ap > 0.0f) g_max = 1; ap(o, "ap=%.0f max=%d\n", (double)g_ap, g_max); return; }
    if (!strcmp(a, "stealth")) { g_stealth = (b[0] != '0'); ap(o, "stealth=%d\n", g_stealth); return; }
    if (!strcmp(a, "pick")) {
        g_pick = (b[0] != '0');
        ap(o, "pick=%d\n", g_pick);
        return;
    }
    if (!strcmp(a, "speed")) { g_speed = (float)atof(b); ap(o, "speed=%.2f (0=off)\n", g_speed); return; }
    if (!strcmp(a, "speedmul")) { g_spdmul = (float)atof(b); g_spd_done = 0; ap(o, "speedmul=%.2f pending (一次性)\n", g_spdmul); return; }
    if (!strcmp(a, "esuck")) { g_esuck = (b[0] == '1'); ap(o, "esuck=%d\n", g_esuck); return; }
    if (!strcmp(a, "pick2")) { g_pick2 = (b[0] == '1'); ap(o, "pick2=%d\n", g_pick2); return; }
    if (!strcmp(a, "emult")) { g_emult = (float)atof(b); ap(o, "emult=%.2f\n", g_emult); return; }
    if (!strcmp(a, "range")) { g_range = (float)atof(b); ap(o, "range=%.1f\n", g_range); return; }
    if (!strcmp(a, "movespd")) { g_movespd = (float)atof(b); ap(o, "movespd=%.2f (0=off)\n", g_movespd); return; }
    if (!strcmp(a, "pet")) { g_pet_on = (b[0] != '0'); ap(o, "pet=%d hits=%lu hooked=%d\n", g_pet_on, g_pet_hits, g_pet_mi ? 1 : 0); return; }
    if (!strcmp(a, "acc")) { ap(o, "acc hits=%lu hooked=%d\n", g_acc_hits, g_acc_mi ? 1 : 0); return; }
    if (!strcmp(a, "pb")) { ap(o, "pb hooked=%d hits=%lu ok=%lu fail=%lu rw=%d cl=%d\n", g_pb_hooked, g_pb_hits, g_pb_ok, g_pb_fail, g_pb_rw, g_pb_cl); return; }
    if (!strcmp(a, "fg")) { ap(o, "fg hits=%lu ok=%lu fail=%lu rw=%d cl=%d rm=%d\n", g_fg_hits, g_fg_ok, g_fg_fail, g_fg_rw, g_fg_cl, g_fg_rm); return; }
    if (!strcmp(a, "so")) { ap(o, "so hits=%lu ok=%lu fail=%lu rw=%d cl=%d\n", g_so_hits, g_so_ok, g_so_fail, g_so_rw, g_so_cl); return; }
    if (!strcmp(a, "gift")) { ap(o, "gift click=%s hits=%lu ok=%lu fail=%lu rw=%d cl=%d\n", g_gift_click, g_gift_hits, g_gift_ok, g_gift_fail, g_gift_rw, g_gift_cl); return; }
    if (!strcmp(a, "d2c")) { ap(o, "d2c hits=%lu ok=%lu fail=%lu rw=%d cl=%d rm=%d\n", g_d2c_hits, g_d2c_ok, g_d2c_fail, g_d2c_rw, g_d2c_cl, g_d2c_rm); return; }
    if (!strcmp(a, "genad")) { g_gen_on = (b[0] != '0'); ap(o, "genad=%d hits=%lu ok=%lu fail=%lu rw=%d cl=%d rm=%d\n", g_gen_on, g_gen_hits, g_gen_ok, g_gen_fail, g_gen_rw, g_gen_cl, g_gen_rm); return; }
    if (!strcmp(a, "boxad")) { g_boxad = (b[0] != '0'); ap(o, "boxad=%d small=%lu large=%lu ok=%lu fail=%lu\n", g_boxad, g_ba_small, g_ba_large, g_ba_ok, g_ba_fail); return; }
    if (!strcmp(a, "boxfree")) { g_boxfree = (b[0] != '0'); ap(o, "boxfree=%d hits=%lu conv=%lu\n", g_boxfree, g_box_hits, g_box_conv); return; }
    if (!strcmp(a, "adreward")) { g_adreward = (b[0] != '0'); ap(o, "adreward=%d oe=%lu ok=%lu fail=%lu\n", g_adreward, g_oe_hits, g_rw_ok, g_rw_fail); return; }
    if (!strcmp(a, "adhook")) { int r = install_ads_hooks(); ap(o, "adhook=%d\n", r); return; }
    if (!strcmp(a, "adskip")) { g_adskip = (b[0] != '0'); ap(o, "adskip=%d force=%d\n", g_adskip, g_ad_force_idx); return; }
    if (!strcmp(a, "f2set")) {
        int i = atoi(b); float v = (float)atof(c);
        if (i < 0 || i >= 512) { ap(o, "f2set: idx 0..511\n"); return; }
        g_f2_ovr[i] = v; g_f2_ovr_on[i] = 1;
        ap(o, "f2set %d = %.4f\n", i, (double)v);
        return;
    }
    if (!strcmp(a, "f2off")) {
        int n = 0;
        for (int i = 0; i < 512; i++) {
            if (!b[0] || !strcmp(b, "all")) { if (g_f2_ovr_on[i]) n++; g_f2_ovr_on[i] = 0; }
            else if (i == atoi(b)) { if (g_f2_ovr_on[i]) n++; g_f2_ovr_on[i] = 0; }
        }
        ap(o, "f2off %s (cleared %d)\n", b[0] ? b : "all", n);
        return;
    }
    if (!strcmp(a, "rate")) {
        int i = atoi(b);
        if (i == 0) {
            for (int j = 1; j < RATE_SLOTS; j++) { g_rate_val[j] = 0.0f; g_rate_on[j] = 0; }
            ap(o, "rate: all cleared (0=off)\n");
            return;
        }
        if (i < 1 || i > 15) { ap(o, "rate 1=exp 2=gold 3=crit 4=critval 5=supercrit 6=seckill 7=cdrate 8=cdreduce 9=maxhp 10=range 11=movespd 12=recover 13=dying 14=boss 15=allrecover\n"); return; }
        if (!g_rate_fn[i]) install_rate_hooks();   /* 幂等：只补挂缺的 */
        g_rate_val[i] = (float)atof(c);
        g_rate_on[i] = 1;
        ap(o, "rate %d %s = %.3f (hooked=%d, active)\n", i, g_rate_name[i], (double)g_rate_val[i], g_rate_fn[i] ? 1 : 0);
        return;
    }
    if (!strcmp(a, "chain")) {
        if (!g_orig_c1max) { int r = install_chain_hooks(); ap(o, "chain install=%d\n", r); }
        g_c1max_on = !strcmp(b, "1");
        g_c2max_on = !strcmp(b, "2") || !strcmp(b, "12");
        if (!strcmp(b, "12")) g_c1max_on = 1;
        g_c1hits = g_c2hits = 0;
        ap(o, "chain c1=%d c2=%d orig1=%p orig2=%p\n", g_c1max_on, g_c2max_on, g_orig_c1max, g_orig_c2max);
        return;
    }
    if (!strcmp(a, "chain2")) {
        if (!g_orig_c2only) { int r = install_chain_hooks(); ap(o, "chain2 install=%d\n", r); }
        g_c2only_on = !strcmp(b, "1");
        g_c2only_hits = 0;
        ap(o, "chain2=%d orig=%p\n", g_c2only_on, g_orig_c2only);
        return;
    }
    if (!strcmp(a, "skfilter")) {
        if (!g_orig_addlv) { install_chain_hooks(); }
        g_skfilter = atoi(b);
        g_skf_hits = 0;
        ap(o, "skfilter=%d (1=block levelup, 2=block unlock, 3=both) addlv=%p unlock=%p\n", g_skfilter, g_orig_addlv, g_orig_addunlock);
        return;
    }
    if (!strcmp(a, "lvcount")) {
        if (!g_orig_lvcnt) { install_chain_hooks(); }
        g_lvcnt = atoi(b);
        g_lvcnt_hits = 0;
        ap(o, "lvcount=%d orig=%p\n", g_lvcnt, g_orig_lvcnt);
        return;
    }
    if (!strcmp(a, "chainstat")) { ap(o, "c1=%d hits=%d c2=%d hits=%d c2only=%d hits=%d orig1=%p orig2=%p orig3=%p\n", g_c1max_on, g_c1hits, g_c2max_on, g_c2hits, g_c2only_on, g_c2only_hits, g_orig_c1max, g_orig_c2max, g_orig_c2only); return; }
    if (!strcmp(a, "skprobe")) {
        if (!g_orig_skctor) { int r = install_skprobe(); ap(o, "skprobe install=%d\n", r); }
        g_skctor_on = b[0] ? (b[0] != '0') : 1;
        g_skctor_hits = 0;
        g_sklv_hits = 0;
        ap(o, "skprobe=%d ctor=%p lv=%p\n", g_skctor_on, g_orig_skctor, g_orig_sklv);
        return;
    }
    if (!strcmp(a, "skstat")) { ap(o, "skctor_on=%d hits=%d orig=%p\n", g_skctor_on, g_skctor_hits, g_orig_skctor); return; }
    if (!strcmp(a, "preset")) {
        g_preset = (b[0] != '0');
        preset_save(g_preset);
        if (g_preset) apply_preset(); else clear_preset();
        ap(o, "preset=%d\n", g_preset);
        return;
    }
    if (!strcmp(a, "ratehook")) { int r = install_rate_hooks(); ap(o, "ratehook=%d (fn1=%p fn2=%p fn3=%p fn4=%p fn5=%p)\n", r, g_rate_fn[1], g_rate_fn[2], g_rate_fn[3], g_rate_fn[4], g_rate_fn[5]); return; }
    if (!strcmp(a, "adforce")) { g_ad_force_idx = atoi(b); ap(o, "adforce=%d\n", g_ad_force_idx); return; }
    if (!strcmp(a, "adstat")) {
        ap(o, "ad: hits=%lu seq=%lu skip=%d ok=%lu fail=%lu type=%d idx=%d force=%d\n",
           g_ad_hits, g_ad_call_seq, g_adskip, g_ad_skip_ok, g_ad_skip_fail, g_ad_last_type, g_ad_last_idx, g_ad_force_idx);
        for (int i = 0; i < 8; i++) if (g_ad_ptrs[i]) ap(o, "  a%d=%p %s\n", i, g_ad_ptrs[i], g_ad_names[i]);
        return;
    }
    if (!strcmp(a, "hookstat")) {
        ap(o, "ok=%d", g_hook_ok);
        ap(o, " g=%d m=%d r=%.0f s=%.1f preset=%d chain=%d%d", g_god, g_max, (double)g_range, g_speed, g_preset, g_c1max_on, g_c2max_on);
        ap(o, "\n");
        {
            int oc = 0;
            ap(o, "ovr:");
            for (int i = 0; i < 512; i++) if (g_f2_ovr_on[i]) { ap(o, " %d=%.3f", i, (double)g_f2_ovr[i]); oc++; }
            if (!oc) ap(o, " none");
            ap(o, "\n");
        }
        ap(o, "hero=%lu gv=%lu hp=%lu\n", g_hero_hits, g_gv_hits, g_hp_hits);
        {
            int oc = 0;
            ap(o, "rate:");
            for (int i = 1; i < RATE_SLOTS; i++) {
                if (!g_rate_fn[i] || !g_rate_on[i]) continue;
                ap(o, " %d(%s)=%.2f", i, g_rate_name[i] + (g_rate_name[i][0] ? 3 : 0), (double)g_rate_val[i]);
                oc++;
            }
            if (!oc) ap(o, " none hooked");
            ap(o, " | active=%d\n", oc);
        }
        ap(o, "ecount hits=%lu last=%d max=%d caller=%p\n", g_ec_hits, g_ec_last, g_ec_max, g_max_caller);
        ap(o, "addrange hits=%lu r=%.2f w=%.2f h=%.2f\n", g_ar_hits, (double)g_ar_r, (double)g_ar_w, (double)g_ar_h);
        ap(o, "diag mgu=%lu move=%lu hero=%lu mult=%.2f dt=%.4f dir2=%.3f b.y=%.3f\n", g_mgu_hits, g_move_hits, g_move_hero, (double)g_movespd, (double)g_mv_dt, (double)g_mv_dir, (double)g_mv_age);
        {
            ap(o, "f2 idx(%d): ", g_f2_n);
            int shown = 0;
            for (int i = 0; i < 512 && shown < 96; i++) if (g_f2_seen[i]) { ap(o, "%d ", i); shown++; }
            ap(o, "\n");
            ap(o, "f2 val: ");
            int sv = 0;
            for (int i = 0; i < 512 && sv < 96; i++) if (g_f2_seen[i]) { ap(o, "%d=%.3f ", i, (double)g_f2_last[i]); sv++; }
            ap(o, "\n");
        }
        ap(o, "hp: min=%.2f max=%.2f mx14=%.2f v04=%.2f v04min=%.2f max04=%.2f\n", (double)g_hp_min, (double)g_hp_max_seen, (double)g_maxhp_seen, (double)g_v4, (double)g_v4_min, (double)g_max04);
        ap(o, "pick: upd=%lu job=%lu body=%lu collect=%lu mark=%lu fly=%lu bez=%lu upd=%lu body2=%lu fix=%lu pick2=%d exec2=%lu\n", g_ic_upd, g_ic_job, g_ic_body, g_collect, g_mark_upd, g_fly_upd, g_bez_job, g_upd_job, g_bez_body, g_bez_fix, g_pick2, g_bez_exec2);
        ap(o, "args %lx %lx %lx %lx %lx %lx\n", g_bez_args[0],g_bez_args[1],g_bez_args[2],g_bez_args[3],g_bez_args[4],g_bez_args[5]);
        ap(o, "esuck: body=%lu fix=%lu on=%d mec=%lu ccr=%lu orig=%.2f\n", g_af_body, g_af_fix, g_esuck, g_mec_upd, g_ccr, (double)g_ccr_last);
        ap(o, "ent: cnt=%ld world=%lx unm=%lx em=%lx tried=%d\n", g_ent_cnt, g_world, g_unm, g_em, g_ent_tried);
        ap(o, "emove: n=%lu fix=%lu last=%.2f min=%.2f max=%.2f mult=%.1f\n", g_cms, g_cms_fix, (double)g_cms_last, (double)g_cms_min, (double)g_cms_max, (double)g_emult);
        ap(o, "dtbefore=%.5f dtafter=%.5f\n", (double)g_dt_before, (double)g_dt_after);
        ap(o, "A %.3f %.3f %.3f %.3f\n", (double)g_pv[0],(double)g_pv[1],(double)g_pv[2],(double)g_pv[3]);
        ap(o, "B %.3f %.3f %.3f %.3f\n", (double)g_pv[4],(double)g_pv[5],(double)g_pv[6],(double)g_pv[7]);
        ap(o, "C %.3f %.3f %.3f %.3f\n", (double)g_pv[8],(double)g_pv[9],(double)g_pv[10],(double)g_pv[11]);
        ap(o, "D %.3f %.3f %.3f %.3f\n", (double)g_pv[12],(double)g_pv[13],(double)g_pv[14],(double)g_pv[15]);
        return;
    }
    if (!strcmp(a, "ptr")) {
        ap(o, "%p %p\n", g_last_hero, (void*)0);
        return;
    }
    if (!strcmp(a, "writemem")) {
        unsigned long long addr = 0; char hex[512] = {0};
        sscanf(line, "%*s %llx %511s", &addr, hex);
        if (!addr || !hex[0]) { ap(o, "usage: writemem <addr> <hexbytes>\n"); return; }
        int n = 0;
        unsigned char *p = (unsigned char *)(uintptr_t)addr;
        for (int i = 0; hex[i] && hex[i+1] && n < 256; i += 2) {
            unsigned v = 0;
            for (int k = 0; k < 2; k++) {
                char c = hex[i+k]; v <<= 4;
                if (c >= '0' && c <= '9') v |= (c - '0');
                else if (c >= 'a' && c <= 'f') v |= (c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') v |= (c - 'A' + 10);
            }
            p[n++] = (unsigned char)v;
        }
        ap(o, "wrote %d bytes @ %llx\n", n, addr);
        return;
    }
    if (!strcmp(a, "writef")) {
        unsigned long long addr = 0; float v = 0;
        sscanf(line, "%*s %llx %f", &addr, &v);
        if (!addr) { ap(o, "usage: writef <addr> <float>\n"); return; }
        *(float *)(uintptr_t)addr = v;
        ap(o, "writef %llx = %g\n", addr, (double)v);
        return;
    }
    if (!strcmp(a, "dumpmem")) {
        unsigned long long addr = 0; int len = 64;
        sscanf(line, "%*s %llx %d", &addr, &len);
        if (len <= 0 || len > 4096) len = 64;
        unsigned char *p = (unsigned char *)(uintptr_t)addr;
        for (int i = 0; i < len; i += 16) {
            ap(o, "%016llx: ", addr + i);
            for (int j = 0; j < 16 && i + j < len; j++) ap(o, "%02x ", p[i + j]);
            ap(o, " | ");
            for (int j = 0; j + 3 < 16 && i + j + 4 <= len; j += 4) {
                float f; memcpy(&f, p + i + j, 4);
                ap(o, "%g ", (double)f);
            }
            ap(o, "\n");
        }
        return;
    }
    if (!strcmp(a, "scanmem")) {
        unsigned long long addr = 0, end = 0; float lo = 0, hi = 0;
        sscanf(line, "%*s %llx %llx %f %f", &addr, &end, &lo, &hi);
        if (end <= addr || end - addr > (32u << 20)) { ap(o, "bad range\n"); return; }
        int found = 0;
        for (unsigned long long p = addr; p + 4 <= end; p += 4) {
            float f; memcpy(&f, (void *)(uintptr_t)p, 4);
            if (f >= lo && f <= hi) {
                if (found < 200) ap(o, "HIT %llx = %g\n", p, (double)f);
                found++;
            }
        }
        ap(o, "== hits=%d\n", found);
        return;
    }
    if (!strcmp(a, "scanm")) {
        if (!b[0]) { ap(o, "usage: scanm <kw>\n"); return; }
        int hit = 0;
        for (int i = 0; i < g_nimgs; i++) {
            int cnt = p_image_get_class_count(g_imgs[i]);
            for (int j = 0; j < cnt; j++) {
                Il2CppClass *k = p_image_get_class(g_imgs[i], j);
                if (!k) continue;
                void *it = NULL; const MethodInfo *mi;
                while ((mi = p_class_get_methods(k, &it))) {
                    const char *n = p_method_get_name(mi);
                    if (n && strstr(n, b)) {
                        if (hit < 300) ap(o, "  %s::%s :: %s\n", p_class_get_namespace(k), p_class_get_name(k), n);
                        hit++;
                        break;
                    }
                }
            }
        }
        ap(o, "== scanm '%s' hits=%d\n", b, hit);
        return;
    }
    if (!strcmp(a, "scan")) {
        if (!b[0]) { ap(o, "usage: scan <kw>\n"); return; }
        int hit = 0;
        for (int i = 0; i < g_cs_count; i++) {
            Il2CppClass *k = p_image_get_class(g_cs, i);
            if (!k) continue;
            const char *n = p_class_get_name(k);
            if (n && strstr(n, b)) {
                if (hit < 200) ap(o, "  %s::%s\n", p_class_get_namespace(k), n);
                hit++;
            }
        }
        ap(o, "== scan '%s' hits=%d\n", b, hit);
        return;
    }
    if (!strcmp(a, "dump") || !strcmp(a, "fields")) {
        if (!b[0]) { ap(o, "usage: dump <Ns::Class>\n"); return; }
        Il2CppClass *k = find_class(b);
        if (!k) { ap(o, "NOT FOUND: %s\n", b); return; }
        dump_class(o, k, !strcmp(a, "dump"));
        return;
    }
    ap(o, "unknown cmd: %s\n", a);
}

// ---------- 工作线程 ----------
static void *worker(void *arg) {
    (void)arg;
    sleep(2);
    lg("==== v0.20 probe start pid=%d ====", (int)getpid());

    void *uf = NULL;
    for (int i = 0; i < 900 && !uf; i++) {
        for (uint32_t j = 0; j < _dyld_image_count(); j++) {
            const char *n = _dyld_get_image_name(j);
            if (n && strstr(n, "UnityFramework")) { uf = (void *)_dyld_get_image_header(j); break; }
        }
        if (!uf) usleep(100000);
    }
    if (!uf) { lg("FATAL no UnityFramework"); return NULL; }

    usleep(300000);
    install_stealth();
    lg("stealth=%d", g_stealth);

    if (!resolve_api()) { lg("FATAL api"); return NULL; }
    lg("UnityFramework @ %p", uf);

    Il2CppDomain *d = NULL;
    for (int i = 0; i < 900 && !d; i++) { d = p_domain_get(); if (!d) usleep(100000); }
    if (!d) { lg("FATAL no domain"); return NULL; }
    if (p_thread_attach) p_thread_attach(d);

    size_t n = 0;
    const Il2CppAssembly **as = p_domain_get_assemblies(d, &n);
    for (size_t i = 0; i < n; i++) {
        Il2CppImage *img = p_assembly_get_image(as[i]);
        if (!img) continue;
        if (g_nimgs < 600) g_imgs[g_nimgs++] = img;
        const char *nm = p_image_get_name(img);
        if (nm && !strcmp(nm, "Assembly-CSharp.dll")) g_cs = img;
    }
    if (!g_cs) { lg("FATAL no Assembly-CSharp"); return NULL; }
    g_cs_count = p_image_get_class_count(g_cs);

    install_god_hooks(uf);
    install_reward_hook();
    install_box_hook();
    install_boxad_hooks();
    install_generic_ad();
    install_d2c_ad();
    install_gift_ad();
    install_special_offer_ad();
    install_festival_ad();
    install_powerbuy_ad();
    install_pet_hook();
    install_acc_hook();
    // install_stats_hook();  // SetStats 多线程临时结构，只读也崩，永久禁用
    install_ads_hooks();
    verify_orig_pages();
    g_preset = preset_load();
    if (g_preset) apply_preset();
    lg("classes=%d imgs=%d, preset=%d, cmd loop (ads hook disarmed)", g_cs_count, g_nimgs, g_preset);

    char cmdpath[700], respath[700];
    mkpath(cmdpath, sizeof cmdpath, "danke_cmd.txt");
    mkpath(respath, sizeof respath, "danke_res.txt");

    static char outbuf[262144];
    static unsigned long last_h = 0;
    for (;;) {
        usleep(400000);
        FILE *f = fopen(cmdpath, "r");
        if (!f) continue;
        char whole[4096]; size_t n = fread(whole, 1, sizeof whole - 1, f);
        whole[n] = 0;
        fclose(f);
        unsigned long h = 5381;
        for (size_t i = 0; i < n; i++) h = h * 33 + (unsigned char)whole[i];
        if (n == 0 || h == last_h) continue;
        last_h = h;
        Buf o = { outbuf, (int)sizeof outbuf, 0 };
        ap(&o, "---- batch pid=%d ----\n", (int)getpid());
        char *sv = whole;
        while (sv && *sv) {
            char *e = strchr(sv, '\n');
            if (e) *e = 0;
            handle_cmd(&o, sv);
            if (!e) break;
            sv = e + 1;
        }
        FILE *w = fopen(respath, "w");
        if (w) { fwrite(o.b, 1, o.off, w); fclose(w); }
        /* 不清空 cmd 文件：UI 和探针共用，清空会丢命令 */
    }
    return NULL;
}

__attribute__((constructor))
static void probe_init(void) {
    lg("==== constructor fired ====");
    openlog("DankeProbe", LOG_PID, LOG_DAEMON);
    syslog(LOG_ERR, "DankeProbe v0.20 ctor pid=%d", (int)getpid());
    pthread_t th; pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 1024 * 1024);
    if (pthread_create(&th, &at, worker, NULL) != 0) lg("FATAL pthread");
}
