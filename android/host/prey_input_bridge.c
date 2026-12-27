#include "prey_edition.h"
#include "prey_qte.h"
unsigned prey_choice_command(void);
unsigned prey_choice_tagged(unsigned selector);
#include "prey_playtest.h"
#include "prey_port_settings.h"
/* Commands of the port's menu adaptations (tools/gfx_rules.py) on the game's fscommand path.
 *
 * 0x1802FC410 is the FlashUI element's IFSCommandHandler::HandleFSCommand(this, cmd, args, user)
 * (called through its vtable; on the main thread it runs 0x1802FD750 at once, otherwise it queues).
 * The port's commands never reach the game:
 *   portKey <key text>   a tapped footer prompt: press the key (or mouse button) it shows
 *   portSettings         the Options row: GameActivity's port settings
 * debug.prey.fslog=1 logs every command (the first 400). */
#include "win64.h"
#include "win64_window.h"
#include <ctype.h>
#include <jni.h>
#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <pthread.h>
#include <sys/system_properties.h>

void prey_touch_context(int flags) __attribute__((weak));
void prey_touch_modal(void) __attribute__((weak));
int prey_touch_is_modal(void) __attribute__((weak));
void prey_touch_choice_closed(void) __attribute__((weak));

void prey_gamepad_rumble(uint16_t strong, uint16_t weak) __attribute__((weak));   /* app.c */
void prey_android_submit_key(int keycode, int down) __attribute__((weak));        /* app.c */
int prey_android_key_pair(int keycode) __attribute__((weak));
void prey_android_submit_buttons(int buttons) __attribute__((weak));               /* app.c */
void prey_android_port_settings(void) __attribute__((weak));                       /* app.c */

/* Android key codes (android/keycodes.h); win64_window.c turns them into Win32 keys and scans. */
typedef struct { const char *name; int keycode; int mouse; } PromptKey;
static const PromptKey prompt_keys[] = {
    {"esc",111,0},{"escape",111,0},{"enter",66,0},{"return",66,0},{"space",62,0},{"spacebar",62,0},
    {"tab",61,0},{"backspace",67,0},{"bksp",67,0},{"back space",67,0},{"caps lock",115,0},{"left shift",59,0},{"del",112,0},{"delete",112,0},{"ins",124,0},{"insert",124,0},
    {"home",122,0},{"end",123,0},{"pgup",92,0},{"page up",92,0},{"pgdn",93,0},{"page down",93,0},
    {"up",19,0},{"down",20,0},{"left",21,0},{"right",22,0},
    {"l shift",59,0},{"lshift",59,0},{"shift",59,0},{"left shift",59,0},{"r shift",60,0},{"rshift",60,0},
    {"l ctrl",113,0},{"lctrl",113,0},{"ctrl",113,0},{"r ctrl",114,0},{"l alt",57,0},{"alt",57,0},{"r alt",58,0},
    {"~",68,0},{"`",68,0},{"-",69,0},{"=",70,0},{"[",71,0},{"]",72,0},{"\\",73,0},{";",74,0},{"'",75,0},
    {",",55,0},{".",56,0},{"/",76,0},
    /* Mouse buttons as the prompts may name them, English and Russian. */
    {"lmb",0,1},{"mouse1",0,1},{"mouse 1",0,1},{"left mouse",0,1},{"лкм",0,1},
    {"rmb",0,2},{"mouse2",0,2},{"mouse 2",0,2},{"right mouse",0,2},{"пкм",0,2},
    {"mmb",0,4},{"mouse3",0,4},{"mouse 3",0,4},{"middle mouse",0,4},{"скм",0,4},
    /* Gamepad prompt icons (when the game shows them): the keyboard equivalent of the menu action. */
    {"xi_a",66,0},{"xi_b",111,0},{"xi_start",111,0},{"xi_back",111,0},{"xi_x",112,0},
    {"ps4_cross",66,0},{"ps4_circle",111,0},{"ps4_options",111,0},{"ps4_square",112,0},
};

static void press_key(int keycode) {
    if (prey_android_key_pair) { prey_android_key_pair(keycode); return; }
    if (!prey_android_submit_key) return;
    prey_android_submit_key(keycode, 1);
    prey_android_submit_key(keycode, 0);
}

static void click_buttons(int buttons) {
    if (!prey_android_submit_buttons) return;
    prey_android_submit_buttons(buttons);
    prey_android_submit_buttons(0);
}

static void port_key(const char *text) {
    char key[64];
    size_t n = 0;
    /* Prompts may carry HTML or padding: keep the first plain token run, lower case. */
    while (*text == ' ') ++text;
    for (; *text && n + 1 < sizeof key; ++text) key[n++] = (char)(((unsigned char)*text < 0x80) ? tolower((unsigned char)*text) : *text);
    while (n && key[n - 1] == ' ') --n;
    key[n] = 0;
    /* Cyrillic lower case for the Russian mouse names (UTF-8 Л/П/С К М). */
    static const char *const upper[] = {"ЛКМ", "ПКМ", "СКМ"}, *const lower[] = {"лкм", "пкм", "скм"};
    for (unsigned i = 0; i < 3; ++i) if (!strcmp(key, upper[i])) snprintf(key, sizeof key, "%s", lower[i]);
    for (unsigned i = 0; i < sizeof prompt_keys / sizeof *prompt_keys; ++i) {
        if (strcmp(key, prompt_keys[i].name)) continue;
        if (prompt_keys[i].mouse) click_buttons(prompt_keys[i].mouse); else press_key(prompt_keys[i].keycode);
        fprintf(stderr, "PREY_PROMPT_TAP key=\"%s\"\n", key);
        return;
    }
    if (n == 1 && key[0] >= 'a' && key[0] <= 'z') { press_key(29 + key[0] - 'a'); fprintf(stderr, "PREY_PROMPT_TAP key=\"%s\"\n", key); return; }
    if (n == 1 && key[0] >= '0' && key[0] <= '9') { press_key(7 + key[0] - '0'); fprintf(stderr, "PREY_PROMPT_TAP key=\"%s\"\n", key); return; }
    if ((key[0] == 'f') && n >= 2 && n <= 3) {
        int f = atoi(key + 1);
        if (f >= 1 && f <= 12) { press_key(131 + f - 1); fprintf(stderr, "PREY_PROMPT_TAP key=\"%s\"\n", key); return; }
    }
    fprintf(stderr, "PREY_PROMPT_TAP unknown=\"%s\"\n", key);
}

extern unsigned prey_movie_cursor_value(unsigned selector);
extern unsigned prey_hack_keyboard_ascii(unsigned face) __attribute__((weak));
extern unsigned prey_qte_binding_value(unsigned selector) __attribute__((weak));
extern int prey_qte_prompt_action(const char *, const char *) __attribute__((weak));
static atomic_int qte_touch = 1;
static int choice_input_changed(int touch);
void prey_qte_input_source(int touch) {
    choice_input_changed(touch);
}
int prey_qte_try_physical_input(void) { return choice_input_changed(0); }
static unsigned qte_touch_prompt(void);
static unsigned split_action_pop(unsigned instance);

/* A one-shot tap in normalized screen coordinates for the laid-out spiral HUD. */
static atomic_uint wheel_tap;
static atomic_int spiral_open;
/* Point reports occupy 1..2^24. Above that the HUD receives a clockwise
 * angle, with bit 9 requesting confirmation and 360 retaining the highlight. */
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_TouchControls_aimSpiral(JNIEnv *env, jclass cls, jint degrees, jboolean confirm) {
    if (!atomic_load(&spiral_open)) return 0;
    if (degrees >= 0 || confirm)
        atomic_store(&wheel_tap, 16777217u + (confirm ? 512u : 0u) + (degrees < 0 ? 360u : (unsigned)degrees));
    return 1;
}
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_TouchControls_tapWheelAt(JNIEnv *env, jclass cls, jint packed) {
    atomic_store(&wheel_tap, (unsigned)packed);
}

/* The port calls Key.getAscii(0,0,20562). Retail takes an optional keyboard
 * index. Its binding constructs/releases the result, an integer at Value+8. */
void prey_movie_get_ascii(CPU *c) {
    uint64_t call=c->rcx;
    unsigned selector=0;
    if(rd32(call+0x38)==3){
        c->rdx=2;
        c->rsp-=8;
        (prey_edition()->originals.movie_argument)(c);
        uint64_t arg=c->rax;
        if(arg){
            uint8_t type=rd8(arg);
            double value=type==4?(double)rd32(arg+8):type==3?rdsd(arg+8):0;
            if (((value >= 20562 && value <= 20585) || value == 20586 || (value >= 20590 && value <= 20594) || (value >= 1048580 && value <= 5048579) ||
                 (value >= HUD_CAPS_SELECTOR && value < HUD_CAPS_SELECTOR + 1024 * HUD_CAPS_SOURCES)) &&
                value == (unsigned)value) selector = (unsigned)value;
            if (value >= 6000001 && value <= 6999999 && value == (unsigned)value) selector = (unsigned)value;
        }
        c->rcx=call;
    }
    (prey_edition()->originals.movie_get_ascii)(c);
    if (selector) {
        unsigned result = selector >= 6000001 ? split_action_pop(selector - 6000000) :
            selector == 20590 ? qte_touch_prompt() :
            selector >= 20591 && selector <= 20594 ? (prey_qte_binding_value ? prey_qte_binding_value(selector) : 0) :
            (selector == 20586 || (selector >= 1048580 && selector <= 5048579)) ? prey_choice_tagged(selector) :
            selector == 20585 ? prey_choice_command() :
            selector >= 20581 && selector <= 20584 ? (prey_hack_keyboard_ascii ? prey_hack_keyboard_ascii(selector - 20581) : 0) :
            selector == 20580 ? atomic_exchange(&wheel_tap, 0) :
            selector >= HUD_CAPS_SELECTOR ? prey_port_hud_caps(selector - HUD_CAPS_SELECTOR) :
            selector <= 20564 || selector == 20571
            ? prey_movie_cursor_value(selector) : prey_port_movie_value(selector);
        wr32(rd64(call + 8) + 8, result);
    }
}

/* The retail Options controller asks its virtual +0xd0 to open the selected
 * dropdown. Consume the Android row before the game enters its modal state.
 * Pair the Flash row index with the actual C++ attribute Action. */
static atomic_int port_row = -1, resolution_row = -1;
void prey_options_dropdown(CPU *c) {
    int index = (int32_t)c->rdx;
    if (index >= 0 && (index == atomic_load(&port_row) || index == atomic_load(&resolution_row))) {
        uint64_t page = rd64(c->rcx + prey_edition()->offsets.options_page);
        uint64_t begin = page ? rd64(page + 0x10) : 0;
        uint64_t end = page ? rd64(page + 0x18) : 0;
        if (begin && end >= begin && (uint32_t)index < (end - begin) / 0x58) {
            const char *action = (const char *)(uintptr_t)rd64(begin + (uint64_t)index * 0x58);
            if (action && (!strcasecmp(action, "r_fullscreen") || !strcasecmp(action, "resolution"))) {
                /* The Android output rows have their own list widgets. */
                c->rax = 0;
                c->rsp += 8;
                return;
            }
        }
    }
    (prey_edition()->originals.options_dropdown)(c);
}

static atomic_int info_popups;
/* Only TutorialOpen rearms a card retained across load/attract. Close owns one
 * bounded lease independently of clip visibility and cannot be renewed. */
static atomic_int tutorial_card_state;
static atomic_uint_fast64_t tutorial_card_until, tutorial_card_fence;
extern uint64_t prey_touch_present_serial(void);
static atomic_uint_fast64_t split_visible_until;
static pthread_mutex_t split_mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned split_actions[32], split_read, split_write;
static unsigned split_instance;
static int split_focused = 1;
static uint64_t split_nav_at, split_error_at, split_end_at;
static int split_nav_seen, split_error_seen, split_end_event;

static uint64_t split_millis(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

JNIEXPORT jint JNICALL Java_com_prey_staticrecomp_GameActivity_nativeSplitVisible(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    pthread_mutex_lock(&split_mu);
    unsigned instance = atomic_load(&split_visible_until) > split_millis() ? split_instance : 0;
    pthread_mutex_unlock(&split_mu);
    return instance;
}

/* Execute panel batches on the PDA timeline, before injecting their retail keys.
 * This observes the current bound and also handles denied keys (no count callback).
 * The UI thread never invokes a game/Flash object directly. */
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeSplitAction(
    JNIEnv *env, jclass cls, jint action, jint steps, jboolean repeat, jint instance) {
    (void)env; (void)cls;
    if (action < 1 || action > 4 || steps < 1 || steps > 100) return 0;
    pthread_mutex_lock(&split_mu);
    int accepted = split_focused && instance == split_instance &&
        atomic_load(&split_visible_until) > split_millis() && split_write - split_read < 32;
    if (accepted)
        split_actions[split_write++ % 32] = (unsigned)(steps << 4) | (repeat ? 8u : 0u) | (unsigned)action;
    pthread_mutex_unlock(&split_mu);
    return accepted;
}
static unsigned split_action_pop(unsigned instance) {
    pthread_mutex_lock(&split_mu);
    unsigned value = 0;
    if (split_focused && instance == split_instance &&
        atomic_load(&split_visible_until) > split_millis() &&
        split_read != split_write) {
        unsigned *queued = &split_actions[split_read % 32];
        value = (*queued & 15u) | 16u;
        unsigned action = value & 7u;
        int keycode = action == 1 ? 51 : action == 2 ? 47 : action == 3 ? 66 : 111;
        if (prey_android_key_pair && !prey_android_key_pair(keycode)) value = 0;
        else {
            if (!prey_android_key_pair) press_key(keycode);
            if ((*queued >> 4) > 1 && action <= 2) *queued -= 16;
            else ++split_read;
        }
    }
    pthread_mutex_unlock(&split_mu);
    return value;
}
void prey_split_focus(int focused) {
    pthread_mutex_lock(&split_mu);
    split_focused = focused;
    if (!focused) { split_read = split_write; atomic_store(&split_visible_until, 0); }
    pthread_mutex_unlock(&split_mu);
}
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativeSplitFocus(JNIEnv *env, jclass cls, jboolean focused) {
    (void)env; (void)cls; prey_split_focus(focused);
}

/* One host monotonic gate covers count callbacks and action handlers, even
 * when GFx advances multiple movie clocks or delivers accelerated key batches. */
static const char *split_sound(const char *event, uint64_t now) {
    if (!strcmp(event, "NavUp") || !strcmp(event, "NavDown")) {
        if (split_nav_seen && now - split_nav_at < 160) return NULL;
        split_nav_seen = 1; split_nav_at = now;
        return !strcmp(event, "NavUp") ? "Play_Transcribe_NavUp" : "Play_Transcribe_NavDown";
    }
    if (!strcmp(event, "Error") || !strcmp(event, "ErrorPress")) {
        if (!strcmp(event, "Error") && split_error_seen && now - split_error_at < 400) return NULL;
        split_error_seen = 1; split_error_at = now;
        return "Play_Transcribe_Error";
    }
    int end = !strcmp(event, "Select") ? 1 : !strcmp(event, "Cancel") ? 2 : 0;
    if (!end || (split_end_event == end && now - split_end_at < 160)) return NULL;
    split_end_event = end; split_end_at = now;
    return end == 1 ? "Play_Transcribe_Select" : "Play_Transcribe_Cancel";
}

/* A movie heartbeat leases visibility; unloaded/hidden movies cannot leave a
 * stuck overlay. All string access is locked across the game and UI threads. */
static pthread_mutex_t hack_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t qte_mu = PTHREAD_MUTEX_INITIALIZER;
static PreyQte qte;
static unsigned qte_touch_prompt(void) {
    pthread_mutex_lock(&qte_mu);
    unsigned touch = atomic_load(&qte_touch) && prey_qte_active(&qte, split_millis(),
        prey_touch_is_modal && prey_touch_is_modal());
    pthread_mutex_unlock(&qte_mu);
    return touch;
}
void prey_qte_state(char *state, size_t capacity) {
    pthread_mutex_lock(&qte_mu);
    int active = prey_qte_active(&qte, split_millis(), prey_touch_is_modal && prey_touch_is_modal());
    snprintf(state, capacity, "%d|%d|%d|%d", active, qte.action, qte.progress, atomic_load(&qte_touch));
    pthread_mutex_unlock(&qte_mu);
}
static uint64_t hack_until;
static int hack_session;
static char hack_token[64];
static int hack_logged;
static void hack_log(int active) {
    if (active != hack_logged) {
        fprintf(stderr, "PREY_HACK active=%d token=%s\n", active, hack_token);
        hack_logged = active;
    }
}
void prey_hack_state(char *state, size_t capacity) {
    pthread_mutex_lock(&hack_mu);
    int active = hack_until > split_millis() && !(prey_touch_is_modal && prey_touch_is_modal());
    hack_log(active);
    snprintf(state, capacity, "%d|%s", active, active ? hack_token : "");
    pthread_mutex_unlock(&hack_mu);
}

#include "prey_choice.h"
static pthread_mutex_t choice_mu = PTHREAD_MUTEX_INITIALIZER;
static PreyChoice choice_slots[3];
static int choice_contact;
static unsigned choice_serial;
static int choice_owned;
static int choice_input_changed(int touch) {
    pthread_mutex_lock(&choice_mu);
    int accepted = touch || !choice_contact;
    if (accepted) atomic_store(&qte_touch, !!touch);
    /* Accepted touch commands belong to their movie serial, independently of
     * later ownership changes. Only close, rebuild or lease expiry discards them. */
    pthread_mutex_unlock(&choice_mu);
    return accepted;
}
static PreyChoice *choice_current(uint64_t now) {
    PreyChoice *best = NULL;
    for (unsigned i=0; i<3; ++i) if (prey_choice_active(&choice_slots[i], now) && (!best || choice_slots[i].serial > best->serial)) best=&choice_slots[i];
    return best;
}
unsigned prey_choice_command(void) { return 0; } /* Untagged mailbox is deliberately inert. */
unsigned prey_choice_tagged(unsigned selector) {
    pthread_mutex_lock(&choice_mu);
    unsigned result = 0;
    if (selector == 20586) { if (choice_serial < 1000000) result = ++choice_serial; }
    else {
        unsigned serial=(selector-1048576)/4;
        unsigned kind=(selector-1048576)%4;
        PreyChoice *s=choice_current(split_millis());
        if(s && s->serial==serial && kind==(!strcmp(s->kind,"endgame") ? 1u : 2u)) result=prey_choice_take(s,serial,split_millis());
    }
    pthread_mutex_unlock(&choice_mu);
    return result;
}
JNIEXPORT jstring JNICALL Java_com_prey_staticrecomp_GameActivity_nativeChoiceState(JNIEnv *env, jclass cls) {
    (void)cls;
    char state[4100];
    pthread_mutex_lock(&choice_mu);
    uint64_t now=split_millis();
    for(unsigned i=0;i<3;++i) if(choice_slots[i].until && !prey_choice_active(&choice_slots[i],now)) {
        choice_slots[i].until=0; choice_slots[i].used=0;
        fprintf(stderr,"PREY_CHOICE close expired id=%u\n",choice_slots[i].serial);
    }
    PreyChoice *s=choice_current(now);
    if(!s && choice_owned) { choice_owned=0; if(prey_touch_choice_closed) prey_touch_choice_closed(); }
    int visible=s && atomic_load(&qte_touch);
    snprintf(state,sizeof state,"%d|%s",visible,visible?s->labels:"");
    pthread_mutex_unlock(&choice_mu);
    return (*env)->NewStringUTF(env,state);
}
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_TouchControls_nativeContact(JNIEnv *env, jclass cls, jboolean active) {
    (void)env; (void)cls;
    pthread_mutex_lock(&choice_mu);
    choice_contact = !!active;
    if (active) atomic_store(&qte_touch, 1);
    pthread_mutex_unlock(&choice_mu);
}
JNIEXPORT jboolean JNICALL Java_com_prey_staticrecomp_GameActivity_nativeGameRussian(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    const char *language = getenv("PREY_GAME_LANGUAGE");
    return language && !strcmp(language, "russian");
}
JNIEXPORT void JNICALL Java_com_prey_staticrecomp_GameActivity_nativeChoiceAction(JNIEnv *env, jclass cls, jint packed, jboolean confirm) {
    (void)env; (void)cls;
    unsigned serial=(unsigned)packed/32, n=(unsigned)packed%32;
    pthread_mutex_lock(&choice_mu);
    PreyChoice *s=choice_current(split_millis());
    if(atomic_load(&qte_touch) && s && n<=s->count && (n || confirm) && prey_choice_enqueue(s,serial,n?n+(confirm?s->count:0):2*s->count+1,split_millis()))
        fprintf(stderr,"PREY_CHOICE %s %u id=%u\n",confirm?"confirm":"select",n,serial);
    else fprintf(stderr,"PREY_CHOICE reject id=%u i=%u\n",serial,n);
    pthread_mutex_unlock(&choice_mu);
}

/* Bit 0 is TutorialCard, bit 1 is the TranScribe note reader. */
int prey_info_popups(void) {
    uint64_t until = atomic_load(&tutorial_card_until);
    if ((atomic_load(&info_popups) & 1) && until && split_millis() >= until) {
        uint64_t frame = prey_touch_present_serial() + 1, fence = 0;
        atomic_compare_exchange_strong(&tutorial_card_fence, &fence, frame);
        if (fence && fence != frame && atomic_load(&tutorial_card_until) == until)
            atomic_fetch_and(&info_popups, ~1);
    }
    return atomic_load(&info_popups);
}

void prey_fscommand(CPU *c) {
    const char *cmd = c->rdx ? (const char *)(uintptr_t)c->rdx : "";
    const char *args = c->r8 ? (const char *)(uintptr_t)c->r8 : "";
    if (!strcmp(cmd, "portSplitSound")) {
        pthread_mutex_lock(&split_mu);
        const char *sound = split_sound(args, split_millis());
        pthread_mutex_unlock(&split_mu);
        if (!sound) { c->rax = 0; c->rsp += 8; return; }
        cmd = "UISoundPlay"; args = sound;
        c->rdx = (uint64_t)(uintptr_t)cmd; c->r8 = (uint64_t)(uintptr_t)args;
    }
    if (!strcmp(cmd, "portQte") || !strcmp(cmd, "portLoad") || !strcmp(cmd, "portAttract") || !strcmp(cmd, "portPointerMenu")) {
        int action = 0, progress = -1;
        char platform[16] = {0}, token[64] = {0};
        if (!strcmp(cmd, "portQte") && !strncmp(args, "1|", 2)) {
            sscanf(args + 2, "%15[^|]|%63[^|]|%d", platform, token, &progress);
            if (prey_qte_prompt_action) action = prey_qte_prompt_action(platform, token);
        }
        pthread_mutex_lock(&qte_mu);
        if (qte.action != action) fprintf(stderr, "PREY_QTE action=%d progress=%d token=%s\n", action, progress, token);
        prey_qte_report(&qte, split_millis(), action, progress);
        pthread_mutex_unlock(&qte_mu);
        if (!strcmp(cmd, "portQte")) { c->rax = 0; c->rsp += 8; return; }
    }
    /* Consume the shell command before its process-start / conditional quit path. */
    const char *relaunch = prey_edition()->relaunch_command;
    if (!strcmp(cmd, "portSwitchEdition") || (!strcmp(cmd, "MainMenuSelect") &&
        ((relaunch && !strcmp(args, relaunch)) ||
         (prey_edition_is_base() && (!strcmp(args, "RelaunchWhiplash") || !strcmp(args, "RelaunchMooncrash")))))) {
        extern void prey_android_edition_unavailable(void);
        extern void prey_android_mooncrash_unavailable(void);
        if (prey_edition_is_base()) prey_android_mooncrash_unavailable();
        else prey_android_edition_unavailable();
        c->rax = 0; c->rsp += 8; return;
    }
    if (!strcmp(cmd, "choiceOutput") || !strcmp(cmd, "onButtonPress")) fprintf(stderr, "PREY_CHOICE output %s\n", args);
    /* The shared dialog closed on its first button: in play that is a door's question, see app.c. The in-game
     * dialog (repair, not a door) sends the same; right before its onHide a movie names itself with portPauseMenu 0|N. */
    static int dialog_confirmed, dialog_source;
    if (!strcmp(cmd, "portPauseMenu")) dialog_source = args[0] && args[1] == '|' ? args[2] - '0' : 0;
    else if (!strcmp(cmd, "onShow") || !strcmp(cmd, "onButtonPress"))
        dialog_confirmed = !strcmp(cmd, "onButtonPress") && !strcmp(args, "0");
    else if (!strcmp(cmd, "onHide") && dialog_confirmed) {
        extern void prey_ui_dialog_confirmed(void);
        dialog_confirmed = 0;
        if (dialog_source != 4) prey_ui_dialog_confirmed();
    }
    if (!strcmp(cmd, "portChoice")) {
        pthread_mutex_lock(&choice_mu);
        uint64_t now=split_millis();
        const char *id=strstr(args,"|id=");
        unsigned serial=id?(unsigned)strtoul(id+4,NULL,10):0;
        if(serial && serial<=choice_serial) {
            const char *src=strstr(args,"|src=");
            unsigned source=src?(unsigned)strtoul(src+5,NULL,10):3;
            PreyChoice *slot=source<3?&choice_slots[source]:NULL;
            if(args[0]=='1' && slot && serial >= slot->serial) {
                int opening=slot->serial!=serial;
                if(opening || !slot->closed) {
                    if(opening) memset(slot,0,sizeof *slot);
                    prey_choice_report(slot,args,now);
                    if(slot->until) choice_owned=1;
                    if(opening) fprintf(stderr,"PREY_CHOICE open kind=%s n=%u id=%u labels=%s\n",slot->kind,slot->count,serial,slot->labels);
                    if(!slot->until) fprintf(stderr,"PREY_CHOICE reject report id=%u (invalid or more than 8 rows)\n",serial);
                }
            } else if(args[0]=='0') {
                for(unsigned i=0;i<3;++i) if(choice_slots[i].serial==serial) {
                    choice_slots[i].until=0; choice_slots[i].used=0; choice_slots[i].command=0; choice_slots[i].closed=1;
                    fprintf(stderr,"PREY_CHOICE close id=%u\n",serial);
                }
            }
        }
        if(!choice_current(now) && choice_owned) { choice_owned=0; if(prey_touch_choice_closed) prey_touch_choice_closed(); }
        pthread_mutex_unlock(&choice_mu);
        c->rax = 0; c->rsp += 8; return;
    }
    if (!strcmp(cmd, "portHack") || !strcmp(cmd, "portLoad") || !strcmp(cmd, "portAttract")) {
        pthread_mutex_lock(&hack_mu);
        int is_hack = !strcmp(cmd, "portHack");
        if (is_hack && !strcmp(args, "open|")) hack_session = 1;
        else if (!is_hack || args[0] == '0') hack_session = 0;
        int active = is_hack && hack_session && args[0] == '1' &&
            !(prey_touch_is_modal && prey_touch_is_modal());
        const char *token = active && args[1] == '|' ? args + 2 : "";
        if (strcmp(token, hack_token) && active) {
            static uint64_t last_token_log;
            if (split_millis() - last_token_log > 250) {
                fprintf(stderr, "PREY_HACK active=1 token=%.63s\n", token);
                last_token_log = split_millis();
            }
        }
        snprintf(hack_token, sizeof hack_token, "%.63s", token);
        /* 1.5 s: survives slow devices (5 FPS, ~1 s hitches) between 200 ms
         * keepalives; "hide|" ends the session at once; expiration also bounds
         * stale input when a movie stops advancing. */
        hack_until = active ? split_millis() + 1500 : 0;
        hack_log(active);
        pthread_mutex_unlock(&hack_mu);
        if (!strcmp(cmd, "portHack")) { c->rax = 0; c->rsp += 8; return; }
    }
    if (!strcmp(cmd, "portInventorySplit")) {
        /* An invisible/unloaded PDA stops refreshing the lease. A pointer movie
         * superseding the PDA invalidates it even if the old timeline is ticking. */
        unsigned instance = 0;
        pthread_mutex_lock(&split_mu);
        if (sscanf(args, "open|%u", &instance) == 1 && instance && instance < 1000000) {
            split_instance = instance;
            split_read = split_write;
        } else if (sscanf(args, "visible|%u", &instance) == 1) {
            /* A late heartbeat from an old timeline cannot touch the new one. */
        } else if (sscanf(args, "close|%u", &instance) == 1 && instance == split_instance) {
            atomic_store(&split_visible_until, 0);
            split_read = split_write;
            split_instance = 0;
        }
        if (instance && instance == split_instance && split_focused)
            atomic_store(&split_visible_until, split_millis() + 450);
        pthread_mutex_unlock(&split_mu);
        c->rax = 0;
        c->rsp += 8;
        return;
    }
    if (!strcmp(cmd, "portPauseMenu")) {
        extern void prey_touch_pause_menu(int source, int active);
        extern void prey_touch_instructions_menu(int active);
        if (strlen(args) == 3 && args[1] == '|') {
            if (args[2] == '5') prey_touch_instructions_menu(args[0] == '1');
            else prey_touch_pause_menu(args[2] - '0', args[0] == '1');
        }
        c->rax = 0; c->rsp += 8; return;
    }
    if (!strcmp(cmd, "portTutorialCardLease")) {
        extern void prey_touch_instructions_menu(int active);
        if (atomic_load(&tutorial_card_state) == 1) {
            if (args[0] == '1') {
                atomic_store(&tutorial_card_until, split_millis() + 1500);
                atomic_store(&tutorial_card_fence, 0);
                prey_touch_instructions_menu(3);
            }
            /* Hidden ticks stop renewing. They cannot cancel the opening fade. */
        }
        c->rax = 0; c->rsp += 8; return;
    }
    if (!strcmp(cmd, "portPointerMenu") || !strcmp(cmd, "portLoad") || !strcmp(cmd, "portAttract")) {
        atomic_store(&split_visible_until, 0);
        pthread_mutex_lock(&split_mu);
        split_read = split_write;
        split_instance = 0;
        pthread_mutex_unlock(&split_mu);
    }
    if (!strcmp(cmd,"portLoad") || (!strcmp(cmd,"portWheel") && (!strcmp(args,"2") || !strcmp(args,"3")))) {
        atomic_store(&wheel_tap, 0);
        atomic_store(&spiral_open, !strcmp(cmd,"portWheel") && !strcmp(args,"3"));
    }
    if (!strcmp(cmd,"portTutorialCardClosed") || !strcmp(cmd,"portTutorialCardUnload")) {
        extern void prey_touch_instructions_menu(int active);
        prey_touch_instructions_menu(2);
        atomic_store(&tutorial_card_state, 0);
        atomic_store(&tutorial_card_until, 0);
        atomic_store(&tutorial_card_fence, 0);
        atomic_fetch_and(&info_popups, ~1);
        c->rax = 0; c->rsp += 8; return;
    }
    /* Mooncrash's ready room reports the end of its closing tween. */
    if (!strcmp(cmd,"TutorialCloseComplete") && atomic_load(&tutorial_card_state) == 2) {
        extern void prey_touch_instructions_menu(int active);
        atomic_store(&tutorial_card_state, 0);
        atomic_store(&tutorial_card_until, 0);
        atomic_store(&tutorial_card_fence, 0);
        prey_touch_instructions_menu(2);
    }
    int popup = !strcmp(cmd,"TutorialOpen") || !strcmp(cmd,"TutorialClose") ? 1 :
                !strcmp(cmd,"NoteOpen") || !strcmp(cmd,"NoteClose") ? 2 : 0;
    if (popup) {
        int open = strstr(cmd,"Open") != NULL;
        if (popup == 1 && (open || atomic_load(&tutorial_card_state) == 1)) {
            extern void prey_touch_instructions_menu(int active);
            atomic_store(&tutorial_card_state, open ? 1 : 2);
            atomic_store(&tutorial_card_until, split_millis() + 1500);
            atomic_store(&tutorial_card_fence, 0);
            prey_touch_instructions_menu(3);
        }
        if (open) atomic_fetch_or(&info_popups, popup);
        else atomic_fetch_and(&info_popups, ~popup);
        fprintf(stderr,"PREY_TOUCH_TUTORIAL open=%d movie=%s\n", open, cmd);
    } else if (!strcmp(cmd,"portLoad") || !strcmp(cmd,"portAttract")) {
        extern void prey_touch_instructions_menu(int active);
        atomic_store(&tutorial_card_state, 0);
        atomic_store(&tutorial_card_until, 0);
        atomic_store(&tutorial_card_fence, 0);
        prey_touch_instructions_menu(2);
        atomic_store(&info_popups, 0);
    }
    if (!strcmp(cmd,"portTouchContext") || !strcmp(cmd,"portPointerMenu")) {
        if (!strcmp(cmd,"portTouchContext")) {
            if (prey_touch_context) prey_touch_context(atoi(args));
        } else if (prey_touch_modal) prey_touch_modal();
        c->rax = 0;
        c->rsp += 8;
        return;
    }
    if (prey_touch_modal && (!strcmp(cmd,"menuTransition") || !strcmp(cmd,"requestOpenPage") ||
                             !strcmp(cmd,"currentOpenTab"))) prey_touch_modal();
    if (cmd[0] && strcmp(cmd,"portTouchLog") && strcmp(cmd,"portMouseTrace") && strcmp(cmd,"portAttract")) {
        char world[96];
        snprintf(world, sizeof world, "%.40s%s%.48s", cmd, args[0] ? "/" : "", args);
        prey_pt_world_label(world);
    }
    /* LoadingStart.showPrompt and exitPage emit these as the button appears and disappears. */
    if (!strcmp(cmd,"UISoundPlay")) {
        if (!strcmp(args,"Play_Pause_Menu_Continue_Open")) prey_any_key_prompt_state(PREY_PROMPT_POST_LOAD,1);
        else if (!strcmp(args,"Play_Pause_Menu_Continue_Close")) prey_any_key_prompt_state(PREY_PROMPT_POST_LOAD,0);
    }
    if (!strcmp(cmd,"UISoundPlay") && !strcmp(args,"Play_Transcribe_Abilities_Purchase"))
        prey_pt_event("neuromod_purchase","");
    else if (!strcmp(cmd,"portLoad")) {
        extern void prey_ui_load_started(void); /* a door opens no backdrop movie (prey_bink.c) */
        prey_ui_load_started();
        prey_pt_event("load_start","");
    }
    else if (!strcmp(cmd,"portLoadEnd")) {
        prey_pt_event("load_end","loadingStop");
        c->rax = 0;
        c->rsp += 8;
        return;
    } else if (!strcasecmp(cmd,"loadingScreenEnd")) prey_pt_event("load_end","loadingScreenEnd");
    else if (!strcmp(cmd,"currentOpenTab") || !strcmp(cmd,"requestOpenPage") ||
             !strcmp(cmd,"abilityTreeDisplayID") || !strcmp(cmd,"MainMenuSelect") ||
             !strcmp(cmd,"menuTransition") || !strcmp(cmd,"portSettings")) prey_pt_event(cmd,args);
    if (!strcmp(cmd, "portDisplayRow") || !strcmp(cmd, "portResolutionRow")) {
        atomic_store(!strcmp(cmd, "portDisplayRow") ? &port_row : &resolution_row, atoi(args));
        c->rax = 0;
        c->rsp += 8;
        return;
    }
    if (cmd[0] == 'p' && prey_port_movie_report(cmd, args)) {
        c->rax = 0;
        c->rsp += 8;
        return;
    }
    static int logging = -1;
    static unsigned logged;
    if (logging < 0) { char v[PROP_VALUE_MAX] = {0}; __system_property_get("debug.prey.fslog", v); logging = v[0] == '1'; }
    if (!strcmp(cmd,"portAttract") || !strcmp(cmd,"portTouchLog")) {
        if (!strcmp(cmd,"portAttract")) {
            prey_any_key_prompt_state(PREY_PROMPT_ATTRACT,!strcmp(args,"open"));
            fprintf(stderr,"PREY_TOUCH_ATTRACT_STATE %s\n",args);
        } else fprintf(stderr,"PREY_TOUCH_%.*s\n",(int)strcspn(args,"\r\n"),args);
        c->rax=0;
        c->rsp+=8;
        return;
    }
    if (!strcmp(cmd, "portMouseTrace")) {
        char value[PROP_VALUE_MAX];
        if (__system_property_get("debug.prey.touch_trace",value) && !strcmp(value,"1"))
            fprintf(stderr,"PREY_TOUCH movie=%s\n",args);
        c->rax=0;
        c->rsp+=8;
        return;
    }
    if (logging && logged < 400) { ++logged; fprintf(stderr, "PREY_FSCOMMAND %s (%s)\n", cmd, args); }
    if (!strcmp(cmd, "portKey")) {
        port_key(args);
        c->rax = 0;
        c->rsp += 8;
        return;
    }
    if (!strcmp(cmd, "portSettings")) {
        fprintf(stderr, "PREY_PORT_SETTINGS from_options\n");
        if (prey_android_port_settings) prey_android_port_settings();
        c->rax = 0;
        c->rsp += 8;
        return;
    }
    (prey_edition()->originals.fscommand)(c);
}

/* 0x1809D6350: CInput::ForceFeedbackEvent(this, const SFFOutputEvent *): the force feedback
 * system's output (sub_18059FB50 sums the active effects every update). Event +0 device type,
 * +4 mode, +8/+12 low/high frequency amplitude 0..1, +16 time. The engine passes it only to a
 * connected pad of the current index; the phone gets it first (GameActivity.onRumble, port setting
 * phoneVibration; app.c enables the profile's Option.i_forcefeedback for that). */
void prey_force_feedback_event(CPU *c) {
    if (c->rdx && prey_gamepad_rumble) {
        float low, high;
        uint32_t bits = rd32(c->rdx + 8);
        memcpy(&low, &bits, 4);
        bits = rd32(c->rdx + 12);
        memcpy(&high, &bits, 4);
        if (!(low == low)) low = 0;
        if (!(high == high)) high = 0;
        if (low < 0) low = -low;
        if (high < 0) high = -high;
        if (low > 1) low = 1;
        if (high > 1) high = 1;
        prey_gamepad_rumble((uint16_t)(low * 65535.0f), (uint16_t)(high * 65535.0f));
    }
    (prey_edition()->originals.force_feedback)(c);
}
