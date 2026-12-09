/* Live QA: set debug.prey.qa_allow=1 AND debug.prey.qa_live=1 before launch.
 * Write console/Lua lines to $PREY_PORT_DIR/qa-live.txt (16 KiB, 1000 bytes/line).
 * Polls at most every 500 ms after the player exists; sends one line per pump.
 * Quotes and semicolons are supported. Change mtime or size to rerun content;
 * an already consumed (mtime_ns, size) pair is not executed again.
 */
/* QA cheats for on-device testing. Every command is a retail PreyDll console
 * line verified against the shipping binary. Nothing here runs unless a
 * debug.prey.qa_* property is set. Command-line CVars still go through the
 * retail allowlist at 0x181765D70 (111 names; map is on it, the cheat CVars
 * below are not). Those blocked names are sent with IConsole::ExecuteString
 * after the player exists, and only because a debug property asked for them.
 * The host enables retail dev mode when it dispatches the QA queue. */
#include "prey_qa_cheats.h"
#include "prey_qa_live.h"
#include <stdlib.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>
#include <limits.h>
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/system_properties.h>

enum { QA_SLOTS = 16, QA_TEXT = 96 };

typedef struct {
    char text[QA_TEXT];
    int needs_inventory;
    atomic_int sent;
} QaCheat;

static QaCheat slots[QA_SLOTS];
static int slot_count;
static int saw_props;
static int live_enabled, live_seen;
static char live_path[PATH_MAX];
static struct timespec live_mtime;
static off_t live_size;
static uint64_t live_next_ms;
static QaLiveQueue live_queue;
static char map_level[QA_TEXT];
static atomic_int load_action;

static int prop_get(const char *name, char *out, size_t cap) {
    if (__system_property_get(name, out) <= 0 || !out[0]) {
        if (cap) out[0] = 0;
        return 0;
    }
    return 1;
}

/* One console argument. Rejects a second command and format tokens. */
static int plain_text(const char *text) {
    size_t n;
    if (!text || !text[0]) return 0;
    n = strlen(text);
    if (n >= QA_TEXT - 24) return 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (c < 32 || c == ';' || c == '"' || c == '\\' || c == '%' || c == '`') return 0;
    }
    return 1;
}

static int plain_number(const char *text) {
    int dot = 0;
    if (!text || !text[0]) return 0;
    if (*text == '+' || *text == '-') text++;
    if (!*text) return 0;
    for (const char *p = text; *p; ++p) {
        if (*p == '.' && !dot) { dot = 1; continue; }
        if (*p < '0' || *p > '9') return 0;
    }
    return 1;
}

static void add_cmd(const char *text, int needs_inventory) {
    if (slot_count >= QA_SLOTS || !text || strlen(text) >= QA_TEXT) {
        fprintf(stderr, "PREY_QA_CHEAT drop=%s\n", text ? text : "-");
        return;
    }
    snprintf(slots[slot_count].text, QA_TEXT, "%s", text);
    slots[slot_count].needs_inventory = needs_inventory;
    slots[slot_count].sent = 0;
    slot_count++;
}

static void add_flag(const char *prop, const char *command) {
    char value[PROP_VALUE_MAX];
    if (!prop_get(prop, value, sizeof value)) return;
    saw_props = 1;
    if (!strcmp(value, "1")) add_cmd(command, 0);
    else fprintf(stderr, "PREY_QA_CHEAT prop=%s ignored=%s\n", prop, value);
}

static void add_numbered(const char *prop, const char *command, int needs_inventory) {
    char value[PROP_VALUE_MAX], line[QA_TEXT];
    if (!prop_get(prop, value, sizeof value)) return;
    saw_props = 1;
    if (!plain_number(value)) {
        fprintf(stderr, "PREY_QA_CHEAT prop=%s ignored=%s\n", prop, value);
        return;
    }
    snprintf(line, sizeof line, "%s %s", command, value);
    add_cmd(line, needs_inventory);
}

static void add_tail(const char *prop, const char *command, int needs_inventory) {
    char value[PROP_VALUE_MAX], line[QA_TEXT];
    if (!prop_get(prop, value, sizeof value)) return;
    saw_props = 1;
    if (!plain_text(value)) {
        fprintf(stderr, "PREY_QA_CHEAT prop=%s ignored\n", prop);
        return;
    }
    snprintf(line, sizeof line, "%s %s", command, value);
    add_cmd(line, needs_inventory);
}

static void add_preset(const char *name) {
    if (!strcmp(name, "fight")) {
        add_cmd("g_godMode 1", 0);
        add_cmd("g_infiniteAmmo 1", 0);
        add_cmd("pl_infinite_stamina 1", 0);
        add_cmd("pl_health 500", 0);
    } else if (!strcmp(name, "ghost")) {
        add_cmd("g_godMode 1", 0);
        add_cmd("p_fly_mode 1", 0);
    } else if (!strcmp(name, "mod")) {
        add_cmd("pl_infiniteNeuromods 1", 0);
        add_cmd("i_giveitem ArkPickups.Player.Neuromod 12", 1);
    } else {
        fprintf(stderr, "PREY_QA_CHEAT prop=debug.prey.qa_preset ignored=%s\n", name);
    }
}

static void append_arg(char *command_line, size_t command_cap, char *full_command_line, size_t full_cap, const char *arg) {
    if (strlen(command_line) + strlen(arg) >= command_cap ||
        strlen(full_command_line) + strlen(arg) >= full_cap) {
        fprintf(stderr, "PREY_QA_CHEAT skipped=command-line-full arg=%s\n", arg);
        return;
    }
    strcat(command_line, arg);
    strcat(full_command_line, arg);
}

void prey_qa_cheats_init(char *command_line, size_t command_cap, char *full_command_line, size_t full_cap) {
    char value[PROP_VALUE_MAX];
    slot_count = 0;
    saw_props = 0;
    map_level[0] = 0;
    live_enabled = live_seen = 0;
    live_next_ms = 0;
    live_queue.count = live_queue.next = 0;
    char allow_live[PROP_VALUE_MAX];
    if (prop_get("debug.prey.qa_allow", allow_live, sizeof allow_live) && !strcmp(allow_live, "1") &&
        prop_get("debug.prey.qa_live", value, sizeof value) && !strcmp(value, "1")) {
        saw_props = 1;
        const char *dir = getenv("PREY_PORT_DIR");
        if (dir && dir[0] && snprintf(live_path, sizeof live_path, "%s/qa-live.txt", dir) < (int)sizeof live_path)
            live_enabled = 1;
        else fprintf(stderr, "PREY_QA_LIVE skip=port-dir\n");
    }
    if (prop_get("debug.prey.qa_preset", value, sizeof value)) {
        saw_props = 1;
        add_preset(value);
    }
    add_flag("debug.prey.qa_god", "g_godMode 1");
    add_flag("debug.prey.qa_fly", "p_fly_mode 1");
    add_flag("debug.prey.qa_ammo", "g_infiniteAmmo 1");
    add_flag("debug.prey.qa_neuromods", "pl_infiniteNeuromods 1");
    add_flag("debug.prey.qa_stamina", "pl_infinite_stamina 1");
    add_numbered("debug.prey.qa_health", "pl_health", 0);
    add_numbered("debug.prey.qa_timescale", "t_Scale", 0);
    add_tail("debug.prey.qa_give", "i_giveitem", 1);
    add_tail("debug.prey.qa_pack", "i_giveequipmentpack", 1);
    add_tail("debug.prey.qa_spawn", "spawnActor", 0);
    add_tail("debug.prey.qa_goto", "goto", 0);
    load_action = QA_LOAD_NONE;
    if (prop_get("debug.prey.qa_reload", value, sizeof value) && !strcmp(value, "1"))
        load_action = QA_RELOAD;
    if (prop_get("debug.prey.qa_quickload", value, sizeof value) && !strcmp(value, "1"))
        load_action = QA_QUICKLOAD;
    if (load_action) saw_props = 1;
    if (prop_get("debug.prey.qa_map", value, sizeof value)) {
        saw_props = 1;
        if (plain_text(value)) snprintf(map_level, sizeof map_level, "%s", value);
        else fprintf(stderr, "PREY_QA_CHEAT prop=debug.prey.qa_map ignored\n");
    }
    /* One extra retail console line. Stays off unless qa_allow=1, because it
     * can name a CVar the command-line allowlist would reject. */
    if (prop_get("debug.prey.qa_cmd", value, sizeof value)) {
        char allow[PROP_VALUE_MAX];
        saw_props = 1;
        if (!(prop_get("debug.prey.qa_allow", allow, sizeof allow) && !strcmp(allow, "1")))
            fprintf(stderr, "PREY_QA_CHEAT prop=debug.prey.qa_cmd ignored=allow\n");
        else if (!plain_text(value))
            fprintf(stderr, "PREY_QA_CHEAT prop=debug.prey.qa_cmd ignored\n");
        else
            add_cmd(value, 0);
    }
    if (!saw_props) return;
    if (!strstr(full_command_line, "-devmode"))
        append_arg(command_line, command_cap, full_command_line, full_cap, " -devmode");
    if (map_level[0]) {
        char arg[QA_TEXT + 8];
        snprintf(arg, sizeof arg, " +map %s", map_level);
        append_arg(command_line, command_cap, full_command_line, full_cap, arg);
    }
    fprintf(stderr, "PREY_QA_CHEAT devmode=1 map=%s commands=%d\n",
            map_level[0] ? map_level : "-", slot_count);
    for (int i = 0; i < slot_count; ++i)
        fprintf(stderr, "PREY_QA_CHEAT queue=%s inventory=%d\n", slots[i].text, slots[i].needs_inventory);
}

void prey_qa_cheats_on_load(void) {
    for (int i = 0; i < slot_count; ++i) slots[i].sent = 0;
}

int prey_qa_cheats_waiting(void) {
    if (live_enabled || load_action) return 1;
    for (int i = 0; i < slot_count; ++i)
        if (!slots[i].sent) return 1;
    return 0;
}

/* A load initiated by QA must not rearm itself on the next portLoad. */
enum QaLoadAction prey_qa_cheats_take_load(void) {
    return atomic_exchange(&load_action, QA_LOAD_NONE);
}

const char *prey_qa_cheats_take(int inventory_ready) {
    for (int i = 0; i < slot_count; ++i) {
        if (slots[i].sent) continue;
        if (slots[i].needs_inventory && !inventory_ready) continue;
        slots[i].sent = 1;
        return slots[i].text;
    }
    return NULL;
}

static void live_reject(const char *reason) {
    fprintf(stderr, "PREY_QA_LIVE skip=%s\n", reason);
}

const char *prey_qa_live_take(void) {
    if (!live_enabled) return NULL;
    if (live_queue.next == live_queue.count) {
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now)) return NULL;
        uint64_t ms = (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
        if (ms < live_next_ms) return NULL;
        live_next_ms = ms + 500;
        struct stat st;
        if (stat(live_path, &st) || st.st_size <= 0) return NULL;
        if (live_seen && st.st_size == live_size && st.st_mtim.tv_sec == live_mtime.tv_sec &&
            st.st_mtim.tv_nsec == live_mtime.tv_nsec) return NULL;
        FILE *f = fopen(live_path, "rb");
        if (!f) { live_reject("open"); return NULL; }
        char data[QA_LIVE_CAP];
        size_t n = fread(data, 1, sizeof data, f);
        int failed = ferror(f);
        fclose(f);
        if (failed) { live_reject("read"); return NULL; }
        live_seen = 1;
        live_size = st.st_size;
        live_mtime = st.st_mtim;
        prey_qa_live_parse(&live_queue, data, n, st.st_size > (off_t)n, live_reject);
        fprintf(stderr, "PREY_QA_LIVE file=%s lines=%u\n", live_path, live_queue.count);
    }
    if (live_queue.next == live_queue.count) return NULL;
    const char *line = live_queue.text + live_queue.offsets[live_queue.next++];
    fprintf(stderr, "PREY_QA_LIVE exec=%.120s\n", line);
    return line;
}
