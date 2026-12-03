/* Prey-specific HLE: present timestamps, save.meta, and imports the shared
 * Frostpunk host does not implement. Audio output is prey_aaudio_sink.c. */
#define _GNU_SOURCE
#include "prey_playtest.h"
#include "prey_platform.h"
#include "prey_ws2.h"
#include "port_logic.h"
#include "win64.h"
#include "win64_kernel.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <vulkan/vulkan.h>
#include "renderer_failure.h"   /* launcher/native/replacements */

extern int win64_threads_call(CPU *c, const char *name);
extern void prey_bink_stub_open(CPU *c);

/* Win64 SLIST_HEADER: depth in bits 0..15, sequence in bits 16..63, and a
 * 16-byte-aligned Next pointer in the second qword (low 4 bits reserved). */
static pthread_mutex_t slist_mu = PTHREAD_MUTEX_INITIALIZER;

static int slist_op(CPU *c, const char *name);
/* InterlockedPop/PushEntrySList as prey_platform_import runs them (chain step 0). */
int prey_slist_fast_pop(CPU *c) { return slist_op(c, "InterlockedPopEntrySList"); }
int prey_slist_fast_push(CPU *c) { return slist_op(c, "InterlockedPushEntrySList"); }

static int slist_op(CPU *c, const char *name) {
    uint64_t header = c->rcx;
    uint64_t words[2];
    pthread_mutex_lock(&slist_mu);
    memcpy(words, (void *)(uintptr_t)header, 16);
    if (!strcmp(name, "InterlockedPopEntrySList")) {
        uint64_t entry = words[1] & ~UINT64_C(0xF);
        if (entry) {
            uint64_t next = 0;
            uint32_t depth = (uint32_t)(words[0] & 0xffff);
            memcpy(&next, (void *)(uintptr_t)entry, 8);
            if (depth) --depth;
            words[0] = (((words[0] >> 16) + 1) << 16) | depth;
            words[1] = next & ~UINT64_C(0xF);
            memcpy((void *)(uintptr_t)header, words, 16);
        }
        c->rax = entry;
    } else if (!strcmp(name, "InterlockedPushEntrySList")) {
        uint64_t entry = c->rdx;
        uint64_t old = words[1] & ~UINT64_C(0xF);
        uint32_t depth = ((uint32_t)(words[0] & 0xffff) + 1) & 0xffff;
        memcpy((void *)(uintptr_t)entry, &old, 8);
        words[0] = (((words[0] >> 16) + 1) << 16) | depth;
        words[1] = entry & ~UINT64_C(0xF);
        memcpy((void *)(uintptr_t)header, words, 16);
        c->rax = old;
    } else if (!strcmp(name, "InterlockedFlushSList")) {
        uint64_t old = words[1] & ~UINT64_C(0xF);
        words[0] = ((words[0] >> 16) + 1) << 16;
        words[1] = 0;
        memcpy((void *)(uintptr_t)header, words, 16);
        c->rax = old;
    } else if (!strcmp(name, "InterlockedPushListSList")) {
        uint64_t old = words[1] & ~UINT64_C(0xF);
        uint32_t depth = ((uint32_t)(words[0] & 0xffff) + (uint32_t)c->r9) & 0xffff;
        memcpy((void *)(uintptr_t)c->r8, &old, 8);
        words[0] = (((words[0] >> 16) + 1) << 16) | depth;
        words[1] = c->rdx & ~UINT64_C(0xF);
        memcpy((void *)(uintptr_t)header, words, 16);
        c->rax = old;
    } else if (!strcmp(name, "QueryDepthSList")) {
        c->rax = words[0] & 0xffff;
    } else {
        pthread_mutex_unlock(&slist_mu);
        return 0;
    }
    pthread_mutex_unlock(&slist_mu);
    return 1;
}

static const char *locale_text(uint32_t type) {
    switch (type & ~0xA0000000u) {
    case 0x1: return "0409";
    case 0x2: return "English (United States)";
    case 0x3: return "ENU";
    case 0x4: return "English";
    case 0x5: return "1";
    case 0x6: return "United States";
    case 0x7: return "USA";
    case 0x8: return "United States";
    case 0x9: return "0409";
    case 0xA: return "1";
    case 0xB: return "1252";
    case 0xE: return ".";
    case 0xF: return ",";
    case 0x10: return "3;0";
    case 0x14: return "1";
    case 0x15: return "0123456789";
    case 0x1F: return ",";
    case 0x20: return "1";
    case 0x59: return "en";
    case 0x5A: return "US";
    case 0x1001: return "English";
    case 0x1002: return "United States";
    case 0x1004: return "1252";
    default: return NULL;
    }
}

static int locale_info(CPU *c, int wide) {
    const char *text = locale_text((uint32_t)c->rdx);
    uint32_t count;
    int32_t capacity = (int32_t)c->r9;
    static int missed;
    if (!text) {
        if (missed < 8) { fprintf(stderr, "LOCALE_INFO miss lcid=0x%x type=0x%x\n", (unsigned)c->rcx, (unsigned)c->rdx); ++missed; }
        win64_set_error(87);
        c->rax = 0;
        return 1;
    }
    count = (uint32_t)strlen(text) + 1;
    if (capacity < 0) { win64_set_error(87); c->rax = 0; return 1; }
    if (!capacity) { c->rax = count; return 1; }
    if ((uint32_t)capacity < count || !c->r8) { win64_set_error(122); c->rax = 0; return 1; }
    if (!wide) memcpy((void *)(uintptr_t)c->r8, text, count);
    else {
        uint16_t *out = (uint16_t *)(uintptr_t)c->r8;
        for (uint32_t i = 0; i < count; ++i) out[i] = (uint8_t)text[i];
    }
    win64_set_error(0);
    c->rax = count;
    return 1;
}

/* GetUserDefaultLocaleName. The caller at 0x180D83D79 passes cch 0x55 and
 * treats eax==0 as failure. It then reads wchar index 3 (the "US" in "en-US").
 * The length includes the NUL, matching kernel32. */
static int user_locale_name(CPU *c) {
    static const uint16_t name[] = {'e', 'n', '-', 'U', 'S', 0};
    enum { need = 6 };
    int32_t cch = (int32_t)c->rdx;
    static int logged;
    if (cch < 0 || (cch > 0 && !c->rcx)) {
        win64_set_error(87);
        c->rax = 0;
        return 1;
    }
    if (!cch) {
        c->rax = need;
        return 1;
    }
    if (cch < need) {
        win64_set_error(122);
        c->rax = 0;
        return 1;
    }
    memcpy(win64_pointer(c->rcx, (size_t)need * 2, 1), name, sizeof name);
    win64_set_error(0);
    c->rax = need;
    if (logged < 4) {
        fprintf(stderr, "PREY_LOCALE_NAME chars=%d\n", need);
        ++logged;
    }
    return 1;
}

/* A too-small or NULL buffer returns the required TCHARs, including the NUL.
 * A buffer that fits returns the length without the NUL, matching kernel32. */
static int system_path(CPU *c, int wide, const char *path) {
    uint32_t chars = (uint32_t)strlen(path);
    uint32_t capacity = (uint32_t)c->rdx;
    static int logged;
    if (capacity <= chars || !c->rcx) { c->rax = chars + 1; return 1; }
    if (!wide) memcpy((void *)(uintptr_t)c->rcx, path, (size_t)chars + 1);
    else {
        uint16_t *out = (uint16_t *)(uintptr_t)c->rcx;
        for (uint32_t i = 0; i <= chars; ++i) out[i] = (uint8_t)path[i];
    }
    if (logged < 4) { fprintf(stderr, "SYSTEM_DIRECTORY wide=%d chars=%u\n", wide, chars); ++logged; }
    c->rax = chars;
    return 1;
}

static int ini_match(const char *text, size_t n, const char *key) {
    size_t i = 0;
    for (; i < n && key[i]; ++i) {
        unsigned char a = (unsigned char)text[i], b = (unsigned char)key[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + 32);
        if (a != b) return 0;
    }
    return i == n && !key[i];
}
static int ini_lookup(const char *text, const char *app, const char *key, char *value, size_t cap) {
    int inside = 0;
    const char *p = text;
    while (*p) {
        const char *line = p;
        size_t s = 0, n, eq, ke, vs, vn;
        while (*p && *p != '\n' && *p != '\r') ++p;
        n = (size_t)(p - line);
        if (*p == '\r') ++p;
        if (*p == '\n') ++p;
        while (n && (line[n - 1] == ' ' || line[n - 1] == '\t')) --n;
        while (s < n && (line[s] == ' ' || line[s] == '\t')) ++s;
        if (s >= n || line[s] == ';' || line[s] == '#') continue;
        if (line[s] == '[') {
            size_t e = s + 1;
            while (e < n && line[e] != ']') ++e;
            inside = e < n && ini_match(line + s + 1, e - (s + 1), app);
            continue;
        }
        if (!inside) continue;
        eq = s;
        while (eq < n && line[eq] != '=') ++eq;
        if (eq >= n) continue;
        ke = eq;
        while (ke > s && (line[ke - 1] == ' ' || line[ke - 1] == '\t')) --ke;
        if (!ini_match(line + s, ke - s, key)) continue;
        vs = eq + 1;
        while (vs < n && (line[vs] == ' ' || line[vs] == '\t')) ++vs;
        vn = n - vs;
        if (vn >= cap) vn = cap - 1;
        memcpy(value, line + vs, vn);
        value[vn] = 0;
        return 1;
    }
    return 0;
}
static int profile_read(const char *guest, char *text, size_t cap) {
    int fd = -1;
    void *token = NULL;
    size_t used = 0;
    if (win64_kernel_stream_open((uint64_t)(uintptr_t)guest, 0, 0, 0, -1, &fd, &token)) return 0;
    FILE *stream = win64_kernel_stream_file(fd, token, "rb");
    if (stream) {
        if (cap) used = fread(text, 1, cap - 1, stream);
        if (ferror(stream)) used = 0;
        fclose(stream);
    } else close(fd);
    if (cap) text[used] = 0;
    win64_kernel_stream_close(token);
    return used > 0;
}
static uint32_t copy_capped(char *dst, uint32_t cap, const char *src) {
    size_t n;
    if (!cap) return 0;
    n = strlen(src);
    if (n >= cap) n = (size_t)cap - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
    return (uint32_t)n;
}
/* Relative names are resolved in the Windows directory, matching kernel32.
 * The caller at 0x180E101A0 asks system.ini for boot.description/display.drv
 * and prints the default when that file is absent. */
static int profile_string(CPU *c) {
    const char *app = c->rcx ? win64_string_a(c->rcx) : NULL;
    const char *key = c->rdx ? win64_string_a(c->rdx) : NULL;
    const char *fallback = c->r8 ? win64_string_a(c->r8) : "";
    uint64_t buffer = c->r9;
    uint32_t cap = (uint32_t)win64_argument(c, 4);
    uint64_t file_ptr = win64_argument(c, 5);
    const char *file = file_ptr ? win64_string_a(file_ptr) : NULL;
    char guest[520], found[512], *text = NULL;
    const char *value = fallback ? fallback : "";
    int hit = 0;
    if (!buffer || !cap) { win64_set_error(87); c->rax = 0; return 1; }
    if (app && key && file && file[0]) {
        int rooted = file[0] == '\\' || file[0] == '/' ||
            (((file[0] >= 'A' && file[0] <= 'Z') || (file[0] >= 'a' && file[0] <= 'z')) && file[1] == ':');
        int wrote = rooted ? snprintf(guest, sizeof guest, "%s", file) : snprintf(guest, sizeof guest, "C:\\Windows\\%s", file);
        if (wrote > 0 && (size_t)wrote < sizeof guest) {
            text = malloc(65536);
            if (text && profile_read(guest, text, 65536) && ini_lookup(text, app, key, found, sizeof found)) {
                value = found;
                hit = 1;
            }
        }
    }
    free(text);
    c->rax = copy_capped(win64_pointer(buffer, cap, 1), cap, value);
    static int logged;
    if (logged < 8) {
        fprintf(stderr, "PROFILE_STRING file=%s app=%s key=%s hit=%d text=%s\n", file ? file : "", app ? app : "", key ? key : "", hit, value);
        ++logged;
    }
    win64_set_error(0);
    return 1;
}
static _Noreturn void profile_stop(const char *why) {
    fprintf(stderr, "STOP profile string %s\n", why);
    fflush(stderr);
    _Exit(73);
}
void prey_profile_self_test(void) {
    static const char body[] = "[boot.description]\r\ndisplay.drv=Adreno\r\n";
    char path[] = "C:\\PreyProfile\\prey_display.ini", relative[] = "system.ini";
    char app[] = "boot.description", key[] = "display.drv", fallback[] = "(Unknown graphics card)";
    char buffer[128];
    uint64_t stack[12];
    int fd = -1;
    void *token = NULL;
    CPU c;
    memset(stack, 0, sizeof stack);
    memset(buffer, 0xa5, sizeof buffer);
    if (win64_kernel_stream_open((uint64_t)(uintptr_t)path, 0, 1, 0, -1, &fd, &token)) profile_stop("create");
    if (write(fd, body, sizeof body - 1) != (ssize_t)(sizeof body - 1)) profile_stop("write");
    close(fd);
    win64_kernel_stream_close(token);
    win64_region_add((uintptr_t)path, sizeof path, 0);
    win64_region_add((uintptr_t)relative, sizeof relative, 0);
    win64_region_add((uintptr_t)app, sizeof app, 0);
    win64_region_add((uintptr_t)key, sizeof key, 0);
    win64_region_add((uintptr_t)fallback, sizeof fallback, 0);
    win64_region_add((uintptr_t)buffer, sizeof buffer, 1);
    win64_region_add((uintptr_t)stack, sizeof stack, 1);
    c = (CPU){0};
    c.rsp = (uintptr_t)&stack[2];
    c.rcx = (uintptr_t)app;
    c.rdx = (uintptr_t)key;
    c.r8 = (uintptr_t)fallback;
    c.r9 = (uintptr_t)buffer;
    stack[7] = sizeof buffer;
    stack[8] = (uintptr_t)path;
    if (!win64_dispatch_import(&c, "KERNEL32.dll", "GetPrivateProfileStringA") || c.rax != 6 || strcmp(buffer, "Adreno") || c.rsp != (uintptr_t)&stack[3])
        profile_stop("value");
    memset(buffer, 0xa5, sizeof buffer);
    c = (CPU){0};
    c.rsp = (uintptr_t)&stack[2];
    c.rcx = (uintptr_t)app;
    c.rdx = (uintptr_t)key;
    c.r8 = (uintptr_t)fallback;
    c.r9 = (uintptr_t)buffer;
    stack[7] = 0x80;
    stack[8] = (uintptr_t)relative;
    if (!win64_dispatch_import(&c, "KERNEL32.dll", "GetPrivateProfileStringA") || c.rax != strlen(fallback) || strcmp(buffer, fallback))
        profile_stop("default");
    memset(buffer, 0xa5, sizeof buffer);
    c = (CPU){0};
    c.rsp = (uintptr_t)&stack[2];
    c.rcx = (uintptr_t)app;
    c.rdx = (uintptr_t)key;
    c.r8 = (uintptr_t)fallback;
    c.r9 = (uintptr_t)buffer;
    stack[7] = 4;
    stack[8] = (uintptr_t)path;
    if (!win64_dispatch_import(&c, "KERNEL32.dll", "GetPrivateProfileStringA") || c.rax != 3 || memcmp(buffer, "Adr", 4) || buffer[4] != (char)0xa5)
        profile_stop("short");
    win64_region_remove((uintptr_t)path);
    win64_region_remove((uintptr_t)relative);
    win64_region_remove((uintptr_t)app);
    win64_region_remove((uintptr_t)key);
    win64_region_remove((uintptr_t)fallback);
    win64_region_remove((uintptr_t)buffer);
    win64_region_remove((uintptr_t)stack);
    fputs("PREY_PROFILE_SELF_TEST value=1 default=1 short=1 passed\n", stderr);
}
static _Noreturn void wide_stop(const char *why) {
    fprintf(stderr, "STOP wide utf16 %s\n", why);
    fflush(stderr);
    _Exit(73);
}
/* "abX\0" is one 32-bit unit 0x00580062 plus a leftover 'X', so libc wcs*
 * misses the 16-bit 'b'. The load searches L"%password%" the same way. */
void prey_wide_self_test(void) {
    static const uint16_t hay[] = { 'a', 'b', 'X', 0 };
    static const uint16_t needle[] = { '%', 'p', 'a', 's', 's', 'w', 'o', 'r', 'd', '%', 0 };
    static const uint16_t sentence[] = {
        'u', 's', 'e', 'r', ' ', '%', 'p', 'a', 's', 's', 'w', 'o', 'r', 'd', '%', ' ', 'o', 'k', 0
    };
    static const uint16_t missing[] = { 'z', 0 };
    static const uint16_t empty[] = { 0 };
    CPU c;
    memset(&c, 0, sizeof c);
    c.rcx = (uintptr_t)sentence;
    c.rdx = (uintptr_t)needle;
    if (!prey_platform_import(&c, "vcruntime140.dll", "wcsstr") || c.rax != (uintptr_t)(sentence + 5))
        wide_stop("wcsstr");
    c.rcx = (uintptr_t)hay;
    c.rdx = (uintptr_t)missing;
    if (!prey_platform_import(&c, "vcruntime140.dll", "wcsstr") || c.rax)
        wide_stop("wcsstr miss");
    c.rdx = (uintptr_t)empty;
    if (!prey_platform_import(&c, "vcruntime140.dll", "wcsstr") || c.rax != (uintptr_t)hay)
        wide_stop("wcsstr empty");
    c.rcx = 0;
    c.rdx = (uintptr_t)needle;
    if (!prey_platform_import(&c, "vcruntime140.dll", "wcsstr") || c.rax)
        wide_stop("wcsstr null");
    c.rcx = (uintptr_t)hay;
    c.rdx = 'b';
    if (!prey_platform_import(&c, "vcruntime140.dll", "wcschr") || c.rax != (uintptr_t)(hay + 1))
        wide_stop("wcschr");
    c.rdx = 'a';
    if (!prey_platform_import(&c, "vcruntime140.dll", "wcsrchr") || c.rax != (uintptr_t)hay)
        wide_stop("wcsrchr");
    c.rdx = 'X';
    if (!prey_platform_import(&c, "vcruntime140.dll", "wcsrchr") || c.rax != (uintptr_t)(hay + 2))
        wide_stop("wcsrchr last");
    c.rdx = 0;
    if (!prey_platform_import(&c, "vcruntime140.dll", "wcschr") || c.rax != (uintptr_t)(hay + 3))
        wide_stop("wcschr nul");
    c.rcx = (uintptr_t)hay;
    if (!prey_platform_import(&c, "kernel32.dll", "lstrlenW") || c.rax != 3)
        wide_stop("lstrlenW");
    c.rcx = 0;
    if (!prey_platform_import(&c, "kernel32.dll", "lstrlenW") || c.rax)
        wide_stop("lstrlenW null");
    fputs("PREY_WIDE_SELF_TEST wcsstr=1 wcschr=1 wcsrchr=1 lstrlen=3 passed\n", stderr);
}
/* Optional outs stay untouched. A short name or filesystem buffer is
 * ERROR_BAD_LENGTH and writes nothing. NULL root means the current volume. */
static int volume_text_fits(uint64_t dest, uint32_t cap, const char *text) {
    return !dest || cap >= (uint32_t)strlen(text) + 1u;
}

static void volume_text_write(uint64_t dest, int wide, const char *text) {
    uint32_t n = (uint32_t)strlen(text);
    uint32_t i;
    if (!dest) return;
    if (!wide) {
        memcpy((void *)(uintptr_t)dest, text, (size_t)n + 1u);
        return;
    }
    {
        uint16_t *out = (uint16_t *)(uintptr_t)dest;
        for (i = 0; i <= n; ++i) out[i] = (uint8_t)text[i];
    }
}

static int volume_information(CPU *c, int wide) {
    static const uint32_t serial = 0x4A3C1E27u;
    static const uint32_t component = 255u;
    static const uint32_t flags = 0x000700FFu;
    uint64_t name = c->rdx;
    uint32_t name_cap = (uint32_t)c->r8;
    uint64_t serial_ptr = c->r9;
    uint64_t component_ptr = win64_argument(c, 4);
    uint64_t flags_ptr = win64_argument(c, 5);
    uint64_t fs = win64_argument(c, 6);
    uint32_t fs_cap = (uint32_t)win64_argument(c, 7);
    static int logged;
    if (c->rcx) {
        int empty = wide ? *(const uint16_t *)(uintptr_t)c->rcx == 0
                         : *(const char *)(uintptr_t)c->rcx == 0;
        if (empty) { win64_set_error(123); c->rax = 0; return 1; }
    }
    if (!volume_text_fits(name, name_cap, "PREY") || !volume_text_fits(fs, fs_cap, "NTFS")) {
        win64_set_error(24);
        c->rax = 0;
        return 1;
    }
    volume_text_write(name, wide, "PREY");
    volume_text_write(fs, wide, "NTFS");
    if (serial_ptr) memcpy((void *)(uintptr_t)serial_ptr, &serial, 4);
    if (component_ptr) memcpy((void *)(uintptr_t)component_ptr, &component, 4);
    if (flags_ptr) memcpy((void *)(uintptr_t)flags_ptr, &flags, 4);
    win64_set_error(0);
    c->rax = 1;
    if (logged < 4) {
        fprintf(stderr, "PREY_VOLUME wide=%d serial=0x%x\n", wide, serial);
        ++logged;
    }
    return 1;
}

/* Win64 WCHAR is UTF-16. Android wchar_t is 32-bit, so libc wcs* walks past a
 * 16-bit NUL. The load at 0x1815E5811 searches for L"%password%" that way. */
static const uint16_t *utf16_at(uint64_t address) {
    return (const uint16_t *)(uintptr_t)address;
}
static uint64_t utf16_length(uint64_t text) {
    const uint16_t *units;
    size_t count;
    if (!text) return 0;
    units = utf16_at(text);
    for (count = 0; units[count]; ++count) {}
    return count;
}
static uint64_t utf16_find(uint64_t text, uint16_t needle, int last) {
    const uint16_t *units;
    uint64_t found;
    size_t index;
    if (!text) return 0;
    units = utf16_at(text);
    found = 0;
    for (index = 0;; ++index) {
        uint16_t unit = units[index];
        if (unit == needle) {
            found = text + index * 2u;
            if (!last) return found;
        }
        if (!unit) return found;
    }
}
static uint64_t utf16_search(uint64_t haystack, uint64_t needle) {
    const uint16_t *hay, *pin;
    size_t start, step;
    if (!haystack || !needle) return 0;
    hay = utf16_at(haystack);
    pin = utf16_at(needle);
    if (!pin[0]) return haystack;
    for (start = 0; hay[start]; ++start) {
        for (step = 0; pin[step] && hay[start + step] == pin[step]; ++step) {}
        if (!pin[step]) return haystack + start * 2u;
    }
    return 0;
}
static int prey_kernel_extra(CPU *c, const char *name) {
    /* Bink 2's worker threads name themselves through GetProcAddress (Windows 10 1607+); the
     * name is only a debugging aid: S_OK. */
    if (!strcmp(name, "SetThreadDescription")) { c->rax = 0; return 1; }
    if (!strcmp(name, "GetThreadDescription")) { c->rax = UINT64_C(0x80004001); return 1; }
    if (!strcmp(name, "DisableThreadLibraryCalls") || !strcmp(name, "SetCurrentDirectoryA") ||
        !strcmp(name, "SetCurrentDirectoryW")) {
        c->rax = 1;
        return 1;
    }
    if (!strcmp(name, "SetErrorMode")) { c->rax = 0; return 1; }
    /* Native x64. A WOW64 directory does not exist, and the caller at
     * 0x180D88417 treats last-error 120 as "not a 32-bit process". */
    if (!strcmp(name, "GetPrivateProfileStringA")) return profile_string(c);
    if (!strcmp(name, "GetLocaleInfoA") || !strcmp(name, "GetLocaleInfoW"))
        return locale_info(c, name[13] == 'W');
    if (!strcmp(name, "GetUserDefaultLocaleName")) return user_locale_name(c);
    if (!strcmp(name, "GetWindowsDirectoryA") || !strcmp(name, "GetWindowsDirectoryW"))
        return system_path(c, name[19] == 'W', "C:\\Windows");
    if (!strcmp(name, "GetSystemDirectoryA") || !strcmp(name, "GetSystemDirectoryW"))
        return system_path(c, name[strlen(name) - 1] == 'W', "C:\\Windows\\System32");
    if (!strcmp(name, "GetVolumeInformationA") || !strcmp(name, "GetVolumeInformationW"))
        return volume_information(c, name[strlen(name) - 1] == 'W');
    if (!strcmp(name, "GetSystemWow64DirectoryA") || !strcmp(name, "GetSystemWow64DirectoryW")) {
        win64_set_error(120);
        c->rax = 0;
        return 1;
    }
    if (!strcmp(name, "DebugBreak")) { fprintf(stderr, "PREY_DEBUGBREAK\n"); c->rax = 0; return 1; }
    if (!strcmp(name, "lstrlenA")) { c->rax = c->rcx ? (uint64_t)strlen((const char *)(uintptr_t)c->rcx) : 0; return 1; }
    if (!strcmp(name, "lstrlenW")) { c->rax = utf16_length(c->rcx); return 1; }
    if (!strcmp(name, "VerifyVersionInfoW") || !strcmp(name, "VerifyVersionInfoA")) { c->rax = 1; return 1; }
    if (!strcmp(name, "VerSetConditionMask")) {
        uint64_t mask = c->rcx;
        uint32_t type = (uint32_t)c->rdx;
        unsigned condition = (unsigned)c->r8 & 7u;
        for (unsigned bit = 0; bit < 8; ++bit) {
            if (type & (1u << bit)) {
                unsigned shift = bit * 3u;
                mask = (mask & ~(UINT64_C(7) << shift)) | ((uint64_t)condition << shift);
            }
        }
        c->rax = mask;
        return 1;
    }
    if (!strcmp(name, "LocalAlloc")) {
        c->rax = win64_alloc(c->rdx ? (size_t)c->rdx : 1, (c->rcx & 0x40) != 0);
        return 1;
    }
    if (!strcmp(name, "LocalFree")) {
        if (c->rcx) win64_free(c->rcx);
        c->rax = 0;
        return 1;
    }
    if (!strcmp(name, "GetVersionExA")) {
        unsigned char *info = (unsigned char *)(uintptr_t)c->rcx;
        uint32_t size = 0, major = 10, minor = 0, build = 19045, platform = 2;
        memcpy(&size, info, 4);
        if (size < 148) { win64_set_error(122); c->rax = 0; return 1; }
        memset(info + 4, 0, size - 4);
        memcpy(info + 4, &major, 4);
        memcpy(info + 8, &minor, 4);
        memcpy(info + 12, &build, 4);
        memcpy(info + 16, &platform, 4);
        c->rax = 1;
        return 1;
    }
    if (!strcmp(name, "GlobalMemoryStatusEx")) {
        unsigned char *info = (unsigned char *)(uintptr_t)c->rcx;
        uint32_t length = 0, load = 40;
        uint64_t total = UINT64_C(16) << 30, avail = UINT64_C(8) << 30;
        memcpy(&length, info, 4);
        if (length < 64) { c->rax = 0; return 1; }
        memset(info + 4, 0, 60);
        memcpy(info + 4, &load, 4);
        memcpy(info + 8, &total, 8);
        memcpy(info + 16, &avail, 8);
        memcpy(info + 24, &total, 8);
        memcpy(info + 32, &avail, 8);
        memcpy(info + 40, &total, 8);
        memcpy(info + 48, &avail, 8);
        c->rax = 1;
        return 1;
    }
    if (!strcmp(name, "GetCurrentDirectoryA")) {
        const char *cwd = "C:\\Prey";
        size_t length = strlen(cwd);
        uint32_t capacity = (uint32_t)c->rcx;
        if (capacity <= length) { c->rax = length + 1; return 1; }
        memcpy((void *)(uintptr_t)c->rdx, cwd, length + 1);
        c->rax = length;
        return 1;
    }
    return 0;
}

int prey_export_extra(const char *module, const char *name) {
    if (!module || !name) return 0;
    if (!strcasecmp(module, "bink2w64.dll")) return 1;
    if (!strcasecmp(module, "d3d11.dll") &&
        (!strcmp(name, "D3D11CreateDevice") || !strcmp(name, "D3D11CreateDeviceAndSwapChain"))) return 1;
    if (!strcasecmp(module, "dxgi.dll") &&
        (!strcmp(name, "CreateDXGIFactory") || !strcmp(name, "CreateDXGIFactory1") || !strcmp(name, "CreateDXGIFactory2"))) return 1;
    if (!strcasecmp(module, "d3dcompiler_47.dll") &&
        (!strcmp(name, "D3DReflect") || !strcmp(name, "D3DDisassemble"))) return 1;
    return 0;
}

/* NTSTATUS. The caller at 0x180D88332 treats any nonzero eax as failure, then
 * classifies Windows 10 only when platform is 2, major is 10 and minor is 0. */
static int rtl_get_version(CPU *c) {
    unsigned char *info;
    uint32_t size = 0, major = 10, minor = 0, build = 19045, platform = 2;
    uint16_t zero16 = 0;
    if (!c->rcx) { c->rax = UINT64_C(0xC000000D); return 1; }
    info = (unsigned char *)(uintptr_t)c->rcx;
    memcpy(&size, info, 4);
    if (size != 276 && size < 284) { c->rax = UINT64_C(0xC000000D); return 1; }
    memcpy(info + 4, &major, 4);
    memcpy(info + 8, &minor, 4);
    memcpy(info + 12, &build, 4);
    memcpy(info + 16, &platform, 4);
    memset(info + 20, 0, 256);
    if (size >= 284) {
        memcpy(info + 276, &zero16, 2);
        memcpy(info + 278, &zero16, 2);
        memcpy(info + 280, &zero16, 2);
        info[282] = 1;
        info[283] = 0;
    }
    c->rax = 0;
    return 1;
}

int prey_platform_import(CPU *c, const char *dll, const char *name) {
    if (!dll || !name) return 0;
    if (!strcasecmp(dll, "bink2w64.dll")) {
        if (!strcmp(name, "BinkOpen")) { prey_bink_stub_open(c); c->rax = 0; return 1; }
        static int logged;
        if (!logged) { logged = 1; fprintf(stderr, "PREY_BINK stub %s\n", name); }
        if (!strcmp(name, "BinkUtilMalloc")) { c->rax = win64_alloc((size_t)c->rcx, 0); return 1; }
        if (!strcmp(name, "BinkUtilFree")) { win64_free(c->rcx); c->rax = 0; return 1; }
        c->rax = 0;
        return 1;
    }
    if (!strcasecmp(dll, "d3dcompiler_47.dll") && !strcmp(name, "D3DDisassemble")) {
        uint64_t out = win64_argument(c, 4);
        uint64_t zero = 0;
        if (out) memcpy(win64_pointer(out, 8, 1), &zero, 8);
        c->rax = UINT64_C(0x80004001);
        fprintf(stderr, "PREY_D3D_DISASSEMBLE stub\n");
        return 1;
    }
    if (!strcasecmp(dll, "ws2_32.dll")) return prey_ws2_import(c, dll, name);
    if (!strcasecmp(dll, "mswsock.dll")) {
        if (prey_ws2_import(c, dll, name)) return 1;
        c->rax = 0;
        return 1;
    }
    if (!strcasecmp(dll, "wininet.dll") || !strcasecmp(dll, "winhttp.dll") || !strcasecmp(dll, "version.dll")) {
        c->rax = 0;
        return 1;
    }
    if (!strcasecmp(dll, "iphlpapi.dll")) { c->rax = 232; return 1; }
    if (!strcasecmp(dll, "msacm32.dll")) { c->rax = 512; return 1; }
    if (!strcasecmp(dll, "avifil32.dll")) { c->rax = UINT64_C(0x80004001); return 1; }
    if (!strcasecmp(dll, "comctl32.dll") || !strcasecmp(dll, "imm32.dll")) { c->rax = 1; return 1; }
    /* XInput is handled in win64.c so GetState/GetCapabilities can reject a NULL
     * buffer or a bad user index. A blanket 1167 here hid that path. */
    if (!strcasecmp(dll, "ntdll.dll") && !strcmp(name, "RtlGetVersion")) return rtl_get_version(c);
    if (!strcasecmp(dll, "kernel32.dll") || !strcasecmp(dll, "kernelbase.dll")) {
        if (!strcmp(name, "InterlockedPopEntrySList") || !strcmp(name, "InterlockedPushEntrySList") ||
            !strcmp(name, "InterlockedFlushSList") || !strcmp(name, "InterlockedPushListSList") ||
            !strcmp(name, "QueryDepthSList"))
            return slist_op(c, name);
        if (prey_kernel_extra(c, name)) return 1;
    }
    if (!strcasecmp(dll, "vcruntime140.dll")) {
        if (!strcmp(name, "__vcrt_InitializeCriticalSectionEx"))
            return win64_threads_call(c, "InitializeCriticalSectionEx");
        if (!strcmp(name, "memchr")) {
            void *found = memchr((void *)(uintptr_t)c->rcx, (int)c->rdx, (size_t)c->r8);
            c->rax = (uint64_t)(uintptr_t)found;
            return 1;
        }
        if (!strcmp(name, "wcschr") || !strcmp(name, "wcsrchr")) {
            c->rax = utf16_find(c->rcx, (uint16_t)c->rdx, name[3] == 'r');
            return 1;
        }
        if (!strcmp(name, "wcsstr")) {
            c->rax = utf16_search(c->rcx, c->rdx);
            return 1;
        }
        if (!strcmp(name, "__std_type_info_destroy_list")) { c->rax = 0; return 1; }
        if (!strcmp(name, "__std_type_info_compare")) {
            const char *left;
            const char *right;
            if (c->rcx == c->rdx) { c->rax = 0; return 1; }
            left = (const char *)(uintptr_t)(c->rcx + 8);
            right = (const char *)(uintptr_t)(c->rdx + 8);
            if (*left) ++left;
            if (*right) ++right;
            c->rax = (uint64_t)(int64_t)strcmp(left, right);
            return 1;
        }
        if (!strcmp(name, "__std_exception_copy")) {
            unsigned char *from = (unsigned char *)(uintptr_t)c->rcx;
            unsigned char *to = (unsigned char *)(uintptr_t)c->rdx;
            uint64_t what = 0;
            memset(to, 0, 16);
            memcpy(&what, from, 8);
            if (!what || !from[8]) {
                memcpy(to, &what, 8);
            } else {
                const char *text = (const char *)(uintptr_t)what;
                size_t bytes = strlen(text) + 1;
                uint64_t copy = win64_alloc(bytes, 0);
                if (copy) {
                    memcpy((void *)(uintptr_t)copy, text, bytes);
                    memcpy(to, &copy, 8);
                    to[8] = 1;
                }
            }
            c->rax = 0;
            return 1;
        }
        if (!strcmp(name, "__std_exception_destroy")) {
            unsigned char *data = (unsigned char *)(uintptr_t)c->rcx;
            uint64_t what = 0;
            memcpy(&what, data, 8);
            if (data[8] && what) win64_free(what);
            memset(data, 0, 16);
            c->rax = 0;
            return 1;
        }
    }
    if (!strcasecmp(dll, "oleaut32.dll") && !strcmp(name, "#9")) {
        static int logged;
        if (c->rcx) memset(win64_pointer(c->rcx, 24, 1), 0, 24);
        c->rax = 0;
        if (!logged) { logged = 1; fprintf(stderr, "PREY_OLEAUT ordinal=9 variant_clear=1\n"); }
        return 1;
    }
    return 0;
}

#include <pthread.h>
static pthread_mutex_t diag_level_lock = PTHREAD_MUTEX_INITIALIZER;
static char diag_level_name[256];
void prey_diag_level_name(char* out, size_t cap) {
    pthread_mutex_lock(&diag_level_lock);
    snprintf(out, cap, "%s", diag_level_name);
    pthread_mutex_unlock(&diag_level_lock);
}
/* A mounted level.pak identifies the loaded map even when play crossed a door
 * without reading a save. Menu enumeration of save.meta is not a transition. */
void prey_diag_level_pak(const char* path) {
    const char prefix[] = "gamesdk/levels/";
    const char* tail = strrchr(path, '/');
    if (!tail || strcasecmp(tail,"/level.pak") || strncasecmp(path,prefix,sizeof(prefix)-1)) return;
    const char* start = path + sizeof(prefix)-1;
    if (tail <= start || (size_t)(tail-start) >= sizeof diag_level_name) return;
    pthread_mutex_lock(&diag_level_lock);
    snprintf(diag_level_name, sizeof diag_level_name, "%.*s", (int)(tail-start), start);
    pthread_mutex_unlock(&diag_level_lock);
}

void prey_note_opened_file(int fd, const char *relative) {
    char buf[8192];
    char level[256];
    ssize_t n;
    if (!relative) return;
    fprintf(stderr, "PREY_FILE %s\n", relative);
    if (!strstr(relative, "save.meta")) return;
    n = pread(fd, buf, sizeof buf - 1, 0);
    if (n < 0) return;
    buf[n] = 0;
    if (prey_save_meta_level(buf, (size_t)n, level, sizeof level)) fprintf(stderr, "PREY_LEVEL %s\n", level);
    else fprintf(stderr, "PREY_LEVEL_REJECTED\n");
}

void prey_note_file_bytes(const char *relative, const void *data, size_t bytes) {
    char level[256];
    static char last[256];
    if (!relative || !data || !bytes || !strstr(relative, "save.meta")) return;
    if (!strcmp(last, relative)) return;
    snprintf(last, sizeof last, "%s", relative);
    if (prey_save_meta_level((const char *)data, bytes, level, sizeof level)) fprintf(stderr, "PREY_LEVEL %s\n", level);
    else fprintf(stderr, "PREY_LEVEL_REJECTED\n");
}

/* CLOCK_MONOTONIC ns of the last present, for the stall watchdog of win64_threads.c. */
int64_t prey_last_present_ns;
/* app.c: tells GameActivity (and the launcher base) that the game drew its first frame. */
void prey_android_first_frame(void) __attribute__((weak));
void prey_android_note_present(void) __attribute__((weak)); /* app.c: FPS counter frame intervals */

/* The launcher's renderer failure policy (launcher/native/replacements/renderer_failure.h): the selected
 * renderer did not start, or its GPU device was lost.  The record for the launcher, then GameActivity's
 * Launch.rendererFailed (opens the launcher, which offers the next renderer, and ends the process); no
 * other driver or renderer is tried.  bootstrap.c (driver loading) and libprey_rdvk.so (host.renderer_failed)
 * report here, so the first presented frame below and the report share one state. */
void prey_android_renderer_failed(const char *reason, int device_lost) __attribute__((weak));
void prey_renderer_failure_init(void) { port_renderer_failure_init(); }
_Noreturn void prey_renderer_failed(const char *reason, int device_lost) {
    int written = port_renderer_failed(reason, device_lost);
    fprintf(stderr, "PREY_RENDERER_FAILURE kind=%s record=%d reason=%s\n", device_lost ? "lost" : "start", written, reason ? reason : "");
    fflush(stderr);
    if (prey_android_renderer_failed) prey_android_renderer_failed(reason, device_lost);
    _Exit(73);
}

void prey_present_ok(const VkPresentInfoKHR *info) {
    (void)info;
    prey_present_serial(0);
}

void prey_present_serial(uint64_t serial) {
    port_renderer_presented();
    if (prey_android_note_present) prey_android_note_present();
    if (prey_android_first_frame) {
        static atomic_int first;
        if (!atomic_exchange(&first, 1)) prey_android_first_frame();
    }
    int64_t ns = (int64_t)prey_pt_now();
    prey_pt_present((uint64_t)ns, serial);
    __atomic_store_n(&prey_last_present_ns, ns, __ATOMIC_RELAXED);
    {
        void prey_sched_present(int64_t now_ns);   /* prey_sched.c: ADPF report + PREY_SCHED line */
        prey_sched_present(ns);
    }

}

void frostpunk_render_log(const char *line) {
    if (line && line[0]) fprintf(stderr, "PREY_RENDER %s\n", line);
}

void frostpunk_render_present_result(int32_t result) {
    fprintf(stderr, "PREY_PRESENT_FAIL %d\n", (int)result);
}

static _Noreturn void version_stop(const char *why) {
    fprintf(stderr, "STOP RtlGetVersion %s\n", why);
    fflush(stderr);
    _Exit(73);
}

static uint32_t load32(const unsigned char *p) {
    uint32_t v; memcpy(&v, p, 4); return v;
}

void prey_version_self_test(void) {
    unsigned char info[288];
    uint64_t stack[8];
    uint32_t saved = win64_get_error();
    uint32_t size;
    CPU cpu;
    int ex, plain, reject, null_ok;
    win64_region_add((uintptr_t)info, sizeof info, 1);
    win64_region_add((uintptr_t)stack, sizeof stack, 1);
    memset(info, 0xa5, sizeof info);
    size = 284; memcpy(info, &size, 4);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)info;
    if (!win64_dispatch_import(&cpu, "ntdll.dll", "RtlGetVersion") || cpu.rsp != (uintptr_t)&stack[5]) version_stop("dispatch");
    ex = cpu.rax == 0 && load32(info + 4) == 10 && load32(info + 8) == 0 && load32(info + 12) == 19045
        && load32(info + 16) == 2 && info[20] == 0 && info[282] == 1 && info[284] == 0xa5;
    memset(info, 0xa5, sizeof info);
    size = 276; memcpy(info, &size, 4);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)info;
    if (!win64_dispatch_import(&cpu, "ntdll.dll", "RtlGetVersion")) version_stop("info dispatch");
    plain = cpu.rax == 0 && load32(info + 4) == 10 && load32(info + 16) == 2 && info[276] == 0xa5;
    memset(info, 0xa5, sizeof info);
    size = 148; memcpy(info, &size, 4);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)info;
    if (!win64_dispatch_import(&cpu, "ntdll.dll", "RtlGetVersion")) version_stop("reject dispatch");
    reject = cpu.rax == UINT64_C(0xC000000D) && info[4] == 0xa5;
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = 0;
    if (!win64_dispatch_import(&cpu, "ntdll.dll", "RtlGetVersion")) version_stop("null dispatch");
    null_ok = cpu.rax == UINT64_C(0xC000000D);
    win64_region_remove((uintptr_t)info);
    win64_region_remove((uintptr_t)stack);
    win64_set_error(saved);
    if (!ex || !plain || !reject || !null_ok) {
        fprintf(stderr, "RTLVERSION ex=%d info=%d reject=%d null=%d rax=0x%llx\n", ex, plain, reject, null_ok, (unsigned long long)cpu.rax);
        version_stop("value");
    }
    fputs("PREY_RTLVERSION_SELF_TEST ex=1 info=1 reject=1 null=1 passed\n", stderr);
}

void prey_wow64_self_test(void) {
    unsigned char buffer[8];
    uint64_t stack[8];
    uint32_t saved = win64_get_error();
    const char *names[] = {"GetSystemWow64DirectoryA", "GetSystemWow64DirectoryW"};
    int ok = 1;
    win64_region_add((uintptr_t)buffer, sizeof buffer, 1);
    win64_region_add((uintptr_t)stack, sizeof stack, 1);
    for (unsigned i = 0; i < 2; ++i) {
        CPU cpu;
        memset(buffer, 0x5a, sizeof buffer);
        memset(&cpu, 0, sizeof cpu);
        cpu.rsp = (uintptr_t)&stack[4];
        cpu.rcx = (uintptr_t)buffer;
        cpu.rdx = 0x104;
        win64_set_error(0);
        if (!win64_dispatch_import(&cpu, "kernel32.dll", names[i]) || cpu.rax || cpu.rsp != (uintptr_t)&stack[5]
            || win64_get_error() != 120 || buffer[0] != 0x5a) ok = 0;
    }
    win64_region_remove((uintptr_t)buffer);
    win64_region_remove((uintptr_t)stack);
    win64_set_error(saved);
    if (!ok) version_stop("wow64");
    fputs("PREY_WOW64_SELF_TEST ansi=1 wide=1 error=120 buffer=1 passed\n", stderr);
}

void prey_volume_self_test(void) {
    char root[4] = { 'C', ':', '\\', 0 };
    uint16_t wroot[4] = { 'C', ':', '\\', 0 };
    char name[8], fs[8];
    uint16_t wfs[8];
    uint32_t serial = 0xFFFFFFFFu, component = 0xFFFFFFFFu, flags = 0xFFFFFFFFu;
    uint64_t stack[16];
    uint32_t saved = win64_get_error();
    CPU cpu;
    int serial_ok, filled, short_name, empty, wide_ok;
    win64_region_add((uintptr_t)root, sizeof root, 1);
    win64_region_add((uintptr_t)wroot, sizeof wroot, 1);
    win64_region_add((uintptr_t)name, sizeof name, 1);
    win64_region_add((uintptr_t)fs, sizeof fs, 1);
    win64_region_add((uintptr_t)wfs, sizeof wfs, 1);
    win64_region_add((uintptr_t)&serial, sizeof serial, 1);
    win64_region_add((uintptr_t)&component, sizeof component, 1);
    win64_region_add((uintptr_t)&flags, sizeof flags, 1);
    win64_region_add((uintptr_t)stack, sizeof stack, 1);
    memset(stack, 0, sizeof stack);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)root;
    cpu.rdx = 0;
    cpu.r8 = 0;
    cpu.r9 = (uintptr_t)&serial;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetVolumeInformationA")
        || cpu.rsp != (uintptr_t)&stack[5]) version_stop("volume dispatch");
    serial_ok = cpu.rax == 1 && serial == 0x4A3C1E27u && win64_get_error() == 0;
    memset(name, 0xA5, sizeof name);
    memset(fs, 0xA5, sizeof fs);
    component = 0;
    flags = 0;
    memset(stack, 0, sizeof stack);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)root;
    cpu.rdx = (uintptr_t)name;
    cpu.r8 = 8;
    cpu.r9 = 0;
    stack[9] = (uintptr_t)&component;
    stack[10] = (uintptr_t)&flags;
    stack[11] = (uintptr_t)fs;
    stack[12] = 8;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetVolumeInformationA")) version_stop("volume fill");
    filled = cpu.rax == 1 && !strcmp(name, "PREY") && !strcmp(fs, "NTFS")
        && component == 255u && flags == 0x000700FFu;
    memset(name, 0xA5, sizeof name);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)root;
    cpu.rdx = (uintptr_t)name;
    cpu.r8 = 4;
    cpu.r9 = 0;
    stack[11] = 0;
    stack[12] = 0;
    win64_set_error(0);
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetVolumeInformationA")) version_stop("volume short");
    short_name = cpu.rax == 0 && win64_get_error() == 24 && name[0] == (char)0xA5;
    root[0] = 0;
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)root;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetVolumeInformationA")) version_stop("volume empty");
    empty = cpu.rax == 0 && win64_get_error() == 123;
    memset(wfs, 0xA5, sizeof wfs);
    memset(stack, 0, sizeof stack);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)wroot;
    stack[11] = (uintptr_t)wfs;
    stack[12] = 8;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetVolumeInformationW")) version_stop("volume wide");
    wide_ok = cpu.rax == 1 && wfs[0] == 'N' && wfs[1] == 'T' && wfs[2] == 'F' && wfs[3] == 'S' && wfs[4] == 0;
    win64_region_remove((uintptr_t)root);
    win64_region_remove((uintptr_t)wroot);
    win64_region_remove((uintptr_t)name);
    win64_region_remove((uintptr_t)fs);
    win64_region_remove((uintptr_t)wfs);
    win64_region_remove((uintptr_t)&serial);
    win64_region_remove((uintptr_t)&component);
    win64_region_remove((uintptr_t)&flags);
    win64_region_remove((uintptr_t)stack);
    win64_set_error(saved);
    if (!serial_ok || !filled || !short_name || !empty || !wide_ok) {
        fprintf(stderr, "STOP volume serial=%d fill=%d short=%d empty=%d wide=%d rax_serial=0x%x\n",
                serial_ok, filled, short_name, empty, wide_ok, serial);
        fflush(stderr);
        _Exit(73);
    }
    fputs("PREY_VOLUME_SELF_TEST serial=1 name=1 short=1 empty=1 wide=1 passed\n", stderr);
}

extern void dispatch(CPU *c, uint64_t target);

static void wsa_fail(const char *what, uint64_t rax) {
    fprintf(stderr, "STOP WSA %s rax=0x%llx error=%u\n", what, (unsigned long long)rax, win64_get_error());
    fflush(stderr);
    _Exit(73);
}

static void wsa_arm(CPU *cpu, uint64_t *stack, uint64_t rcx, uint64_t rdx, uint64_t r8, uint64_t r9) {
    memset(stack, 0, 20 * sizeof *stack);
    memset(cpu, 0, sizeof *cpu);
    cpu->rsp = (uintptr_t)&stack[4];
    cpu->rcx = rcx;
    cpu->rdx = rdx;
    cpu->r8 = r8;
    cpu->r9 = r9;
}

static void wsa_import(CPU *cpu, uint64_t *stack, const char *dll, const char *name, const char *what) {
    if (!win64_dispatch_import(cpu, dll, name) || cpu->rsp != (uintptr_t)&stack[5]) wsa_fail(what, cpu->rax);
}

static void wsa_sa(unsigned char sa[16], uint16_t port_net, uint32_t addr_net) {
    uint16_t family = 2;
    memset(sa, 0, 16);
    memcpy(sa, &family, 2);
    memcpy(sa + 2, &port_net, 2);
    memcpy(sa + 4, &addr_net, 4);
}

static uint16_t wsa_htons(CPU *cpu, uint64_t *stack, unsigned host) {
    wsa_arm(cpu, stack, host, 0, 0, 0);
    wsa_import(cpu, stack, "WS2_32.dll", "#9", "htons");
    return (uint16_t)cpu->rax;
}

static uint64_t wsa_socket(CPU *cpu, uint64_t *stack, uint64_t *live, int *live_n, int type, int proto) {
    uint64_t handle;
    wsa_arm(cpu, stack, 2, (uint64_t)type, (uint64_t)proto, 0);
    wsa_import(cpu, stack, "WS2_32.dll", "#23", "socket");
    handle = cpu->rax;
    if (handle == UINT64_MAX || *live_n >= 12) wsa_fail("socket", handle);
    live[(*live_n)++] = handle;
    return handle;
}

static void wsa_bind(CPU *cpu, uint64_t *stack, uint64_t handle, unsigned char sa[16]) {
    wsa_arm(cpu, stack, handle, (uintptr_t)sa, 16, 0);
    wsa_import(cpu, stack, "WS2_32.dll", "#2", "bind");
    if (cpu->rax) wsa_fail("bind", cpu->rax);
}

static void wsa_gqcs(CPU *cpu, uint64_t *stack, uint64_t port, uint32_t *bytes, uint64_t *key, uint64_t *ov) {
    *bytes = 9;
    *key = 1;
    *ov = 1;
    wsa_arm(cpu, stack, port, (uintptr_t)bytes, (uintptr_t)key, (uintptr_t)ov);
    wsa_import(cpu, stack, "KERNEL32.dll", "GetQueuedCompletionStatus", "GQCS");
}

typedef struct wsa_later {
    uint64_t stack[20];
    uint64_t sock, sa, payload;
    uint32_t len;
    int rc;
} wsa_later;

static void *wsa_send_later(void *arg) {
    wsa_later *s = arg;
    CPU cpu;
    usleep(200000);
    memset(s->stack, 0, sizeof s->stack);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&s->stack[4];
    cpu.rcx = s->sock;
    cpu.rdx = s->payload;
    cpu.r8 = s->len;
    cpu.r9 = 0;
    s->stack[9] = s->sa;
    s->stack[10] = 16;
    s->rc = win64_dispatch_import(&cpu, "WS2_32.dll", "#20") ? (int)cpu.rax : -1;
    return NULL;
}

void prey_wsa_self_test(void) {
    static const unsigned char connectex_guid[16] = {
        0xB9, 0x07, 0xA2, 0x25, 0xF3, 0xDD, 0x60, 0x46,
        0x8E, 0xE9, 0x76, 0xE5, 0x8C, 0x74, 0x06, 0x3E
    };
    struct {
        uint64_t stack[20];
        uint64_t live[12];
        unsigned char wsa[408];
        unsigned char sa_a[16], sa_b[16], sa_from[16], sa_name[16];
        unsigned char sa_l10[16], sa_l11[16], sa_l12[16], sa_peer[16], sa_gni[16];
        unsigned char guid[16], ax[128], host[32], serv[16], name[64], fds[16];
        unsigned char ov_rx[32], ov_tx[32], ov_ax[32], ov_cx[32];
        unsigned char wsabuf_rx[16], wsabuf_tx[16], wsabuf_tcp[16];
        char ip[16], prey[4], wake[4], iocp_bytes[4], tcp_byte, got;
        uint32_t one, nb, flags, sent, recvd, ax_bytes, gbytes;
        int32_t namelen, fromlen, plen, tv[2], local_len, remote_len;
        uint64_t fn, local_ptr, remote_ptr, gkey, gov, event, port;
        int live_n;
        wsa_later later;
    } *m;
    CPU cpu;
    uint32_t saved = win64_get_error();
    uint16_t version = 0, high = 0, p41000, p41001, p41010, p41011, p41012, fam = 0, got_port = 0;
    uint32_t loopback = 0, fdcount = 0;
    uint64_t a, b, fd0 = 0, l10, c10, accepted, l11, ax_sock, c11, l12, c12;
    pthread_t thread;
    m = calloc(1, sizeof *m);
    if (!m) wsa_fail("alloc", 0);
    win64_region_add((uintptr_t)m, sizeof *m, 1);
    memcpy(m->ip, "127.0.0.1", 10);
    memcpy(m->prey, "prey", 4);
    memcpy(m->wake, "wake", 4);
    memcpy(m->iocp_bytes, "iocp", 4);
    memset(m->wsa, 0xA5, sizeof m->wsa);
    wsa_arm(&cpu, m->stack, 0x202, (uintptr_t)m->wsa, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#115", "WSAStartup");
    memcpy(&version, m->wsa, 2);
    memcpy(&high, m->wsa + 2, 2);
    if (cpu.rax || version != 0x0202 || high != 0x0202 || m->wsa[4] == 0xA5 || m->wsa[261] == 0xA5 || m->wsa[400] != 0)
        wsa_fail("WSAStartup", cpu.rax);
    if (wsa_htons(&cpu, m->stack, 0x401) != 0x0104) wsa_fail("htons", cpu.rax);
    wsa_arm(&cpu, m->stack, 0x0104, 0, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#15", "ntohs");
    if (cpu.rax != 0x401) wsa_fail("ntohs", cpu.rax);
    wsa_arm(&cpu, m->stack, (uintptr_t)m->ip, 0, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#11", "inet_addr");
    if (cpu.rax != 0x0100007Fu) wsa_fail("inet_addr", cpu.rax);
    loopback = (uint32_t)cpu.rax;
    wsa_arm(&cpu, m->stack, loopback, 0, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#12", "inet_ntoa");
    if (!cpu.rax || strcmp((char *)(uintptr_t)cpu.rax, "127.0.0.1")) wsa_fail("inet_ntoa", cpu.rax);
    memset(m->name, 0xA5, sizeof m->name);
    wsa_arm(&cpu, m->stack, (uintptr_t)m->name, 64, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#57", "gethostname");
    if (cpu.rax || strcmp((char *)m->name, "localhost")) wsa_fail("gethostname", cpu.rax);
    wsa_arm(&cpu, m->stack, 1, 0, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#3", "bad close");
    if (cpu.rax != UINT64_MAX || win64_get_error() != 10038) wsa_fail("bad close", cpu.rax);
    wsa_arm(&cpu, m->stack, 0, 0, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#111", "WSAGetLastError");
    if (cpu.rax != 10038) wsa_fail("WSAGetLastError", cpu.rax);
    p41000 = wsa_htons(&cpu, m->stack, 41000);
    p41001 = wsa_htons(&cpu, m->stack, 41001);
    p41010 = wsa_htons(&cpu, m->stack, 41010);
    p41011 = wsa_htons(&cpu, m->stack, 41011);
    p41012 = wsa_htons(&cpu, m->stack, 41012);
    wsa_sa(m->sa_gni, p41000, loopback);
    memset(m->host, 0, sizeof m->host);
    memset(m->serv, 0, sizeof m->serv);
    wsa_arm(&cpu, m->stack, (uintptr_t)m->sa_gni, 16, (uintptr_t)m->host, 32);
    m->stack[9] = (uintptr_t)m->serv;
    m->stack[10] = 16;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "getnameinfo", "getnameinfo");
    if (cpu.rax || strcmp((char *)m->host, "localhost") || strcmp((char *)m->serv, "41000"))
        wsa_fail("getnameinfo", cpu.rax);
    a = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 2, 17);
    b = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 2, 17);
    m->one = 1;
    wsa_arm(&cpu, m->stack, a, 0xFFFF, 4, (uintptr_t)&m->one);
    m->stack[9] = 4;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#21", "setsockopt");
    if (cpu.rax) wsa_fail("setsockopt", cpu.rax);
    wsa_sa(m->sa_a, p41000, loopback);
    wsa_sa(m->sa_b, p41001, loopback);
    wsa_bind(&cpu, m->stack, a, m->sa_a);
    wsa_bind(&cpu, m->stack, b, m->sa_b);
    m->nb = 1;
    wsa_arm(&cpu, m->stack, a, 0x8004667Eu, (uintptr_t)&m->nb, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#10", "FIONBIO");
    if (cpu.rax) wsa_fail("FIONBIO", cpu.rax);
    wsa_arm(&cpu, m->stack, b, 0x8004667Eu, (uintptr_t)&m->nb, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#10", "FIONBIO B");
    if (cpu.rax) wsa_fail("FIONBIO B", cpu.rax);
    m->namelen = 16;
    memset(m->sa_name, 0, 16);
    wsa_arm(&cpu, m->stack, a, (uintptr_t)m->sa_name, (uintptr_t)&m->namelen, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#6", "getsockname");
    memcpy(&fam, m->sa_name, 2);
    memcpy(&got_port, m->sa_name + 2, 2);
    if (cpu.rax || fam != 2 || got_port != p41000 || m->namelen != 16) wsa_fail("getsockname", cpu.rax);
    wsa_arm(&cpu, m->stack, a, (uintptr_t)m->prey, 4, 0);
    m->stack[9] = (uintptr_t)m->sa_b;
    m->stack[10] = 16;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#20", "sendto");
    if (cpu.rax != 4) wsa_fail("sendto", cpu.rax);
    m->fromlen = 16;
    memset(m->sa_from, 0, 16);
    memset(m->host, 0, 8);
    wsa_arm(&cpu, m->stack, b, (uintptr_t)m->host, 8, 0);
    m->stack[9] = (uintptr_t)m->sa_from;
    m->stack[10] = (uintptr_t)&m->fromlen;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#17", "recvfrom");
    memcpy(&fam, m->sa_from, 2);
    memcpy(&got_port, m->sa_from + 2, 2);
    if (cpu.rax != 4 || memcmp(m->host, "prey", 4) || fam != 2 || got_port != p41000 || m->fromlen != 16)
        wsa_fail("recvfrom", cpu.rax);
    fdcount = 1;
    memcpy(m->fds, &fdcount, 4);
    memcpy(m->fds + 8, &b, 8);
    wsa_arm(&cpu, m->stack, b, (uintptr_t)m->fds, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#151", "WSAFDIsSet");
    if (!cpu.rax) wsa_fail("WSAFDIsSet", cpu.rax);
    wsa_arm(&cpu, m->stack, a, (uintptr_t)m->fds, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#151", "WSAFDIsSet miss");
    if (cpu.rax) wsa_fail("WSAFDIsSet miss", cpu.rax);
    fdcount = 1;
    memcpy(m->fds, &fdcount, 4);
    memcpy(m->fds + 8, &b, 8);
    m->tv[0] = 3;
    m->tv[1] = 0;
    m->later.sock = a;
    m->later.sa = (uintptr_t)m->sa_b;
    m->later.payload = (uintptr_t)m->wake;
    m->later.len = 4;
    m->later.rc = -1;
    if (pthread_create(&thread, NULL, wsa_send_later, &m->later)) wsa_fail("select thread", 0);
    wsa_arm(&cpu, m->stack, 0, (uintptr_t)m->fds, 0, 0);
    m->stack[9] = (uintptr_t)m->tv;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#18", "select");
    memcpy(&fdcount, m->fds, 4);
    memcpy(&fd0, m->fds + 8, 8);
    if (pthread_join(thread, NULL) || m->later.rc != 4 || cpu.rax != 1 || fdcount != 1 || fd0 != b)
        wsa_fail("select", cpu.rax);
    m->fromlen = 16;
    wsa_arm(&cpu, m->stack, b, (uintptr_t)m->host, 8, 0);
    m->stack[9] = (uintptr_t)m->sa_from;
    m->stack[10] = (uintptr_t)&m->fromlen;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#17", "select recv");
    if (cpu.rax != 4 || memcmp(m->host, "wake", 4)) wsa_fail("select recv", cpu.rax);
    wsa_arm(&cpu, m->stack, UINT64_MAX, 0, 0, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "CreateIoCompletionPort", "IOCP");
    m->port = cpu.rax;
    if (!m->port || win64_get_error()) wsa_fail("IOCP", cpu.rax);
    wsa_arm(&cpu, m->stack, 0, 0, 0, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "CreateEventA", "event");
    m->event = cpu.rax;
    if (!m->event) wsa_fail("event", cpu.rax);
    wsa_arm(&cpu, m->stack, a, m->port, 0xA1, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "CreateIoCompletionPort", "associate A");
    if (cpu.rax != m->port) wsa_fail("associate A", cpu.rax);
    wsa_arm(&cpu, m->stack, b, m->port, 0xB1, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "CreateIoCompletionPort", "associate B");
    if (cpu.rax != m->port) wsa_fail("associate B", cpu.rax);
    {
        uint32_t blen = 4;
        uint64_t bptr = (uintptr_t)m->host;
        memcpy(m->wsabuf_rx, &blen, 4);
        memcpy(m->wsabuf_rx + 8, &bptr, 8);
    }
    memset(m->host, 0, 8);
    memset(m->ov_rx, 0, 32);
    memcpy(m->ov_rx + 0x18, &m->event, 8);
    m->flags = 0;
    m->recvd = 0;
    m->fromlen = 16;
    wsa_arm(&cpu, m->stack, b, (uintptr_t)m->wsabuf_rx, 1, (uintptr_t)&m->recvd);
    m->stack[9] = (uintptr_t)&m->flags;
    m->stack[10] = (uintptr_t)m->sa_from;
    m->stack[11] = (uintptr_t)&m->fromlen;
    m->stack[12] = (uintptr_t)m->ov_rx;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "WSARecvFrom", "WSARecvFrom");
    if (cpu.rax != UINT64_MAX || win64_get_error() != 997) wsa_fail("WSARecvFrom", cpu.rax);
    wsa_arm(&cpu, m->stack, 0, 0, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#111", "pending error");
    if (cpu.rax != 997) wsa_fail("pending error", cpu.rax);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax || win64_get_error() != 258) wsa_fail("recv before send", cpu.rax);
    {
        uint32_t blen = 4;
        uint64_t bptr = (uintptr_t)m->iocp_bytes;
        memcpy(m->wsabuf_tx, &blen, 4);
        memcpy(m->wsabuf_tx + 8, &bptr, 8);
    }
    memset(m->ov_tx, 0, 32);
    m->sent = 0;
    wsa_arm(&cpu, m->stack, a, (uintptr_t)m->wsabuf_tx, 1, (uintptr_t)&m->sent);
    m->stack[10] = (uintptr_t)m->sa_b;
    m->stack[11] = 16;
    m->stack[12] = (uintptr_t)m->ov_tx;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "WSASendTo", "WSASendTo");
    if (cpu.rax != UINT64_MAX || win64_get_error() != 997) wsa_fail("WSASendTo", cpu.rax);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax != 1 || m->gbytes != 4 || m->gkey != 0xB1 || m->gov != (uintptr_t)m->ov_rx)
        wsa_fail("recv completion", m->gkey);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax != 1 || m->gbytes != 4 || m->gkey != 0xA1 || m->gov != (uintptr_t)m->ov_tx)
        wsa_fail("send completion", m->gkey);
    memcpy(&fam, m->sa_from, 2);
    memcpy(&got_port, m->sa_from + 2, 2);
    if (memcmp(m->host, "iocp", 4) || fam != 2 || got_port != p41000) wsa_fail("iocp bytes", fam);
    wsa_arm(&cpu, m->stack, m->event, 0, 0, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "WaitForSingleObject", "event wait");
    if (cpu.rax) wsa_fail("event wait", cpu.rax);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax || win64_get_error() != 258) wsa_fail("extra udp", cpu.rax);
    l10 = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 1, 0);
    c10 = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 1, 0);
    wsa_sa(m->sa_l10, p41010, loopback);
    wsa_bind(&cpu, m->stack, l10, m->sa_l10);
    wsa_arm(&cpu, m->stack, l10, 1, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#13", "listen");
    if (cpu.rax) wsa_fail("listen", cpu.rax);
    memcpy(m->guid, connectex_guid, 16);
    m->fn = 0;
    m->gbytes = 0;
    wsa_arm(&cpu, m->stack, c10, 0xC8000006u, (uintptr_t)m->guid, 16);
    m->stack[9] = (uintptr_t)&m->fn;
    m->stack[10] = 8;
    m->stack[11] = (uintptr_t)&m->gbytes;
    wsa_import(&cpu, m->stack, "WS2_32.dll", "WSAIoctl", "WSAIoctl");
    if (cpu.rax || m->fn != PREY_CONNECTEX_SENTINEL || m->gbytes != 8) wsa_fail("WSAIoctl", cpu.rax);
    wsa_arm(&cpu, m->stack, c10, (uintptr_t)m->sa_l10, 16, 0);
    dispatch(&cpu, PREY_CONNECTEX_SENTINEL);
    if (cpu.rsp != (uintptr_t)&m->stack[5] || cpu.rax != 1 || win64_get_error()) wsa_fail("ConnectEx", cpu.rax);
    m->plen = 16;
    memset(m->sa_peer, 0, 16);
    wsa_arm(&cpu, m->stack, l10, (uintptr_t)m->sa_peer, (uintptr_t)&m->plen, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#1", "accept");
    accepted = cpu.rax;
    memcpy(&fam, m->sa_peer, 2);
    if (accepted == UINT64_MAX || m->live_n >= 12 || fam != 2) wsa_fail("accept", accepted);
    m->live[m->live_n++] = accepted;
    m->tcp_byte = 'Z';
    wsa_arm(&cpu, m->stack, accepted, (uintptr_t)&m->tcp_byte, 1, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#19", "send");
    if (cpu.rax != 1) wsa_fail("send", cpu.rax);
    m->got = 0;
    wsa_arm(&cpu, m->stack, c10, (uintptr_t)&m->got, 1, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#16", "recv");
    if (cpu.rax != 1 || m->got != 'Z') wsa_fail("recv", cpu.rax);
    m->tcp_byte = 'Q';
    wsa_arm(&cpu, m->stack, accepted, (uintptr_t)&m->tcp_byte, 1, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#19", "send Q");
    if (cpu.rax != 1) wsa_fail("send Q", cpu.rax);
    {
        uint32_t blen = 1;
        uint64_t bptr = (uintptr_t)&m->got;
        m->got = 0;
        m->recvd = 0;
        m->flags = 0;
        memcpy(m->wsabuf_tcp, &blen, 4);
        memcpy(m->wsabuf_tcp + 8, &bptr, 8);
        wsa_arm(&cpu, m->stack, c10, (uintptr_t)m->wsabuf_tcp, 1, (uintptr_t)&m->recvd);
        m->stack[9] = (uintptr_t)&m->flags;
        wsa_import(&cpu, m->stack, "WS2_32.dll", "WSARecv", "WSARecv");
        if (cpu.rax || m->recvd != 1 || m->got != 'Q') wsa_fail("WSARecv", cpu.rax);
    }
    l11 = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 1, 0);
    ax_sock = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 1, 0);
    c11 = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 1, 0);
    wsa_sa(m->sa_l11, p41011, loopback);
    wsa_bind(&cpu, m->stack, l11, m->sa_l11);
    wsa_arm(&cpu, m->stack, l11, 1, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#13", "listen 41011");
    if (cpu.rax) wsa_fail("listen 41011", cpu.rax);
    wsa_arm(&cpu, m->stack, l11, m->port, 0xC1, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "CreateIoCompletionPort", "associate listen");
    if (cpu.rax != m->port) wsa_fail("associate listen", cpu.rax);
    memset(m->ov_ax, 0, 32);
    m->ax_bytes = 0xA5A5A5A5u;
    wsa_arm(&cpu, m->stack, l11, ax_sock, (uintptr_t)m->ax, 0);
    m->stack[9] = 32;
    m->stack[10] = 32;
    m->stack[11] = (uintptr_t)&m->ax_bytes;
    m->stack[12] = (uintptr_t)m->ov_ax;
    wsa_import(&cpu, m->stack, "MSWSOCK.dll", "AcceptEx", "AcceptEx");
    if (cpu.rax || win64_get_error() != 997) wsa_fail("AcceptEx", cpu.rax);
    wsa_arm(&cpu, m->stack, 0, 0, 0, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "GetLastError", "AcceptEx error");
    if (cpu.rax != 997) wsa_fail("AcceptEx error", cpu.rax);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax || win64_get_error() != 258) wsa_fail("AcceptEx early", cpu.rax);
    wsa_arm(&cpu, m->stack, c11, (uintptr_t)m->sa_l11, 16, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#4", "connect");
    if (cpu.rax) wsa_fail("connect", cpu.rax);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax != 1 || m->gkey != 0xC1 || m->gov != (uintptr_t)m->ov_ax) wsa_fail("AcceptEx completion", m->gkey);
    m->local_ptr = 0;
    m->remote_ptr = 0;
    m->local_len = 0;
    m->remote_len = 0;
    wsa_arm(&cpu, m->stack, (uintptr_t)m->ax, 0, 32, 32);
    m->stack[9] = (uintptr_t)&m->local_ptr;
    m->stack[10] = (uintptr_t)&m->local_len;
    m->stack[11] = (uintptr_t)&m->remote_ptr;
    m->stack[12] = (uintptr_t)&m->remote_len;
    wsa_import(&cpu, m->stack, "MSWSOCK.dll", "GetAcceptExSockaddrs", "sockaddrs");
    memcpy(&fam, (void *)(uintptr_t)m->local_ptr, 2);
    memcpy(&got_port, (void *)(uintptr_t)m->local_ptr + 2, 2);
    if (m->local_len != 16 || m->remote_len != 16 || fam != 2 || got_port != p41011) wsa_fail("sockaddrs", fam);
    memcpy(&fam, (void *)(uintptr_t)m->remote_ptr, 2);
    if (fam != 2) wsa_fail("remote family", fam);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax || win64_get_error() != 258) wsa_fail("extra accept", cpu.rax);
    l12 = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 1, 0);
    c12 = wsa_socket(&cpu, m->stack, m->live, &m->live_n, 1, 0);
    wsa_sa(m->sa_l12, p41012, loopback);
    wsa_bind(&cpu, m->stack, l12, m->sa_l12);
    wsa_arm(&cpu, m->stack, l12, 1, 0, 0);
    wsa_import(&cpu, m->stack, "WS2_32.dll", "#13", "listen 41012");
    if (cpu.rax) wsa_fail("listen 41012", cpu.rax);
    wsa_arm(&cpu, m->stack, c12, m->port, 0xD1, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "CreateIoCompletionPort", "associate client");
    if (cpu.rax != m->port) wsa_fail("associate client", cpu.rax);
    memset(m->ov_cx, 0, 32);
    wsa_arm(&cpu, m->stack, c12, (uintptr_t)m->sa_l12, 16, 0);
    m->stack[11] = (uintptr_t)m->ov_cx;
    dispatch(&cpu, PREY_CONNECTEX_SENTINEL);
    if (cpu.rsp != (uintptr_t)&m->stack[5] || cpu.rax || win64_get_error() != 997) wsa_fail("ConnectEx pending", cpu.rax);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax != 1 || m->gkey != 0xD1 || m->gov != (uintptr_t)m->ov_cx) wsa_fail("ConnectEx completion", m->gkey);
    wsa_gqcs(&cpu, m->stack, m->port, &m->gbytes, &m->gkey, &m->gov);
    if (cpu.rax || win64_get_error() != 258) wsa_fail("extra connect", cpu.rax);
    for (int i = 0; i < m->live_n; ++i) {
        wsa_arm(&cpu, m->stack, m->live[i], 0, 0, 0);
        wsa_import(&cpu, m->stack, "WS2_32.dll", "#3", "closesocket");
        if (cpu.rax) wsa_fail("closesocket", cpu.rax);
    }
    wsa_arm(&cpu, m->stack, m->event, 0, 0, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "CloseHandle", "close event");
    if (cpu.rax != 1) wsa_fail("close event", cpu.rax);
    wsa_arm(&cpu, m->stack, m->port, 0, 0, 0);
    wsa_import(&cpu, m->stack, "KERNEL32.dll", "CloseHandle", "close iocp");
    if (cpu.rax != 1) wsa_fail("close iocp", cpu.rax);
    win64_region_remove((uintptr_t)m);
    free(m);
    win64_set_error(saved);
    fputs("PREY_WSA_SELF_TEST version=0x0202 high=0x0202 udp=1 iocp=1 connectex=1 acceptex=1 select=1 passed\n", stderr);
}

void prey_locale_self_test(void) {
    unsigned char buffer[64];
    uint16_t wide[16];
    uint16_t sysdir[24];
    uint64_t stack[8];
    uint32_t saved = win64_get_error();
    CPU cpu;
    int language, query, short_buf, unknown, directory, small, wide_dir, sys_query, sys_write, sys_small;
    win64_region_add((uintptr_t)buffer, sizeof buffer, 1);
    win64_region_add((uintptr_t)wide, sizeof wide, 1);
    win64_region_add((uintptr_t)sysdir, sizeof sysdir, 1);
    win64_region_add((uintptr_t)stack, sizeof stack, 1);
    memset(buffer, 0xa5, sizeof buffer);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = 0x800;
    cpu.rdx = 0x1001;
    cpu.r8 = (uintptr_t)buffer;
    cpu.r9 = 64;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetLocaleInfoA") || cpu.rsp != (uintptr_t)&stack[5]) version_stop("locale dispatch");
    language = cpu.rax == 8 && !strcmp((char *)buffer, "English") && win64_get_error() == 0;
    memset(buffer, 0xa5, sizeof buffer);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = 0x800;
    cpu.rdx = 0x1001;
    cpu.r8 = (uintptr_t)buffer;
    cpu.r9 = 0;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetLocaleInfoA")) version_stop("locale query");
    query = cpu.rax == 8 && buffer[0] == 0xa5;
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = 0x800;
    cpu.rdx = 0x1001;
    cpu.r8 = (uintptr_t)buffer;
    cpu.r9 = 4;
    win64_set_error(0);
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetLocaleInfoA")) version_stop("locale short");
    short_buf = cpu.rax == 0 && win64_get_error() == 122 && buffer[0] == 0xa5;
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = 0x800;
    cpu.rdx = 0xFFFF;
    cpu.r8 = (uintptr_t)buffer;
    cpu.r9 = 64;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetLocaleInfoA")) version_stop("locale unknown");
    unknown = cpu.rax == 0 && win64_get_error() == 87;
    memset(buffer, 0xa5, sizeof buffer);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)buffer;
    cpu.rdx = 260;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetWindowsDirectoryA")) version_stop("windows dispatch");
    directory = cpu.rax == 10 && !strcmp((char *)buffer, "C:\\Windows");
    memset(buffer, 0xa5, sizeof buffer);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)buffer;
    cpu.rdx = 10;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetWindowsDirectoryA")) version_stop("windows small");
    small = cpu.rax == 11 && buffer[0] == 0xa5;
    memset(wide, 0xa5, sizeof wide);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)wide;
    cpu.rdx = 16;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetWindowsDirectoryW")) version_stop("windows wide");
    wide_dir = cpu.rax == 10 && wide[0] == 'C' && wide[1] == ':' && wide[2] == '\\' && wide[10] == 0;
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = 0;
    cpu.rdx = 0;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetSystemDirectoryW")) version_stop("system query");
    sys_query = cpu.rax == 20;
    memset(sysdir, 0xa5, sizeof sysdir);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)sysdir;
    cpu.rdx = 20;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetSystemDirectoryW")) version_stop("system write");
    sys_write = cpu.rax == 19 && sysdir[0] == 'C' && sysdir[11] == 'S' && sysdir[18] == '2' && sysdir[19] == 0;
    memset(sysdir, 0xa5, sizeof sysdir);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)sysdir;
    cpu.rdx = 19;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetSystemDirectoryW")) version_stop("system small");
    sys_small = cpu.rax == 20 && sysdir[0] == 0xa5a5;
    memset(wide, 0xa5, sizeof wide);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = 0;
    cpu.rdx = 0x55;
    win64_set_error(0);
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetUserDefaultLocaleName") || cpu.rsp != (uintptr_t)&stack[5])
        version_stop("locale name null");
    int name_null = cpu.rax == 0 && win64_get_error() == 87;
    memset(wide, 0xa5, sizeof wide);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)wide;
    cpu.rdx = (uint32_t)-1;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetUserDefaultLocaleName")) version_stop("locale name negative");
    int name_negative = cpu.rax == 0 && win64_get_error() == 87 && wide[0] == 0xa5a5;
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)wide;
    cpu.rdx = 0;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetUserDefaultLocaleName")) version_stop("locale name query");
    int name_query = cpu.rax == 6 && wide[0] == 0xa5a5;
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)wide;
    cpu.rdx = 5;
    win64_set_error(0);
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetUserDefaultLocaleName")) version_stop("locale name short");
    int name_short = cpu.rax == 0 && win64_get_error() == 122 && wide[0] == 0xa5a5;
    memset(wide, 0xa5, sizeof wide);
    memset(&cpu, 0, sizeof cpu);
    cpu.rsp = (uintptr_t)&stack[4];
    cpu.rcx = (uintptr_t)wide;
    cpu.rdx = 0x55;
    if (!win64_dispatch_import(&cpu, "KERNEL32.dll", "GetUserDefaultLocaleName") || cpu.rsp != (uintptr_t)&stack[5])
        version_stop("locale name write");
    int name_write = cpu.rax == 6 && win64_get_error() == 0 && wide[0] == 'e' && wide[1] == 'n' && wide[2] == '-'
        && wide[3] == 'U' && wide[4] == 'S' && wide[5] == 0 && wide[6] == 0xa5a5;
    win64_region_remove((uintptr_t)buffer);
    win64_region_remove((uintptr_t)wide);
    win64_region_remove((uintptr_t)sysdir);
    win64_region_remove((uintptr_t)stack);
    win64_set_error(saved);
    if (!language || !query || !short_buf || !unknown || !directory || !small || !wide_dir || !sys_query || !sys_write || !sys_small) {
        fprintf(stderr, "LOCALE language=%d query=%d short=%d unknown=%d dir=%d small=%d wide=%d sys=%d/%d/%d rax=0x%llx\n",
                language, query, short_buf, unknown, directory, small, wide_dir, sys_query, sys_write, sys_small, (unsigned long long)cpu.rax);
        version_stop("locale value");
    }
    if (!name_null || !name_negative || !name_query || !name_short || !name_write) {
        fprintf(stderr, "LOCALE_NAME null=%d negative=%d query=%d short=%d write=%d rax=0x%llx\n",
                name_null, name_negative, name_query, name_short, name_write, (unsigned long long)cpu.rax);
        version_stop("locale name");
    }
    fputs("PREY_LOCALE_SELF_TEST language=1 query=1 short=1 unknown=1 windows=1 small=1 wide=1 system=1 passed\n", stderr);
    fputs("PREY_LOCALE_NAME_SELF_TEST null=1 negative=1 query=1 short=1 write=1 passed\n", stderr);
}
