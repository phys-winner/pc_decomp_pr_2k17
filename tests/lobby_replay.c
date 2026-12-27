/* Host replay. The two retail Key methods below model only the GFx Value ABI. */
#include <assert.h>
#include "prey_port_settings.h"
#include "prey_edition.h"
#include "prey_playtest.c"
#include <jni.h>
#include "../android/app/touch_context.h"
#include "ui_frame_draws.inc"
#include <sys/mman.h>

void prey_movie_get_ascii(CPU *c);
void prey_fscommand(CPU *c);
void prey_hack_state(char *state, size_t capacity);
jint Java_com_prey_staticrecomp_GameActivity_nativeCapabilityMask(JNIEnv *, jclass);
jboolean Java_com_prey_staticrecomp_GameActivity_nativeConfirmWheel(JNIEnv *, jclass);
jboolean Java_com_prey_staticrecomp_GameActivity_nativeWheelConfirmPending(JNIEnv *, jclass);
jboolean Java_com_prey_staticrecomp_GameActivity_nativeCancelWheel(JNIEnv *, jclass);
void Java_com_prey_staticrecomp_GameActivity_nativePortSettings(JNIEnv *, jclass, jboolean, jint, jint, jboolean, jboolean);

prey_memory_budget prey_budget;
rdvk_memory_stats prey_gpu_memory;
void prey_aasink_load_event(const char *kind, const char *detail) { (void)kind; (void)detail; }

static uint64_t argument[2], result[2], call[8];
static int forwards, edition_dialogs, prey_dialogs, mooncrash_dialogs;
void L_000181871A20(CPU *c) {
    assert(c->rdx == 2);
    c->rax = (uintptr_t)argument;
    c->rsp += 8;
}
void L_0001819661D0(CPU *c) {
    assert(c->rcx == (uintptr_t)call);
    result[0] = 4;
    result[1] = 0;
    c->rsp += 8;
}
void L_0001802FC410(CPU *c) { ++forwards; c->rsp += 8; }
/* Use the production base address table with the replay's guest method stubs. */
static const PreyEditionDesc replay_edition = {
    .features=PREY_FEATURE_FOCUS|PREY_FEATURE_SCOPE,
    .offsets={
#include "../android/editions/base_offsets.inc"
    },
    .addresses = {
#include "../android/editions/base_addresses.inc"
    },
    .originals = {
        .movie_argument = L_000181871A20,
        .movie_get_ascii = L_0001819661D0,
        .fscommand = L_0001802FC410,
    },
};
const PreyEditionDesc *prey_active_edition = &replay_edition;
int prey_is_whiplash;

int prey_screen_size(int *width, int *height) { return 0; }
int prey_android_display_option(int operation) { return 0; }
void prey_any_key_prompt_state(unsigned prompt, int open) { (void)prompt; (void)open; }
unsigned prey_movie_cursor_value(unsigned selector) { abort(); }

static unsigned key(unsigned selector, int use_double) {
    CPU c = {.rcx = (uintptr_t)call, .rsp = 64};
    call[1] = (uintptr_t)result;
    call[7] = 3;
    argument[0] = use_double ? 3 : 4;
    if (use_double) {
        double value = selector;
        memcpy(argument + 1, &value, sizeof value);
    } else argument[1] = selector;
    prey_movie_get_ascii(&c);
    assert(c.rsp == 72 && result[0] == 4);
    return result[1];
}

static void fs(const char *cmd, const char *args) {
    CPU c = {.rdx = (uintptr_t)cmd, .r8 = (uintptr_t)args, .rsp = 64};
    prey_fscommand(&c);
    assert(c.rsp == 72);
}
static int mask(void) {
    return Java_com_prey_staticrecomp_GameActivity_nativeCapabilityMask(NULL, NULL);
}
static void frame(int cursor, unsigned draws) {
    prey_ui_cursor_count(cursor);
    prey_ui_frame_draws(draws);
    Frame f = sample(prey_pt_now(), 0);
    row("PREY_PT", &f, &f.totals, 0, 0, 0, UNKNOWN, UNKNOWN);
}

/* The retail callback needs the actor returned by game -> framework -> actors
 * and the +0x2d0 settings singleton. Model the guest ABI at its real globals. */
static uint64_t game_vt[16], framework_vt[32], actors_vt[4], console_vt[40], var_vt[5];
static uint64_t game, framework, actors, console[66], reticle, shadow, player[700];
static uint64_t focus[32], focus_actions[284];
static uint32_t focus_string[5];
static unsigned focus_calls;
static int expected_highlight = -1;
static int have_player, have_shadow, dispatches, writes;
static uint64_t levels, levels_vt[17];
static int have_level, edition_quits;
jboolean Java_com_prey_staticrecomp_GameActivity_nativeEditionMainMenu(JNIEnv *, jclass);
jboolean Java_com_prey_staticrecomp_GameActivity_nativeQuitForEdition(JNIEnv *, jclass);
jint Java_com_prey_staticrecomp_GameActivity_nativeEditionQuitResult(JNIEnv *, jclass);
void Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(JNIEnv *, jclass);
static float reticle_value = .575f;
static int shadow_value = 1;

uint32_t win64_get_error(void) { return 17; }
void win64_set_error(uint32_t error) { assert(error == 17); }

void dispatch(CPU *cpu, uint64_t target) {
    assert(cpu->rcx && target);
    ++dispatches;
    if (target == UINT64_C(0x181273F90)) {
        assert(cpu->rcx == (uintptr_t)player + 0x14b8);
        cpu->rax = cpu->rdx == 77 || cpu->rdx == 99;
        return;
    }
    if (target == UINT64_C(0x1813831C0)) {
        assert(cpu->rcx == (uintptr_t)focus && rd64(cpu->rdx) == (uintptr_t)(focus_string + 3));
        assert(cpu->r8 == 1 && cpu->xmm[3].f32[0] == 1.0f);
        if (expected_highlight >= 0) assert(rd32((uintptr_t)focus + 0x84) == (unsigned)expected_highlight);
        assert(focus_string[0] == 2 && (cpu->rsp & 15) == 8);
        --focus_string[0]; // Retail destroys the owned action string on return.
        ++focus_calls;
        fs("portWheel", "2");
        return;
    }
    switch (target) {
    case 1: cpu->rax = (uintptr_t)&framework; break;
    case 2: cpu->rax = (uintptr_t)&actors; break;
    case 3:
        assert(cpu->rdx == 0x7777);
        cpu->rax = have_player ? (uintptr_t)player : 0;
        break;
    case 4: {
        const char *name = (void *)(uintptr_t)cpu->rdx;
        cpu->rax = !strcmp(name, "g_reticleYPercentage") ? (uintptr_t)&reticle :
                   have_shadow && !strcmp(name, "e_Shadows") ? (uintptr_t)&shadow : 0;
        break;
    }
    case 5: {
        const char *command = (void *)(uintptr_t)cpu->rdx;
        if (!strcmp(command, "quit")) { ++edition_quits; break; }
        assert(have_player && prey_ui_mode() == 1);
        if (!strcmp(command, "g_reticleYPercentage 0.5")) reticle_value = .5f;
        else if (!strcmp(command, "e_Shadows 0")) shadow_value = 0;
        else abort();
        ++writes;
        break;
    }
    case 6: cpu->xmm[0].f32[0] = reticle_value; break;
    case 7: cpu->rax = shadow_value; break;
    case 8: cpu->rax = (uintptr_t)&levels; break;
    case 9: cpu->rax = have_level ? (uintptr_t)player : 0; break;
    default: abort();
    }
}

static void settings_replay(void) {
    uint64_t stack[256];
    CPU cpu = {.rsp = (uintptr_t)(stack + 256)};
    for (uint64_t page = 0x18224d000; ; page = 0x182c16000) {
        assert(mmap((void *)(uintptr_t)page, 4096, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == (void *)(uintptr_t)page);
        if (page == 0x182c16000) break;
    }
    game = (uintptr_t)game_vt; game_vt[0x70/8] = 1;
    framework = (uintptr_t)framework_vt; framework_vt[0xc0/8] = 2;
    actors = (uintptr_t)actors_vt; actors_vt[0x18/8] = 3;
    console[0] = (uintptr_t)console_vt; console_vt[0xb8/8] = 4;
    reticle = shadow = (uintptr_t)var_vt;
    var_vt[0x20/8] = 6; var_vt[0x10/8] = 7;
    wr64(0x18224da28, (uintptr_t)&game);
    prey_port_first_frame();
    prey_port_enter_game_thread();
    prey_ui_cursor_count(0);
    Java_com_prey_staticrecomp_GameActivity_nativePortSettings(NULL,NULL,1,105,1,1,0);
    prey_port_pump(&cpu);
    wr64(0x18224da40, (uintptr_t)console);
    console_vt[0x120/8] = 5;
    prey_port_hud_caps(0);
    prey_ui_frame_draws(1432); // Visible title/menu pointer with a stale world and HUD.
    prey_port_pump(&cpu);
    assert(!dispatches);
    fs("portLoad", "");
    prey_port_hud_caps(0);
    prey_ui_cursor_count(-1);
    prey_port_pump(&cpu); // Previous level's frame is invalid after load start.
    assert(!dispatches);
    // T35: without the post-load prompt, controls stay hidden for 59 world
    // frames. Keep ExecuteString available here to catch premature dispatch.
    for (unsigned i = 0; i < 59; ++i) {
        prey_ui_frame_draws(1432);
        assert(prey_ui_mode() == 0);
        prey_port_pump(&cpu);
        assert(!dispatches);
    }
    console_vt[0x120/8] = 0;
    prey_ui_frame_draws(1432); // The 60th world frame releases the load gate.
    assert(prey_ui_mode() == 1);
    prey_port_pump(&cpu); // Missing ExecuteString.
    assert(!dispatches);
    console_vt[0x120/8] = 5;
    prey_ui_frame_draws(1432);
    prey_port_pump(&cpu);
    assert(dispatches == 3 && !writes); // Retail lookup returned no local actor.
    have_player = 1;
    prey_ui_frame_draws(1432);
    prey_port_pump(&cpu);
    assert(!writes); // Missing CVars and reticle singleton.
    wr64(0x182c16830, (uintptr_t)player);
    prey_ui_frame_draws(1432);
    prey_port_pump(&cpu);
    assert(!writes); // Still missing e_Shadows.
    have_shadow = 1;
    prey_ui_frame_draws(1432);
    prey_port_pump(&cpu);
    assert(writes == 2 && reticle_value == .5f && shadow_value == 0);
    int completed = dispatches;
    prey_ui_frame_draws(1432);
    prey_port_pump(&cpu);
    assert(dispatches == completed);
    player[(0x678 + 0x118)/8] = (uintptr_t)focus;
    ((uint8_t *)focus)[0x88] = 1;
    wr64(0x182c16838, (uintptr_t)focus_actions);
    focus_string[0] = 1;
    for (unsigned i = 0; i < 4; ++i) {
        // Only populate the expected retail action for this gesture.
        unsigned cancel = i & 1;
        unsigned slot = (cancel ? 0x8d8 : 0x8c8)/8;
        focus_actions[slot] = (uintptr_t)(focus_string + 3);
        fs("portWheel", "3");
        if (i >= 2) fs("portFinishCycle", cancel ? "cancel" : "select");
        else if (cancel) assert(Java_com_prey_staticrecomp_GameActivity_nativeCancelWheel(NULL,NULL));
        else assert(Java_com_prey_staticrecomp_GameActivity_nativeConfirmWheel(NULL,NULL));
        assert(key(20574, 0) == 2 + cancel);
        prey_ui_frame_draws(1432);
        prey_port_pump(&cpu);
        assert(focus_calls == i + 1 && focus_string[0] == 1);
        assert(!Java_com_prey_staticrecomp_GameActivity_nativeWheelConfirmPending(NULL,NULL));
        focus_actions[slot] = 0;
    }
    // Two ability slots precede weapons. Slot 3 is unavailable and the HUD
    // still reports slot 0 even after equipping slot 4 in the native controller.
    uint64_t ability_entries[2] = {0};
    uint32_t ids[] = {77,88,99};
    focus[0x20/8] = (uintptr_t)ability_entries;
    focus[0x28/8] = (uintptr_t)(ability_entries + 2);
    focus[0x38/8] = (uintptr_t)ids;
    focus[0x40/8] = (uintptr_t)(ids + 3);
    focus_actions[0x8c8/8] = (uintptr_t)(focus_string + 3);
    for (unsigned i = 0; i < 2; ++i) {
        wr32((uintptr_t)player + 0x1510, i ? 99 : 77);
        wr32((uintptr_t)focus + 0x84, 0);
        expected_highlight = i ? 2 : 4;
        fs("portWheel", "3");
        fs("portFinishCycle", i ? "-1" : "1");
        assert(key(20574, 0) == 2);
        prey_ui_frame_draws(1432);
        prey_port_pump(&cpu);
        assert(focus_calls == 5 + i);
    }
}
static void edition_switch_replay(void) {
    uint64_t stack[256]; CPU cpu = {.rsp = (uintptr_t)(stack + 256)};
    framework_vt[0xb8/8] = 8; levels = (uintptr_t)levels_vt; levels_vt[0x80/8] = 9;
    prey_ui_cursor_count(0); fs("portTouchContext", "16");
    struct timespec settle = {0, 260000000};
    have_level = 1;
    Java_com_prey_staticrecomp_GameActivity_nativeEditionMainMenu(NULL,NULL);
    nanosleep(&settle,NULL); prey_port_pump(&cpu);
    assert(!Java_com_prey_staticrecomp_GameActivity_nativeEditionMainMenu(NULL,NULL));
    Java_com_prey_staticrecomp_GameActivity_nativeQuitForEdition(NULL,NULL);prey_port_pump(&cpu);
    assert(!edition_quits && Java_com_prey_staticrecomp_GameActivity_nativeEditionQuitResult(NULL,NULL)==-1); // A paused campaign is not the main menu.
    have_level = 0; nanosleep(&settle,NULL);prey_port_pump(&cpu);
    assert(Java_com_prey_staticrecomp_GameActivity_nativeEditionMainMenu(NULL,NULL));
    Java_com_prey_staticrecomp_GameActivity_nativeQuitForEdition(NULL,NULL);
    have_level = 1;prey_port_pump(&cpu);assert(!edition_quits && Java_com_prey_staticrecomp_GameActivity_nativeEditionQuitResult(NULL,NULL)==-1); // Reject a load racing the Java confirmation.
    have_level = 0;
    assert(Java_com_prey_staticrecomp_GameActivity_nativeQuitForEdition(NULL,NULL));
    assert(Java_com_prey_staticrecomp_GameActivity_nativeEditionQuitResult(NULL,NULL)==1);
    Java_com_prey_staticrecomp_GameActivity_nativeCancelEditionQuit(NULL,NULL);prey_port_pump(&cpu);assert(!edition_quits);
    assert(Java_com_prey_staticrecomp_GameActivity_nativeQuitForEdition(NULL,NULL));prey_port_pump(&cpu);
    assert(edition_quits == 1 && Java_com_prey_staticrecomp_GameActivity_nativeEditionQuitResult(NULL,NULL)==2);
}
int main(void) {
    PreyEditionDesc whiplash = replay_edition;
    whiplash.relaunch_command = "RelaunchPrey";
    prey_active_edition = &whiplash;
    prey_is_whiplash = 1;
    fs("MainMenuSelect", "RelaunchPrey");
    assert(edition_dialogs == 1 && forwards == 0);
    fs("MainMenuSelect", "Continue");
    assert(edition_dialogs == 1 && forwards == 1);
    prey_active_edition = &replay_edition;
    prey_is_whiplash = 0;
    fs("MainMenuSelect", "RelaunchWhiplash");
    assert(edition_dialogs == 2 && prey_dialogs == 1 && mooncrash_dialogs == 1);
    fs("MainMenuSelect", "RelaunchMooncrash");
    fs("portSwitchEdition", "");
    assert(edition_dialogs == 4 && mooncrash_dialogs == 3 && forwards == 1);
    prey_active_edition = &whiplash;
    prey_is_whiplash = 1;
    fs("portSwitchEdition", "");
    assert(edition_dialogs == 5 && prey_dialogs == 2 && forwards == 1);
    prey_active_edition = &replay_edition;
    prey_is_whiplash = 0;
    forwards = 0;
    log_file = stdout;
    fs("portLoad", "");
    assert(mask() == -1);
    frame(-1, 22);
    unsigned selector;
    int i = 0;
    while (scanf("%u", &selector) == 1) assert(key(selector, ++i % 2) == 1);
    assert(i > 0 && mask() == (9 | 10 | 4 | 32 | 64));
    // Let T35's no-prompt load gate settle before sampling the world scene.
    for (unsigned n = 0; n < 59; ++n) prey_ui_frame_draws(1433);
    frame(-1, 1433);
    uint64_t end = LOAD(last_event);
    fs("loadingScreenEnd", "true");
    assert(forwards == 1 && LOAD(last_event) == end);
    fs("portLoad", "");
    assert(mask() == -1 && key(20567, 0) == 2);
    fs("portCaps", "bad");
    assert(mask() == -1);
    fs("portCaps", "0");
    assert(mask() == 0);
    assert(key(HUD_CAPS_SELECTOR + 1023, 0) == 1 && mask() == 1023);
    assert(key(HUD_CAPS_SELECTOR + 1024 * HUD_CAPS_SOURCES, 1) == 0);
    assert(key(HUD_CAPS_SELECTOR, 1) == 1 && mask() == 0);
    fs("portLoadEnd", "");
    frame(0, 22);
    fs("portLoad", "");
    fs("loadingScreenEnd", "true");
    prey_ui_cursor_count(-1);
    for (unsigned n = 0; n < 59; ++n) prey_ui_frame_draws(1433);
    frame(-1, 1433);
    assert(forwards == 2);
    assert(!Java_com_prey_staticrecomp_GameActivity_nativeConfirmWheel(NULL,NULL));
    for (int bit = 1; bit <= 2; ++bit) {
        fs("portWheel", bit == 1 ? "1" : "3");
        assert(Java_com_prey_staticrecomp_GameActivity_nativeConfirmWheel(NULL,NULL));
        assert(key(20574, 0) == (unsigned)bit && !key(20574, 1));
        assert(!Java_com_prey_staticrecomp_GameActivity_nativeConfirmWheel(NULL,NULL));
        assert(!key(20574, 0) && Java_com_prey_staticrecomp_GameActivity_nativeWheelConfirmPending(NULL,NULL));
        fs("portWheel", bit == 1 ? "0" : "2");
        assert(!Java_com_prey_staticrecomp_GameActivity_nativeWheelConfirmPending(NULL,NULL));
        fs("portWheel", bit == 1 ? "1" : "3");
        assert(Java_com_prey_staticrecomp_GameActivity_nativeConfirmWheel(NULL,NULL));
        fs("portWheel", bit == 1 ? "0" : "2");
        assert(!key(20574, 0)); // Close before the next movie tick.
        fs("portWheel", bit == 1 ? "1" : "3");
        assert(Java_com_prey_staticrecomp_GameActivity_nativeCancelWheel(NULL,NULL));
        fs("portWheel", bit == 1 ? "2" : "0"); // Closing the other movie preserves the request.
        assert(key(20574, 0) == (bit == 1 ? 4u : 3u) && !key(20574, 1));
        fs("portWheel", bit == 1 ? "0" : "2");

    }
    settings_replay();
    char hack[80];
    fs("portHack", "1|Z"); // A heartbeat cannot open an ended session.
    prey_hack_state(hack, sizeof hack); assert(!strcmp(hack, "0|"));
    fs("portHack", "open|");
    fs("portHack", "1|Space");
    prey_hack_state(hack, sizeof hack); assert(!strcmp(hack, "1|Space"));
    fs("portHack", "hide|"); // Pause/hide preserves the session for resuming.
    prey_hack_state(hack, sizeof hack); assert(!strcmp(hack, "0|"));
    fs("portHack", "1|xi_b");
    prey_hack_state(hack, sizeof hack); assert(!strcmp(hack, "1|xi_b"));
    struct timespec hack_wait = {1, 510000000}; // 1.5 s lease
    nanosleep(&hack_wait, NULL);
    prey_hack_state(hack, sizeof hack); assert(!strcmp(hack, "0|"));
    fs("portHack", "1|F");
    prey_hack_state(hack, sizeof hack); assert(!strcmp(hack, "1|F"));
    fs("portHack", "0|"); // Close, success, failure and death disarm it.
    fs("portHack", "1|F");
    prey_hack_state(hack, sizeof hack); assert(!strcmp(hack, "0|"));
    fs("portHack", "open|");
    fs("portHack", "1|Z");
    fs("portLoad", "");
    fs("portHack", "1|Z"); // The old movie cannot resurrect after a load.
    prey_hack_state(hack, sizeof hack); assert(!strcmp(hack, "0|"));
    edition_switch_replay();
}

void prey_android_edition_unavailable(void) { ++edition_dialogs; ++prey_dialogs; }

void prey_android_mooncrash_unavailable(void) { ++edition_dialogs; ++mooncrash_dialogs; }
