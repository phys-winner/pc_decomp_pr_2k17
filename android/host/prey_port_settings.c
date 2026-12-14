#include "prey_edition.h"
/* Retail IConsole calls run at the EntryMain thread's Win32 message pump.
 * Android and Flash publish values here without ever entering guest code. */
#include "prey_port_settings.h"
#include "prey_qa_cheats.h"
#include "prey_playtest.h"
#include "prey_boot.h"
#include "win64.h"
#include <android/keycodes.h>
#include <jni.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/system_properties.h>

extern int rdvk_gpu_is_adreno8xx(void) __attribute__((weak));

enum { HUD_WEAPONS, HUD_AMMO, HUD_RETICLE, HUD_ABILITIES, HUD_POWER,
       HUD_SPIRAL, HUD_LIGHT, HUD_SCOPE, HUD_CONSUMABLES, HUD_SHORTCUTS, HUD_SOURCES };
static unsigned reports[HUD_SOURCES], wheels;
/* QuickSelectPC numbers its ten favourite slots 1..10. Coordinates are
 * millionths of the game viewport, reported by the laid-out retail HUD. */
enum { LAST_FAVOURITE = 10, FIRST_PROMPT, LAST_PROMPT = 14 };
static int item_rects[LAST_PROMPT + 1][4];
static atomic_int tapped_item;
/* Selector 20574 consumes one touch action. The movie bit stays set until close. */
enum { SELECT_QUICK = 1, SELECT_SPIRAL, CANCEL_SPIRAL, CANCEL_QUICK };
static atomic_uint confirm_code, confirming_movie, focus_action;
/* Signed one-based radial slot from a touch cycle. Accessed under state_lock. */
static int cycle_selection, tapped_spiral_slot = -1;
static atomic_uint_fast64_t cycle_ticket;

static uint64_t monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
/* Retail also binds both scroll directions to mouse_enter_focusmode. Only a
 * touch cycle that actually opens a wheel should finish in the movie. */
void prey_port_weapon_cycle(int direction) {
    atomic_store(&cycle_ticket, direction ? ((monotonic_ms() + 1000) << 2) | (direction > 0 ? 1u : 2u) : 0);
}
static pthread_mutex_t state_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int capabilities = -1, wheel_open, hud_epoch, ui_percent = 100;
static atomic_int tilt_xy, russian;
enum { APPLY_SETTINGS = 1, PROBE_PLAYER = 2, RUN_CHEATS = 4, FINISH_FOCUS = 8, QA_CHEATS = 16, APPLY_SHADOWS = 32, SAMPLE_GRAPHICS = 64, APPLY_SSDO = 128, QA_TRAVEL = 256 };
static atomic_int ready, world_frame, pending, cheat_choices;
static int centered, shadow_mode, cheats_enabled;
enum { FLIGHT, AMMO, MEDKIT, HYPO, NEUROMODS, SUIT_KIT, UNLIMITED_MODS, SLOW_MOTION,
       MATERIALS, HEAL, TRAVEL_FIRST, CHEAT_COUNT = TRAVEL_FIRST + 16 };
static unsigned fifo[16], head, count;
static int travel_pending, qa_travel_world;
static uint64_t qa_travel_next_poll;
static char qa_travel_consumed[PROP_VALUE_MAX];
static int qa_travel_profile(void) {
    const char *selected = getenv("PREY_QA_PROFILE_SELECTED");
    return selected && !strcmp(selected, "1");
}
static _Thread_local int game_thread, pumping;

void prey_port_enter_game_thread(void) { game_thread = 1; }
void prey_port_first_frame(void) { atomic_store(&ready, 1); atomic_fetch_or(&pending, APPLY_SETTINGS | APPLY_SHADOWS); }
void prey_port_world_frame(void) {
    atomic_store(&world_frame, 1);
    if (rdvk_gpu_is_adreno8xx) atomic_fetch_or(&pending, APPLY_SSDO);
    if (prey_qa_cheats_waiting()) atomic_fetch_or(&pending, QA_CHEATS);
    if (prey_edition_is_base() && qa_travel_profile() &&
        prey_ui_mode() == 1 && atomic_load(&capabilities) >= 0) {
        pthread_mutex_lock(&state_lock);
        if (!qa_travel_world) {
            __system_property_get("debug.prey.qa_travel", qa_travel_consumed);
            qa_travel_world = 1;
            qa_travel_next_poll = 0;
        }
        pthread_mutex_unlock(&state_lock);
        atomic_fetch_or(&pending, QA_TRAVEL);
    }
}

JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeCapabilityMask(JNIEnv *env, jclass cls) {
    /* The Java UI polls at 20 Hz. Coalesce saved-player reads on the game
     * thread even when the HUD sends no pickup report after loading a save. */
    static _Thread_local unsigned polls;
    int mask = atomic_load(&capabilities);
    if (mask >= 0 && ++polls % 10 == 0) atomic_fetch_or(&pending, PROBE_PLAYER);
    return mask;
}
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeWheelOpen(JNIEnv *env, jclass cls) {
    return atomic_load(&wheel_open) != 0;
}

static jboolean request_wheel_action(int cancel, int cycle, int slot) {
    pthread_mutex_lock(&state_lock);
    unsigned target = wheels & 2 ? 2 : wheels & 1;
    int armed = target && !atomic_load(&confirming_movie);
    if (armed) {
        unsigned code = target == 2 ? SELECT_SPIRAL : SELECT_QUICK;
        if (cancel) code = target == 2 ? CANCEL_SPIRAL : CANCEL_QUICK;
        atomic_store(&confirming_movie, target);
        cycle_selection = code == SELECT_SPIRAL ? cycle : 0;
        tapped_spiral_slot = code == SELECT_SPIRAL ? slot : -1;
        atomic_store(&confirm_code, code);
    }
    pthread_mutex_unlock(&state_lock);
    return armed;
}

JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeConfirmWheel(JNIEnv *env, jclass cls) {
    return request_wheel_action(0, 0, -1);
}

JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeCancelWheel(JNIEnv *env, jclass cls) {
    return request_wheel_action(1, 0, -1);
}

JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeWheelConfirmPending(JNIEnv *env, jclass cls) {
    return atomic_load(&confirming_movie) != 0;
}

JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeTapWheelItem(JNIEnv *env, jclass cls, jint x, jint y) {
    int hit = 0;
    pthread_mutex_lock(&state_lock);
    if (wheels && !atomic_load(&tapped_item)) {
        for (int i = LAST_PROMPT; i > 0; --i) {
            int prompt = i >= FIRST_PROMPT;
            if (prompt && (!(wheels & 2) || !(reports[HUD_CONSUMABLES] & (64u << (i - FIRST_PROMPT))))) continue;
            if (!prompt && !(wheels & 1)) continue;
            const int *r = item_rects[i];
            if (r[0] < r[2] && r[1] < r[3] && x >= r[0] && x <= r[2] && y >= r[1] && y <= r[3]) {
                hit = i;
                if (!prompt) atomic_store(&tapped_item, i);
                break;
            }
        }
    }
    pthread_mutex_unlock(&state_lock);
    return hit;
}

static void publish_mask(int next, int source) {
    if (atomic_exchange(&capabilities, next) != next)
        fprintf(stderr, "PREY_TOUCH_CAPS source=%d mask=%d epoch=%d\n", source, next, atomic_load(&hud_epoch));
}

int prey_port_hud_caps(unsigned packed) {
    _Static_assert((int)HUD_SOURCES == (int)HUD_CAPS_SOURCES, "HUD source count");
    unsigned source = packed >> 10;
    if (source >= HUD_SOURCES) return 0;
    pthread_mutex_lock(&state_lock);
    reports[source] = packed & 1023;
    unsigned mask = 0;
    for (unsigned i = 0; i < HUD_SOURCES; ++i) mask |= reports[i];
    if (atomic_load(&capabilities) < 0) atomic_fetch_or(&pending, APPLY_SETTINGS | APPLY_SHADOWS | PROBE_PLAYER);
    publish_mask((int)mask, (int)source);
    pthread_mutex_unlock(&state_lock);
    return 1;
}

int prey_port_movie_report(const char *command, const char *args) {
    if (!strcmp(command, "portUIScale")) {
        int requested, fit, effective, offset = 0, width, height;
        if (sscanf(args, "%d,%d,%d,%n", &requested, &fit, &effective, &offset) == 3 &&
            prey_screen_size(&width, &height))
            fprintf(stderr, "PREY_UI_SCALE requested=%d fit=%d effective=%d screen=%dx%d movie_bounds=%s\n",
                    requested, fit, effective, width, height, args + offset);
    } else if (!strcmp(command, "portLoad")) {
        pthread_mutex_lock(&state_lock);
        memset(reports, 0, sizeof reports);
        atomic_fetch_add(&hud_epoch, 1);
        atomic_store(&world_frame, 0);
        atomic_store(&cheat_choices, 0);
        prey_qa_cheats_on_load();
        publish_mask(-1, -1);
        wheels = count = 0;
        travel_pending = qa_travel_world = 0;
        atomic_store(&focus_action, 0);
        atomic_store(&confirm_code, 0);
        atomic_store(&confirming_movie, 0);
        prey_port_weapon_cycle(0);
        memset(item_rects, 0, sizeof item_rects);
        atomic_store(&tapped_item, 0);
        atomic_store(&wheel_open, 0);
        pthread_mutex_unlock(&state_lock);
    } else if (!strcmp(command, "portCaps")) {
        char *end;
        long packed = strtol(args, &end, 10);
        if (end == args || *end || packed < 0 || packed >= HUD_SOURCES * 1024) return 1;
        prey_port_hud_caps((unsigned)packed);
    } else if (!strcmp(command, "portFinishCycle")) {
        /* A touch scroll can open both HUD movies. The native focus controller
         * owns the selected weapon, input map and time dilation. Finish through
         * the same controller action that handles a held-wheel release. */
        if (!strcmp(args, "select")) request_wheel_action(0, 0, -1);
        else if (!strcmp(args, "cancel")) request_wheel_action(1, 0, -1);
        else if (!strncmp(args, "slot=", 5)) {
            char *end;
            long slot = strtol(args + 5, &end, 10);
            if (end != args + 5 && !*end && slot >= 0 && slot < 32)
                request_wheel_action(0, 0, (int)slot);
        } else {
            char *end;
            long cycle = strtol(args, &end, 10);
            if (!*end && cycle && cycle >= -INT32_MAX && cycle <= INT32_MAX)
                request_wheel_action(0, (int)cycle, -1);
        }
    } else if (!strcmp(command, "portWheelItem")) {
        int i, rect[4];
        if (sscanf(args, "%d,%d,%d,%d,%d", &i, &rect[0], &rect[1], &rect[2], &rect[3]) == 5 && i >= 1 && i <= LAST_PROMPT) {
            pthread_mutex_lock(&state_lock);
            if (wheels & (i <= LAST_FAVOURITE ? 1 : 2)) memcpy(item_rects[i], rect, sizeof rect);
            pthread_mutex_unlock(&state_lock);
        }
    } else if (!strcmp(command, "portWheel")) {
        if (strlen(args) != 1 || args[0] < '0' || args[0] > '3') return 1;
        unsigned event = args[0] - '0', bit = 1u << (event >> 1);
        pthread_mutex_lock(&state_lock);
        wheels = (event & 1) ? wheels | bit : wheels & ~bit;
        if (!(event & 1) && atomic_load(&confirming_movie) == bit) {
            atomic_store(&focus_action, 0);
            atomic_store(&confirm_code, 0);
            atomic_store(&confirming_movie, 0);
        }
        if (event == 0) {
            memset(item_rects, 0, sizeof item_rects[0] * FIRST_PROMPT);
            atomic_store(&tapped_item, 0);
        }
        if (event == 2) memset(item_rects + FIRST_PROMPT, 0, sizeof item_rects[0] * 4);
        if (atomic_exchange(&wheel_open, wheels != 0) != (wheels != 0))
            fprintf(stderr, "PREY_TOUCH_WHEEL native=%d\n", wheels != 0);
        pthread_mutex_unlock(&state_lock);
    } else return 0;
    return 1;
}

extern int prey_android_display_option(int operation);

unsigned prey_port_movie_value(unsigned selector) {
    switch (selector) {
    case 20565: return atomic_load(&tilt_xy);
    case 20566: return (unsigned)atomic_load(&ui_percent);
    case 20567: return atomic_load(&hud_epoch);
    case 20568: return prey_android_display_option(0);
    case 20569: return prey_android_display_option(10);
    case 20575: return prey_android_display_option(-1);
    case 20576: return prey_android_display_option(1);
    case 20577: return prey_android_display_option(9);
    case 20578: return prey_android_display_option(11);
    case 20579: {
        int width, height;
        if (!prey_screen_size(&width, &height)) return 0;
        return (unsigned)width << 16 | (unsigned)height;
    }
    case 20570: return atomic_load(&russian);
    case 20572: return atomic_exchange(&tapped_item, 0);
    case 20574: {
        pthread_mutex_lock(&state_lock);
        unsigned code = atomic_exchange(&confirm_code, 0);
        if (code == SELECT_SPIRAL || code == CANCEL_SPIRAL) {
            atomic_store(&focus_action, code);
            atomic_fetch_or(&pending, FINISH_FOCUS);
        }
        pthread_mutex_unlock(&state_lock);
        return code;
    }
    case 20573: {
        uint64_t ticket = atomic_exchange(&cycle_ticket, 0);
        return ticket && (ticket >> 2) >= monotonic_ms() ? ticket & 3u : 0;
    }
    default: return 0;
    }
}

JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativeMenuTilt(JNIEnv *env, jclass cls, jint xy) {
    atomic_store(&tilt_xy, xy);
}
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativePortSettings(
    JNIEnv *env, jclass cls, jboolean center, jint ui, jint shadows, jboolean cheats, jboolean ru) {
    pthread_mutex_lock(&state_lock);
    centered = center;
    shadow_mode = shadows;
    cheats_enabled = cheats;
    if (!cheats) { if (count) travel_pending = 0; count = 0; }
    atomic_store(&ui_percent, ui);
    atomic_store(&russian, ru);
    atomic_fetch_or(&pending, APPLY_SETTINGS | APPLY_SHADOWS);
    pthread_mutex_unlock(&state_lock);
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeCheatChoices(JNIEnv *env, jclass cls) {
    return atomic_load(&capabilities) < 0 ? 0 : atomic_load(&cheat_choices);
}
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeQueueCheat(JNIEnv *env, jclass cls, jint id) {
    pthread_mutex_lock(&state_lock);
    int ok = cheats_enabled && id >= 0 && id < CHEAT_COUNT && (atomic_load(&cheat_choices) & (1 << id))
             && atomic_load(&capabilities) >= 0 && count < sizeof fifo / sizeof *fifo && !travel_pending;
    if (ok) {
        fifo[(head + count++) % (sizeof fifo / sizeof *fifo)] = (unsigned)id;
        if (id >= TRAVEL_FIRST) travel_pending = 1;
        atomic_fetch_or(&pending, RUN_CHEATS);
    }
    pthread_mutex_unlock(&state_lock);
    fprintf(stderr, "PREY_CHEAT id=%d queued=%d\n", id, ok);
    return ok;
}

/* 0x18039FCA5 passes "i_forcefeedback 1" to IConsole::ExecuteString at
 * vtable+0x120. 0x18158B4A4 looks up g_godMode at +0xb8 and reads it
 * through ICVar::GetIVal (+0x10). 0x18050ABC0 uses GetFVal (+0x20).
 * Keep strings on guest-mapped stack above the Win64 callee's shadow space. */
static uint64_t virtual_method(uint64_t object, unsigned slot) {
    uint64_t vtable = object ? rd64(object) : 0;
    return vtable ? rd64(vtable + slot) : 0;
}

static uint64_t call_guest(CPU *cpu, uint64_t target, uint64_t object, uint64_t argument, float *number) {
    if (!target) return 0;
    CPU call = *cpu;
    uint64_t scratch = (cpu->rsp - 1152) & ~UINT64_C(15);
    call.rsp = scratch - 40;
    wr64(call.rsp, 0);
    call.rcx = object;
    call.rdx = argument;
    call.r8 = call.r9 = 0;
    dispatch(&call, target);
    if (number) *number = call.xmm[0].f32[0];
    return call.rax;
}

static uint64_t invoke(CPU *cpu, uint64_t object, unsigned slot, uint64_t argument, float *number) {
    return call_guest(cpu, virtual_method(object, slot), object, argument, number);
}

static uint64_t method(CPU *cpu, uint64_t object, unsigned slot, const char *text, float *number) {
    uint64_t argument = 0;
    if (text) {
        size_t n = strlen(text) + 1;
        if (n > 1001) return 0;
        argument = (cpu->rsp - 1152) & ~UINT64_C(15);
        memcpy((void *)(uintptr_t)argument, text, n);
    }
    return invoke(cpu, object, slot, argument, number);
}

typedef struct {
    const char *name;
    int floating, overridden;
    float baseline;
} PortCvar;
static PortCvar reticle = {"g_reticleYPercentage", 1}, shadows = {"e_Shadows"},
    shader = {"q_ShaderShadow"};
static struct {
    PortCvar cvar;
    float on, off;
    const char *grants[5];
} cheats_catalog[CHEAT_COUNT] = {
    [FLIGHT] = {{"p_fly_mode"}, 1, 0},
    [AMMO] = {{"g_infiniteAmmo"}, 1, 0},
    [MEDKIT] = {.grants = {"i_giveitem ArkPickups.Medical.Medkit 1"}},
    [HYPO] = {.grants = {"i_giveitem ArkPickups.Medical.PsiHypo 1"}},
    [NEUROMODS] = {.grants = {"i_giveitem ArkPickups.Player.Neuromod 12"}},
    [SUIT_KIT] = {.grants = {"i_giveitem ArkPickups.Player.SuitPatchKit 1"}},
    [UNLIMITED_MODS] = {{"pl_infiniteNeuromods"}, 1, 0},
    [SLOW_MOTION] = {{"t_Scale", 1}, 0.5f, 1},
    [MATERIALS] = {.grants = {
        "i_giveitem ArkPickups.Crafting.Ingredients.Organic 100",
        "i_giveitem ArkPickups.Crafting.Ingredients.Mineral 100",
        "i_giveitem ArkPickups.Crafting.Ingredients.Synthetic 100",
        "i_giveitem ArkPickups.Crafting.Ingredients.Exotic 100",
    }},
};

/* Medium's caster thresholds from sys_spec_Shadows.cfg. ArkLight also compares
 * eiCastShadows against sys_spec_light at 0x1811BA9DB. Authored Lobby lights
 * start at tier 3. The retail Light group has no subordinate CVars. */
static struct {
    PortCvar cvar;
    float minimum;
} shadow_floors[] = {
    {{"e_ObjShadowCastSpec"}, 2},
    {{"e_CastShadowViewDistMin", 1}, 4},
    {{"e_CastShadowViewDistRatio", 1}, 40},
    {{"sys_spec_light"}, 3},
};

static float read_number(CPU *cpu, uint64_t var, int floating) {
    if (!floating) return (int32_t)method(cpu, var, 0x10, NULL, NULL);
    float value = 0;
    method(cpu, var, 0x20, NULL, &value);
    return value;
}

static uint64_t lookup_cvar(CPU *cpu, uint64_t console, PortCvar *setting) {
    uint64_t var = method(cpu, console, 0xb8, setting->name, NULL);
    return virtual_method(var, setting->floating ? 0x20 : 0x10) ? var : 0;
}

static void apply_cvar(CPU *cpu, uint64_t console, uint64_t var, PortCvar *setting, int override, float value) {
    if (!var || (!override && !setting->overridden)) return;
    float previous = read_number(cpu, var, setting->floating);
    if (!setting->overridden) setting->baseline = previous;
    if (!override) value = setting->baseline;
    if (previous != value) {
        char command[96];
        snprintf(command, sizeof command, "%s %.9g", setting->name, (double)value);
        method(cpu, console, 0x120, command, NULL);
    }
    float effective = read_number(cpu, var, setting->floating);
    fprintf(stderr, "PREY_PORT_CVAR name=%s before=%g requested=%g effective=%g\n",
            setting->name, (double)previous, (double)value, (double)effective);
    setting->overridden = override || effective != value;
}

/* Queried lazily: device creation follows launcher option loading. */
static uint64_t motion_blur_next;
static int motion_blur_policy(const char *value) {
    if (!value || !*value || !strcmp(value, "auto")) return 0;
    if (!strcmp(value, "game") || !strcmp(value, "1")) return 1;
    if (!strcmp(value, "off") || !strcmp(value, "0")) return 2;
    return -1;
}
static void enforce_motion_blur(CPU *cpu, uint64_t console) {
    if (!rdvk_gpu_is_adreno8xx) return; /* Standalone host harness without a renderer. */
    static PortCvar blur = {"r_MotionBlur"};
    static int last_policy = -1, last_gpu = -1;
    char prop[PROP_VALUE_MAX] = {0}, force[PROP_VALUE_MAX] = {0};
    /* The game menu owns r_MotionBlur. debug.prey.motionblur is a developer override only. */
    int policy = 1;
    const char *policy_name = "game";
    __system_property_get("debug.prey.motionblur", prop);
    if (*prop) {
        int override = motion_blur_policy(prop);
        if (override >= 0) {
            policy = override;
            policy_name = override == 0 ? "auto" : override == 1 ? "game" : "off";
        }
    }
    __system_property_get("debug.prey.force_a8xx", force);
    int forced = !strcmp(force, "1");
    int gpu = forced || (rdvk_gpu_is_adreno8xx && rdvk_gpu_is_adreno8xx());
    int off = policy == 2 || (policy == 0 && gpu);
    uint64_t var = lookup_cvar(cpu, console, &blur);
    if (!var) return; /* Console/cvar registration may still be in progress. */
    float before = read_number(cpu, var, 0);
    int changed = policy != last_policy || gpu != last_gpu;
    int write = off ? before != 0 : blur.overridden;
    if ((off && (!blur.overridden || write)) || (!off && blur.overridden))
        apply_cvar(cpu, console, var, &blur, off, 0);
    if (changed || write)
        fprintf(stderr, "PREY_MOTION_BLUR policy=%s adreno8xx=%d before=%g effective=%g\n",
            policy_name, gpu, (double)before, (double)read_number(cpu, var, 0));
    last_policy = policy; last_gpu = gpu;
}

/* Guard each step of ArkPlayer::GetInstance (0x18157C9C0) during menu
 * transitions. The grant command uses a second global inventory service. */
static uint64_t local_player(CPU *cpu) {
    uint64_t game = rd64((prey_edition()->addresses.game));
    uint64_t framework = invoke(cpu, game, prey_edition()->offsets.game_framework, 0, NULL);
    uint64_t actors = invoke(cpu, framework, 0xc0, 0, NULL);
    return invoke(cpu, actors, 0x18, 0x7777, NULL);
}

void prey_android_submit_key(int keycode, int down) __attribute__((weak));
int prey_android_key_pair(int keycode) __attribute__((weak));

static void qa_load(CPU *cpu, enum QaLoadAction action) {
    if (action == QA_QUICKLOAD && prey_android_submit_key) {
        if (prey_android_key_pair) prey_android_key_pair(AKEYCODE_F9);
        else {
        prey_android_submit_key(AKEYCODE_F9, 1);
        prey_android_submit_key(AKEYCODE_F9, 0);
        }
        fprintf(stderr, "PREY_QA_CHEAT quickload=F9\n");
    } else if (action == QA_RELOAD) {
        /* Retail UIGameEvents::ReloadLevel (0x181827F40) schedules a map
         * command through IGameFramework. Its level system is set at
         * 0x1818275A7. Defer the level change until the message pump returns. */
        uint64_t framework = invoke(cpu, rd64((prey_edition()->addresses.game)), prey_edition()->offsets.game_framework, 0, NULL);
        uint64_t levels = invoke(cpu, framework, 0xb8, 0, NULL);
        uint64_t level = invoke(cpu, levels, 0x80, 0, NULL);
        uint64_t info = invoke(cpu, level, 0x10, 0, NULL);
        const char *name = (const char *)(uintptr_t)invoke(cpu, info, 8, 0, NULL);
        char command[128];
        if (name && *name && snprintf(command, sizeof command, "map %s", name) < (int)sizeof command) {
            method(cpu, framework, prey_edition()->offsets.framework_map_command, command, NULL);
            fprintf(stderr, "PREY_QA_CHEAT reload=%s\n", command);
        } else fprintf(stderr, "PREY_QA_CHEAT reload=unavailable\n");
    }
}

/* Retail 0x181588431 obtains the focus controller from the player components.
 * Its action handler equips the native highlight and closes all focus HUD movies.
 * A movie-only wheelClose leaves the focus action map and time dilation active. */
static int select_cycle_weapon(CPU *cpu, uint64_t focus, uint64_t player, int cycle) {
    /* spiralWheelHL (0x181383138) addresses abilities first, then weapons.
     * mouse_select_item (0x1813835C3) checks the selected weapon entity with
     * the equipment controller's predicate before asking it to equip. */
    uint64_t abilities = rd64(focus + 0x20), abilities_end = rd64(focus + 0x28);
    uint64_t weapons = rd64(focus + 0x38), weapons_end = rd64(focus + 0x40);
    if (abilities_end < abilities || !weapons || weapons_end <= weapons) return 0;
    uint64_t prefix = (abilities_end - abilities) / 8, count = (weapons_end - weapons) / 4;
    if (!count || prefix + count > INT32_MAX) return 0;
    uint64_t equipment = player + prey_edition()->offsets.player_equipment;
    unsigned equipped = rd32(equipment + 0x58);
    int step = cycle > 0 ? 1 : -1;
    int movie = abs(cycle) - 1, total = (int)count;
    int index = movie - (int)prefix;
    if (index < 0 || index >= total) index = step > 0 ? 0 : total - 1;
    for (int i = 0; equipped && i < total; ++i) {
        if (rd32(weapons + 4ULL * i) == equipped) {
            index = step > 0 ? (i + 1) % total : (i ? i - 1 : total - 1);
            break;
        }
    }
    unsigned before = rd32(focus + 0x84);
    for (int i = 0; i < total; ++i) {
        unsigned id = rd32(weapons + 4ULL * index);
        if (id && id != equipped && (call_guest(cpu, (prey_edition()->addresses.equipment_can_select), equipment, id, NULL) & 0xff)) {
            unsigned slot = (unsigned)prefix + index;
            wr32(focus + 0x84, slot);
            fprintf(stderr, "PREY_TOUCH_CYCLE_EQUIP dir=%d movie=%d highlight=%u slot=%u equipped=%u target=%u\n",
                    step, movie, before, slot, equipped, id);
            return 1;
        }
        index = step > 0 ? (index + 1) % total : (index ? index - 1 : total - 1);
    }
    fprintf(stderr, "PREY_TOUCH_CYCLE_EQUIP dir=%d movie=%d highlight=%u equipped=%u no_eligible_weapon\n",
            step, movie, before, equipped);
    return 0;
}

static void finish_focus(CPU *cpu, uint64_t player, unsigned code, int cycle, int slot) {
    if (!(prey_edition()->features & PREY_FEATURE_FOCUS)) return;
    uint64_t focus = rd64(player + prey_edition()->offsets.player_components + prey_edition()->offsets.focus_controller);
    uint64_t actions = rd64((prey_edition()->addresses.actions));
    if (!focus || !actions || !rd8(focus + 0x88)) return;
    if (code == SELECT_SPIRAL && slot >= 0) {
        uint64_t abilities = rd64(focus + 0x20), abilities_end = rd64(focus + 0x28);
        uint64_t weapons = rd64(focus + 0x38), weapons_end = rd64(focus + 0x40);
        if (abilities_end >= abilities && weapons_end >= weapons &&
            (unsigned)slot < (abilities_end - abilities) / 8 + (weapons_end - weapons) / 4) {
            /* The movie highlight and the native mouse_select_item index are independent. */
            wr32(focus + 0x84, (unsigned)slot);
            fprintf(stderr, "PREY_TOUCH_WHEEL equip_slot=%d\n", slot);
        } else code = CANCEL_SPIRAL;
    }
    if (code == SELECT_SPIRAL && cycle && !select_cycle_weapon(cpu, focus, player, cycle)) code = CANCEL_SPIRAL;
    /* mouse_select_item / mouse_cancel_select_item accept a single focus-only
     * press. The handler owns and releases its by-value CryString argument. */
    uint64_t action = rd64(actions + (code == SELECT_SPIRAL ? prey_edition()->offsets.focus_select_action : prey_edition()->offsets.focus_cancel_action));
    if (!action) return;
    CPU call = *cpu;
    uint64_t arg = (cpu->rsp - 32) & ~UINT64_C(15);
    wr32(action - 12, rd32(action - 12) + 1);
    wr64(arg, action);
    call.rsp = arg - 40;
    wr64(call.rsp, 0);
    call.rcx = focus;
    call.rdx = arg;
    call.r8 = 1;
    call.xmm[3].f32[0] = 1.0f;
    dispatch(&call, (prey_edition()->addresses.select_ability));
}

static void update_scope(uint64_t player) {
    if (!(prey_edition()->features & PREY_FEATURE_SCOPE)) return;
    int epoch = atomic_load(&hud_epoch);
    if (atomic_load(&capabilities) < 0) return;
    uint64_t psi = player ? rd64(player + prey_edition()->offsets.player_components) : 0;
    if (!psi) return;
    /* 0x181568212 follows player+0x678 to component+0x290. Its serializer
     * 0x1815D8F30 names byte +0x10a ArkPsiScanningComponent/available. */
    unsigned bit = rd8(psi + 0x290 + 0x10a) ? 16 : 0;
    pthread_mutex_lock(&state_lock);
    if (epoch == atomic_load(&hud_epoch) && atomic_load(&capabilities) >= 0) {
        reports[HUD_SCOPE] = bit;
        publish_mask((atomic_load(&capabilities) & ~16) | bit, HUD_SCOPE);
    }
    pthread_mutex_unlock(&state_lock);
}

static int inventory_ready(void) {
    uint64_t game = rd64((prey_edition()->addresses.ark_game));
    uint64_t service = game ? rd64(game + prey_edition()->offsets.ark_inventory_service) : 0;
    return service && rd64(service + prey_edition()->offsets.inventory_service_ready) && rd64((prey_edition()->addresses.environment));
}

/* Base preserves the console's owner field. Whiplash's ISystem receiver is
 * independently anchored by the retail g_godMode lookup. */
static uint64_t settings_system(uint64_t console) {
    return prey_edition()->offsets.console_system
        ? rd64(console + prey_edition()->offsets.console_system)
        : rd64(prey_edition()->addresses.settings_system);
}

/* Brush setup at 0x1801FB950 copies cast eligibility into render-node flags.
 * Apply before level creation. These CVars do not require a live player. */
static int apply_shadows(CPU *cpu, uint64_t console, int mode) {
    uint64_t s = lookup_cvar(cpu, console, &shadows);
    uint64_t q = lookup_cvar(cpu, console, &shader);
    if (((mode || shadows.overridden) && !s) || ((mode == 2 || shader.overridden) && !q)) return 0;
    for (size_t i = 0; i < sizeof shadow_floors / sizeof shadow_floors[0]; ++i) {
        PortCvar *caster = &shadow_floors[i].cvar;
        if (mode != 2 && !caster->overridden) continue;
        uint64_t var = lookup_cvar(cpu, console, caster);
        if (!var) return 0;
        float current = read_number(cpu, var, caster->floating);
        apply_cvar(cpu, console, var, caster, mode == 2, fmaxf(current, shadow_floors[i].minimum));
    }
    apply_cvar(cpu, console, s, &shadows, mode != 0, mode == 2);
    /* q_ShaderShadow=0 is the old phone override. Preserve higher game quality. */
    float quality = mode == 2 ? read_number(cpu, q, 0) : 0;
    apply_cvar(cpu, console, q, &shader, mode == 2, fmaxf(1, quality));
    return 1;
}

/* VF_CHEAT commands consult CSystem::IsDevMode during execution. Limit
 * SetDevMode to the synchronous call and preserve an existing QA session. */
static int begin_cheat(CPU *cpu, uint64_t system, unsigned id) {
    if (id == AMMO || (uint8_t)invoke(cpu, system, prey_edition()->offsets.system_is_dev, 0, NULL)) return 0;
    call_guest(cpu, (prey_edition()->addresses.set_dev_mode), system, 1, NULL);
    return 1;
}

#include "prey_qa_travel.inc"

static int update_player_cheat(CPU *cpu, uint64_t console, unsigned id, int restore) {
    if (id >= TRAVEL_FIRST)
        return !restore && id < CHEAT_COUNT && qa_travel(cpu, console, qa_destinations[id - TRAVEL_FIRST].level);
    uint64_t system = settings_system(console);
    if (id != AMMO && virtual_method(system, prey_edition()->offsets.system_is_dev) != (prey_edition()->addresses.is_dev_mode)) return 0;
    PortCvar *setting = &cheats_catalog[id].cvar;
    uint64_t var = setting->name ? lookup_cvar(cpu, console, setting) : 0;
    if ((setting->name && !var) || (cheats_catalog[id].grants[0] && !inventory_ready())) return 0;
    char heal[48];
    if (id == HEAL) {
        /* pl_health at 0x1817177E0 queries this actor's max in engine units. */
        uint64_t framework = invoke(cpu, rd64((prey_edition()->addresses.game)), prey_edition()->offsets.game_framework, 0, NULL);
        uint64_t actor = invoke(cpu, framework, prey_edition()->offsets.framework_local_actor, 0, NULL);
        float maximum = 0;
        invoke(cpu, actor, 0xf0, 0, &maximum);
        if (!(maximum > 0) || !isfinite(maximum)) return 0;
        snprintf(heal, sizeof heal, "pl_health %.9g", (double)maximum);
    }
    int temporary_dev = begin_cheat(cpu, system, id);
    int applied = 1;
    if (var) {
        float on = cheats_catalog[id].on;
        int was_on = read_number(cpu, var, setting->floating) == on;
        if (setting->overridden && was_on != (setting->baseline == on)) restore = 1;
        float value = restore ? setting->baseline : was_on ? cheats_catalog[id].off : on;
        apply_cvar(cpu, console, var, setting, !restore, value);
        applied = read_number(cpu, var, setting->floating) == value;
    } else if (id == HEAL) {
        method(cpu, console, 0x120, heal, NULL);
    } else {
        for (const char **line = cheats_catalog[id].grants; *line; ++line)
            method(cpu, console, 0x120, *line, NULL);
    }
    if (temporary_dev) call_guest(cpu, (prey_edition()->addresses.set_dev_mode), system, 0, NULL);
    return applied;
}

static int apply_settings(CPU *cpu, uint64_t console, int center, int cheats) {
    uint64_t r = lookup_cvar(cpu, console, &reticle);
    /* Retail registers g_reticleYPercentage at 0.5 (0x181C7EB24); the PC
     * position below centre is the shipped game.cfg value 0.575. Always
     * write one of the two so the toggle has a visible effect. */
    if (!r || !rd64((prey_edition()->addresses.renderer))) return 0;
    apply_cvar(cpu, console, r, &reticle, 1, center ? 0.5f : 0.575f);
    uint64_t system = settings_system(console);
    int dev = virtual_method(system, prey_edition()->offsets.system_is_dev) == (prey_edition()->addresses.is_dev_mode);
    int choices = 0, complete = 1, inventory = inventory_ready();
    for (unsigned id = 0; id < CHEAT_COUNT; ++id) {
        PortCvar *setting = &cheats_catalog[id].cvar;
        int available = id >= TRAVEL_FIRST ? prey_edition_is_base() :
            setting->name ? lookup_cvar(cpu, console, setting) != 0 : id == HEAL || inventory;
        if ((id == AMMO || dev) && available)
            choices |= 1 << id;
        if (!cheats && setting->overridden && !update_player_cheat(cpu, console, id, 1)) complete = 0;
    }
    if (atomic_exchange(&cheat_choices, choices) != choices)
        fprintf(stderr, "PREY_CHEAT choices=%d dev_supported=%d\n", choices, dev);
    return complete;
}

static char render_cvars[1024];
void prey_diag_graphics(char* dst, size_t cap) {
    pthread_mutex_lock(&state_lock);
    snprintf(dst, cap, "%s", render_cvars);
    pthread_mutex_unlock(&state_lock);
    atomic_fetch_or(&pending, SAMPLE_GRAPHICS);
}

static void sample_graphics(CPU* cpu, uint64_t console) {
    static PortCvar fields[] = {
        {"sys_spec"}, {"sys_spec_water"}, {"sys_spec_volumetriceffects"}, {"sys_spec_postprocessing"},
        {"sys_spec_physics"}, {"sys_spec_light"}, {"sys_spec_gameeffects"}, {"sys_spec_particles"},
        {"sys_spec_shading"}, {"sys_spec_texture"}, {"sys_spec_shadows"}, {"sys_spec_objectdetail"},
        {"r_AntialiasingMode"}, {"r_MotionBlur"}, {"r_TexMaxAnisotropy"}, {"r_arkssr"}, {"r_arkssdo"},
        {"r_VSync"}, {"r_Width"}, {"r_Height"}, {"sys_MaxFPS"}, {"e_Shadows"}, {"q_ShaderShadow"},
        {"cl_hfov", 1}, {"r_DeferredShadingTiled"}, {"r_ssdo"}, {"r_ssdoHalfRes"}
    };
    char row[sizeof render_cvars] = "live";
    size_t used = strlen(row);
    for (unsigned i=0; i<sizeof fields/sizeof *fields; ++i) {
        uint64_t var = lookup_cvar(cpu, console, &fields[i]);
        if (!var) continue;
        int n = snprintf(row+used, sizeof row-used, " %s=%g", fields[i].name,
            (double)read_number(cpu,var,fields[i].floating));
        if (n < 0 || (size_t)n >= sizeof row-used) break;
        used += n;
    }
    pthread_mutex_lock(&state_lock);
    snprintf(render_cvars, sizeof render_cvars, "%s", row);
    pthread_mutex_unlock(&state_lock);
}

/* A renderer-backed console can apply caster policy before level creation.
 * Standalone host users defer grouped settings until the player is available. */
static int pump_shadows(CPU *cpu, uint64_t console) {
    if (!(atomic_load(&pending) & APPLY_SHADOWS)) return 1;
    pthread_mutex_lock(&state_lock);
    atomic_fetch_and(&pending, ~APPLY_SHADOWS);
    int mode = shadow_mode;
    pthread_mutex_unlock(&state_lock);
    if (apply_shadows(cpu, console, mode)) return 1;
    atomic_fetch_or(&pending, APPLY_SHADOWS);
    return 0;
}

/* A confirmed edition switch uses the retail console's quit command on the game
 * thread. It lets the engine flush profiles, saves and renderer caches normally.
 * No timer or Android lifecycle callback is allowed to kill the process here. */
static atomic_int edition_quit_pending, edition_quit_result, edition_main_menu, edition_menu_probe;
static uint64_t edition_menu_sample;
static int edition_has_no_level(CPU *cpu) {
    if (!atomic_load(&ready) || prey_ui_mode() != 0 || !prey_edition()->addresses.game) return 0;
    uint64_t game = rd64(prey_edition()->addresses.game);
    uint64_t framework = invoke(cpu, game, prey_edition()->offsets.game_framework, 0, NULL);
    uint64_t levels = invoke(cpu, framework, 0xb8, 0, NULL);
    return virtual_method(levels, 0x80) && !invoke(cpu, levels, 0x80, 0, NULL);
}
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeEditionMainMenu(JNIEnv *env, jclass cls) {
    atomic_store(&edition_menu_probe, 1);
    return atomic_load(&edition_main_menu) && prey_ui_mode() == 0;
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeEditionQuitResult(JNIEnv *env, jclass cls) {
    return atomic_load(&edition_quit_result);
}
JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(JNIEnv *env, jclass cls) {
    atomic_store(&edition_quit_pending,0);
    int queued=1;atomic_compare_exchange_strong(&edition_quit_result,&queued,-1);
    return atomic_load(&edition_quit_result);
}
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeQuitForEdition(JNIEnv *env, jclass cls) {
    if (!atomic_load(&edition_main_menu) || prey_ui_mode() != 0) { atomic_store(&edition_quit_pending,0); atomic_store(&edition_quit_result,-1); return 0; }
    atomic_store(&edition_quit_result,1); atomic_store(&edition_quit_pending,1); return 1;
}
static void pump_edition_switch(CPU *cpu) {
    if (!game_thread || pumping || !atomic_load(&edition_quit_pending) || !prey_edition()->addresses.console) return;
    if (!edition_has_no_level(cpu)) { atomic_store(&edition_quit_pending, 0); int queued=1;atomic_compare_exchange_strong(&edition_quit_result,&queued,-1); return; }
    uint64_t console = rd64(prey_edition()->addresses.console);
    if (!virtual_method(console, 0x120)) { atomic_store(&edition_quit_pending,0); int queued=1;atomic_compare_exchange_strong(&edition_quit_result,&queued,-1); return; }
    int queued=1;
    if (!atomic_compare_exchange_strong(&edition_quit_result,&queued,2)) return;
    pumping = 1;
    atomic_store(&edition_quit_pending, 0);
    fprintf(stderr, "PREY_EDITION_SWITCH retail_quit\n");
    method(cpu, console, 0x120, "quit", NULL);
    pumping = 0;
}

void prey_port_pump(CPU *cpu) {
    if (game_thread && !pumping && atomic_load(&edition_menu_probe) && monotonic_ms() >= edition_menu_sample) {
        atomic_store(&edition_menu_probe, 0);
        edition_menu_sample = monotonic_ms() + 250;
        pumping = 1;
        atomic_store(&edition_main_menu, edition_has_no_level(cpu));
        pumping = 0;
    }
    pump_edition_switch(cpu);
    if (!prey_edition()->addresses.console || !prey_edition()->addresses.game || !prey_edition()->addresses.ark_game) return;
    if (!game_thread || pumping || !atomic_load(&ready)) return;
    uint64_t now = monotonic_ms();
    int motion_due = rdvk_gpu_is_adreno8xx && now >= motion_blur_next;
    if (!motion_due && !atomic_load(&pending)) return;
    int player_work = prey_ui_mode() == 1 && atomic_load(&capabilities) >= 0 && atomic_exchange(&world_frame, 0);
    if (!player_work && !motion_due && !(atomic_load(&pending) & SAMPLE_GRAPHICS) &&
        !(rdvk_gpu_is_adreno8xx && (atomic_load(&pending) & APPLY_SHADOWS))) return;
    uint64_t console = rd64((prey_edition()->addresses.console));
    if (!virtual_method(console, 0xb8) || !virtual_method(console, 0x120)) return;
    pumping = 1;
    uint32_t error = win64_get_error();
    if (motion_due || (atomic_load(&pending) & (APPLY_SHADOWS | SAMPLE_GRAPHICS))) {
        motion_blur_next = now + 1000;
        enforce_motion_blur(cpu, console);
    }
    if (rdvk_gpu_is_adreno8xx) pump_shadows(cpu, console);
    if ((atomic_load(&pending) & SAMPLE_GRAPHICS) && (atomic_fetch_and(&pending, ~SAMPLE_GRAPHICS) & SAMPLE_GRAPHICS))
        sample_graphics(cpu,console);
    if (!player_work) goto done;
    /* The reticle CVar callback at 0x181726F20 passes ArkPlayer::GetInstance()
     * straight to 0x181583A30. A live IConsole alone also exists on the title. */
    uint64_t player = local_player(cpu);
    if (!player) goto done;
    if (!rdvk_gpu_is_adreno8xx && !pump_shadows(cpu, console)) goto done;
    pthread_mutex_lock(&state_lock);
    int work = atomic_fetch_and(&pending, APPLY_SHADOWS | SAMPLE_GRAPHICS) & ~(APPLY_SHADOWS | SAMPLE_GRAPHICS);
    unsigned release = work & FINISH_FOCUS ? atomic_exchange(&focus_action, 0) : 0;
    int cycle = cycle_selection, slot = tapped_spiral_slot;
    int center = centered, cheats = cheats_enabled;
    pthread_mutex_unlock(&state_lock);
    if (release) finish_focus(cpu, player, release, cycle, slot);
    if ((work & APPLY_SETTINGS) && !apply_settings(cpu, console, center, cheats))
        atomic_fetch_or(&pending, APPLY_SETTINGS);
    if (work & PROBE_PLAYER) update_scope(player);
    if ((work & APPLY_SSDO) && rdvk_gpu_is_adreno8xx) {
        static int half = -1, last_preset = -1, last_mode = -1, last_enabled = -1;
        if (half < 0) {
            char value[PROP_VALUE_MAX] = {0};
            __system_property_get("debug.prey.ssdo_half", value);
            half = strcmp(value, "0") != 0; // W128 three-scene gate passed; 0 restores stock High mode 2
        }
        int preset = (int)rd32((prey_edition()->addresses.render_preset));
        int mode = (int)rd32((prey_edition()->addresses.render_mode));
        int enabled = (int)rd32((prey_edition()->addresses.render_enabled));
        if (preset == 1 && enabled == 1 && (mode == 2 || mode == 3)) {
            mode = half ? 3 : 2;
            wr32((prey_edition()->addresses.render_mode), mode);
        }
        if (preset != last_preset || mode != last_mode || enabled != last_enabled) {
            fprintf(stderr, "PREY_SSDO preset=%d enabled=%d halfres=%d requested=%d\n",preset,enabled,mode,half);
            last_preset = preset; last_mode = mode; last_enabled = enabled;
        }
    }
    while (work & RUN_CHEATS) {
        pthread_mutex_lock(&state_lock);
        if (!count || !cheats_enabled || atomic_load(&capabilities) < 0) {
            pthread_mutex_unlock(&state_lock);
            break;
        }
        unsigned id = fifo[head];
        head = (head + 1) % (sizeof fifo / sizeof *fifo);
        --count;
        pthread_mutex_unlock(&state_lock);
        if (!(atomic_load(&cheat_choices) & (1 << id)) || !local_player(cpu)) {
            fprintf(stderr, "PREY_CHEAT id=%u unavailable\n", id);
            if (id >= TRAVEL_FIRST) {
                pthread_mutex_lock(&state_lock); travel_pending = 0; pthread_mutex_unlock(&state_lock);
            }
            continue;
        }
        int dispatched = update_player_cheat(cpu, console, id, 0);
        fprintf(stderr, "PREY_CHEAT id=%u dispatched=%d\n", id, dispatched);
        if (id >= TRAVEL_FIRST) {
            if (dispatched) goto done;
            pthread_mutex_lock(&state_lock); travel_pending = 0; pthread_mutex_unlock(&state_lock);
        }
    }
    if ((work & QA_TRAVEL) && qa_travel_poll(cpu, console)) goto done;
    if (work & QA_CHEATS) {
        const char *line;
        int inventory = inventory_ready();
        int live_sent = 0;
        while ((line = prey_qa_cheats_take(inventory)) ||
               (!live_sent++ && (line = prey_qa_live_take()))) {
            /* Retail startup only recognizes nodevmode. Use its own
             * SetDevMode routine on the verified CSystem in QA sessions. */
            uint64_t system = settings_system(console);
            if (virtual_method(system, prey_edition()->offsets.system_is_dev) == (prey_edition()->addresses.is_dev_mode) &&
                !(uint8_t)invoke(cpu, system, prey_edition()->offsets.system_is_dev, 0, NULL))
                call_guest(cpu, (prey_edition()->addresses.set_dev_mode), system, 1, NULL);
            /* Same view matrix as the retail goto command at 0x181716142. */
            uint64_t view = (!strncmp(line, "goto ", 5) || !strncmp(line, "g_godMode ", 10))
                ? invoke(cpu, rd64((prey_edition()->addresses.engine_3d)), 0x190, 0, NULL) : 0;
            if (view) fprintf(stderr, "PREY_QA_CHEAT view=%g,%g,%g engine_dev=%d\n",
                (double)rdf32(view + 12), (double)rdf32(view + 28), (double)rdf32(view + 44),
                (int)(uint8_t)invoke(cpu, system, prey_edition()->offsets.system_is_dev, 0, NULL));
            method(cpu, console, 0x120, line, NULL);
            fprintf(stderr, "PREY_QA_CHEAT ran=%s\n", line);
            char name[96];
            if (sscanf(line, "%95s", name) == 1 &&
                (!strcmp(name, "g_godMode") || !strcmp(name, "g_infiniteAmmo") ||
                 !strcmp(name, "p_fly_mode") || !strcmp(name, "pl_infinite_stamina") ||
                 !strcmp(name, "pl_infiniteNeuromods") || !strcmp(name, "t_Scale"))) {
                PortCvar setting = {name, 1};
                uint64_t var = lookup_cvar(cpu, console, &setting);
                if (var) fprintf(stderr, "PREY_QA_CHEAT cvar=%s effective=%g\n",
                    name, (double)read_number(cpu, var, 1));
            }
        }
        qa_load(cpu, prey_qa_cheats_take_load());
        if (prey_qa_cheats_waiting()) atomic_fetch_or(&pending, QA_CHEATS);
    }
done:
    win64_set_error(error);
    pumping = 0;
}
