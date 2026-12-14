#include "prey_edition.h"
#include "bridge.h"
#include "prey_dlc.h"
#include "win64.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "prey_screenshot.h"
#include "offline_interfaces.inc"
/* Offline Steam. CSystem::Init treats SteamAPI_Init failure as fatal
 * ("[STEAM] SteamApi_Init failed") and never creates the window, so Init
 * reports success. CreateInterface stays NULL. ContextInit still returns the
 * caller's context object: a NULL result is dereferenced at +8.
 * The SteamController device reads ISteamController* at context+0x68 and
 * calls slot 0. That slot returns 0, so the device init fails and CryInput
 * keeps the XInput pads. A success return would skip those pads. The real
 * filler at 0x180096500 is not in the lift and must not be called.
 * ISteamApps* lives at context+0x30 (STEAMAPPS_INTERFACE_VERSION008).
 * 0x180096460 walks the dlc.sxml list and calls slot 7, BIsDlcInstalled(appId).
 * With a NULL apps pointer that walk never runs, so owned DLC stays locked.
 * Owned inside the base game when the port setting is on (the default):
 * Pre-Order Bonus (550030) and the Cosmonaut Shotgun Pack (601820).
 * PORT_OPTION_PREORDER=0 reports both unowned. Mooncrash (865670) stays
 * unowned; the launcher will start that campaign on its own later. Other
 * app ids stay unowned.
 * GetCurrentGameLanguage (slot 4) is reached only after platform+0x5e8, which
 * the platform object leaves at 0, so the campaign language is not replaced. */
#define STEAM_CTRL_BASE UINT64_C(0xE5E90000)
#define STEAM_CTRL_SLOTS 48u
/* 0xE5EA0000 belongs to D3D11 shader reflection, which dispatches first. */
#define STEAM_APPS_BASE UINT64_C(0xE5E90200)
#define STEAM_APPS_SLOTS 32u
#define CONTEXT_RECORD (prey_edition()->addresses.steam_context)
#define CONTEXT_CALLBACK (prey_edition()->addresses.steam_context_filler)
/* SteamApps008: slot 4 language, slot 6 BIsSubscribedApp, slot 7 BIsDlcInstalled, slot 19 BIsAppInstalled. */
#define STEAM_APPS_LANGUAGE 4u
#define STEAM_APPS_SUBSCRIBED_APP 6u
#define STEAM_APPS_DLC_INSTALLED 7u
#define STEAM_APPS_APP_INSTALLED 19u
static void steam_stop(const char *why) { fprintf(stderr, "STOP steam context %s\n", why); exit(73); }
static uint64_t stub_vtable[STEAM_CTRL_SLOTS];
static uint64_t stub_object;
static uint64_t apps_vtable[STEAM_APPS_SLOTS];
static uint64_t apps_object;
static char apps_language[32] = "english";

void prey_steam_set_language(const char *language) {
    snprintf(apps_language, sizeof apps_language, "%s", language);
}
static pthread_once_t stub_once = PTHREAD_ONCE_INIT;
static int dlc_owned(uint32_t app) {
    if (app == 865670u) return !prey_edition_is_base();
    int preorder = app == 550030u || app == 601820u;
    int owned = preorder && prey_dlc_preorder_owned();
    if (preorder && !prey_dlc_preorder_forced()) {
        static uint32_t seen[2];
        static unsigned n;
        unsigned i;
        for (i = 0; i < n; ++i) if (seen[i] == app) break;
        if (i == n && n < 2) {
            seen[n++] = app;
            fprintf(stderr, "PREY_DLC preorder=%d appid=%u\n", owned, app);
        }
    }
    return owned;
}
static void stub_init(void) {
    offline_init();
    for (unsigned i = 0; i < STEAM_CTRL_SLOTS; ++i) stub_vtable[i] = STEAM_CTRL_BASE + (uint64_t)i * 8;
    stub_object = (uintptr_t)stub_vtable;
    win64_region_add((uintptr_t)stub_vtable, sizeof stub_vtable, 0);
    win64_region_add((uintptr_t)&stub_object, sizeof stub_object, 0);
    for (unsigned i = 0; i < STEAM_APPS_SLOTS; ++i) apps_vtable[i] = STEAM_APPS_BASE + (uint64_t)i * 8;
    apps_object = (uintptr_t)apps_vtable;
    win64_region_add((uintptr_t)apps_vtable, sizeof apps_vtable, 0);
    win64_region_add((uintptr_t)&apps_object, sizeof apps_object, 0);
    win64_region_add((uintptr_t)apps_language, sizeof apps_language, 0);
}
static uint64_t steam_controller_stub(void) {
    if (pthread_once(&stub_once, stub_init)) steam_stop("stub init");
    return (uintptr_t)&stub_object;
}
static uint64_t steam_apps_stub(void) {
    if (pthread_once(&stub_once, stub_init)) steam_stop("stub init");
    return (uintptr_t)&apps_object;
}
static int record_in_image(uint64_t record) {
    uint64_t image = win64_process_image();
    size_t span = win64_process_image_bytes();
    return image && span >= 0x80 && record >= image && record <= image + span - 0x80;
}
int win64_steam_configure(void *native_dso) { (void)native_dso; return 1; }
int win64_steam_dispatch(CPU *cpu, uint64_t target) {
    if (offline_dispatch(cpu, target)) return 1;
    if (target >= STEAM_APPS_BASE && target - STEAM_APPS_BASE < (uint64_t)STEAM_APPS_SLOTS * 8) {
        if (target & 7) steam_stop("unaligned apps slot");
        unsigned slot = (unsigned)((target - STEAM_APPS_BASE) / 8);
        if (slot == STEAM_APPS_LANGUAGE || slot == STEAM_APPS_LANGUAGE + 1) {
            cpu->rax = (uintptr_t)apps_language;
        } else if (slot == STEAM_APPS_SUBSCRIBED_APP || slot == STEAM_APPS_DLC_INSTALLED || slot == STEAM_APPS_APP_INSTALLED) {
            uint32_t app = (uint32_t)cpu->rdx;
            int owned = dlc_owned(app);
            cpu->rax = owned ? 1 : 0;
            static uint32_t logged[8];
            static unsigned nlogged;
            unsigned seen = 0;
            for (unsigned i = 0; i < nlogged; ++i) if (logged[i] == app) seen = 1;
            if (!prey_dlc_preorder_forced() && !seen && nlogged < 8) {
                logged[nlogged++] = app;
                fprintf(stderr, "PREY_STEAM_DLC app=%u owned=%d\n", app, owned);
            }
        } else {
            cpu->rax = 0;
            static int logged;
            if (logged < 8) {
                fprintf(stderr, "PREY_STEAM_APPS slot=%u rax=0\n", slot);
                ++logged;
            }
        }
        return 1;
    }
    if (target < STEAM_CTRL_BASE || target - STEAM_CTRL_BASE >= (uint64_t)STEAM_CTRL_SLOTS * 8) return 0;
    if (target & 7) steam_stop("unaligned controller slot");
    cpu->rax = 0;
    static int logged;
    if (logged < 8) {
        fprintf(stderr, "PREY_STEAM_CONTROLLER slot=%u rax=0\n", (unsigned)((target - STEAM_CTRL_BASE) / 8));
        ++logged;
    }
    return 1;
}
int win64_steam_import(CPU *cpu, const char *dll, const char *name) {
    if (!dll || strcasecmp(dll, "steam_api64.dll")) return 0;
    {
        /* SteamInternal_ContextInit runs on every Steam interface access (thousands per session):
           log it a few times only; other imports keep a bounded log. */
        static int logged_ctx, logged_other;
        int is_ctx = !strcmp(name, "SteamInternal_ContextInit");
        int *count = is_ctx ? &logged_ctx : &logged_other;
        if (*count < (is_ctx ? 4 : 256)) {
            fprintf(stderr, "STEAM %s\n", name);
            ++*count;
        }
    }
    if (!strcmp(name, "SteamAPI_Init")) { cpu->rax = 1; return 1; }
    if (offline_import(cpu, name)) return 1;
    if (!strcmp(name, "SteamAPI_RunCallbacks") || !strcmp(name, "SteamAPI_RegisterCallback") ||
        !strcmp(name, "SteamAPI_UnregisterCallback") || !strcmp(name, "SteamAPI_Shutdown")) {
        cpu->rax = 0; return 1;
    }
    if (!strcmp(name, "SteamAPI_GetHSteamUser") || !strcmp(name, "SteamAPI_GetHSteamPipe")) { cpu->rax = 0; return 1; }
    if (!strcmp(name, "SteamInternal_CreateInterface")) {
        static int logged;
        if (logged < 16) {
            char text[96];
            unsigned n = 0;
            if (cpu->rcx) {
                for (; n + 1 < sizeof text; ++n) {
                    unsigned char ch = *(const unsigned char *)(uintptr_t)(cpu->rcx + n);
                    if (!ch) break;
                    if (ch < 32 || ch > 126) { n = 0; break; }
                    text[n] = (char)ch;
                }
            }
            text[n] = 0;
            fprintf(stderr, "STEAM_INTERFACE %s\n", n ? text : "(unnamed)");
            ++logged;
        }
        cpu->rax = 0;
        return 1;
    }
    if (!strcmp(name, "SteamInternal_ContextInit")) {
        uint64_t record = cpu->rcx;
        if (!record) { cpu->rax = 0; return 1; }
        win64_pointer(record, 24, 0);
        /* Only the mapped game image gets the controller stub. A host
         * self-test buffer stays untouched, including bytes 16 and 24. */
        if (record_in_image(record)) {
            if (pthread_once(&stub_once, stub_init)) steam_stop("stub init");
            offline_context(record + 16);
            uint64_t slot_addr = record + 16 + 0x68, existing = 0;
            memcpy(&existing, win64_pointer(slot_addr, 8, 0), 8);
            if (!existing) {
                uint64_t stub = steam_controller_stub();
                memcpy(win64_pointer(slot_addr, 8, 1), &stub, 8);
                static int logged;
                if (logged < 2) {
                    fprintf(stderr, "PREY_STEAM_CONTROLLER install record=0x%llx stub=0x%llx\n",
                        (unsigned long long)record, (unsigned long long)stub);
                    ++logged;
                }
            }
            slot_addr = record + 16 + 0x30;
            existing = 0;
            memcpy(&existing, win64_pointer(slot_addr, 8, 0), 8);
            if (!existing) {
                uint64_t stub = steam_apps_stub();
                memcpy(win64_pointer(slot_addr, 8, 1), &stub, 8);
                static int logged;
                if (logged < 2) {
                    fprintf(stderr, "PREY_STEAM_APPS install record=0x%llx stub=0x%llx\n",
                        (unsigned long long)record, (unsigned long long)stub);
                    ++logged;
                }
            }
        }
        cpu->rax = record + 16;
        static int logged;
        if (logged < 8) { fprintf(stderr, "STEAM_CONTEXT record=0x%llx result=0x%llx\n",
            (unsigned long long)record, (unsigned long long)cpu->rax); ++logged; }
        return 1;
    }
    return 0;
}
void win64_steam_self_test(void) {
    unsigned char raw[32];
    memset(raw, 0xa5, sizeof raw);
    uint64_t record = (uintptr_t)raw;
    win64_region_add(record, sizeof raw, 1);
    CPU cpu; memset(&cpu, 0, sizeof cpu); cpu.rcx = record;
    if (!win64_steam_import(&cpu, "steam_api64.dll", "SteamInternal_ContextInit") || cpu.rax != record + 16)
        steam_stop("result");
    if (raw[16] != 0xa5 || raw[24] != 0xa5) steam_stop("context overwritten");
    memset(&cpu, 0, sizeof cpu);
    if (!win64_steam_import(&cpu, "steam_api64.dll", "SteamInternal_ContextInit") || cpu.rax)
        steam_stop("null record");
    memset(&cpu, 0, sizeof cpu); cpu.rcx = record;
    if (!win64_steam_import(&cpu, "steam_api64.dll", "SteamInternal_CreateInterface") || cpu.rax)
        steam_stop("create interface");
    memset(&cpu, 0, sizeof cpu);
    if (!win64_steam_import(&cpu, "steam_api64.dll", "SteamAPI_Init") || cpu.rax != 1)
        steam_stop("init");
    CPU untouched = cpu;
    if (win64_steam_dispatch(&cpu, 0) || memcmp(&cpu, &untouched, sizeof cpu)) steam_stop("unrelated dispatch");
    static const uint32_t owned_ids[] = { 550030u, 601820u };
    uint64_t apps = steam_apps_stub();
    uint64_t apps_vt = 0, dlc_slot = 0, lang_slot = 0;
    memcpy(&apps_vt, win64_pointer(apps, 8, 0), 8);
    memcpy(&dlc_slot, win64_pointer(apps_vt + STEAM_APPS_DLC_INSTALLED * 8, 8, 0), 8);
    memcpy(&lang_slot, win64_pointer(apps_vt + STEAM_APPS_LANGUAGE * 8, 8, 0), 8);
    prey_dlc_force_preorder(1);
    for (unsigned i = 0; i < sizeof owned_ids / sizeof owned_ids[0]; ++i) {
        memset(&cpu, 0, sizeof cpu);
        cpu.rdx = owned_ids[i];
        if (!win64_steam_dispatch(&cpu, dlc_slot) || cpu.rax != 1) steam_stop("owned dlc");
    }
    prey_dlc_force_preorder(0);
    for (unsigned i = 0; i < sizeof owned_ids / sizeof owned_ids[0]; ++i) {
        memset(&cpu, 0, sizeof cpu);
        cpu.rdx = owned_ids[i];
        if (!win64_steam_dispatch(&cpu, dlc_slot) || cpu.rax) steam_stop("preorder off");
    }
    prey_dlc_force_preorder(-1);
    memset(&cpu, 0, sizeof cpu);
    cpu.rdx = 865670;
    if (!win64_steam_dispatch(&cpu, dlc_slot) || cpu.rax != (uint64_t)!prey_edition_is_base()) steam_stop("mooncrash edition ownership");
    memset(&cpu, 0, sizeof cpu);
    cpu.rdx = 480490;
    if (!win64_steam_dispatch(&cpu, dlc_slot) || cpu.rax) steam_stop("base game is not dlc");
    memset(&cpu, 0, sizeof cpu);
    cpu.rdx = 1;
    if (!win64_steam_dispatch(&cpu, dlc_slot) || cpu.rax) steam_stop("unknown dlc");
    memset(&cpu, 0, sizeof cpu);
    if (!win64_steam_dispatch(&cpu, lang_slot) || cpu.rax != (uintptr_t)apps_language) steam_stop("language");
    win64_region_remove(record);
    fprintf(stderr, "STEAM_CONTEXT_SELF_TEST result=1 untouched=1 null=1 interface=0 init=1 dlc=550030,601820 mooncrash=%d passed\n", !prey_edition_is_base());
    if (!record_in_image(CONTEXT_RECORD)) return;
    uint64_t callback = 0, before = 0, apps_before = 0, stub = steam_controller_stub();
    memcpy(&callback, win64_pointer(CONTEXT_RECORD, 8, 0), 8);
    if (callback != CONTEXT_CALLBACK) steam_stop("context callback");
    memcpy(&before, win64_pointer(CONTEXT_RECORD + 0x78, 8, 0), 8);
    memcpy(&apps_before, win64_pointer(CONTEXT_RECORD + 0x40, 8, 0), 8);
    if (before && before != stub) steam_stop("context prefilled");
    if (apps_before && apps_before != apps) steam_stop("apps prefilled");
    if (!before || !apps_before) {
        memset(&cpu, 0, sizeof cpu); cpu.rcx = CONTEXT_RECORD;
        if (!win64_steam_import(&cpu, "steam_api64.dll", "SteamInternal_ContextInit") || cpu.rax != CONTEXT_RECORD + 16)
            steam_stop("image context");
    }
    uint64_t iface = 0, vt = 0, slot0 = 0, slot13 = 0;
    memcpy(&iface, win64_pointer(CONTEXT_RECORD + 0x78, 8, 0), 8);
    if (iface != stub) steam_stop("stub missing");
    uint64_t apps_iface = 0;
    memcpy(&apps_iface, win64_pointer(CONTEXT_RECORD + 0x40, 8, 0), 8);
    if (apps_iface != apps) steam_stop("apps missing");
    memcpy(&vt, win64_pointer(iface, 8, 0), 8);
    memcpy(&slot0, win64_pointer(vt, 8, 0), 8);
    memcpy(&slot13, win64_pointer(vt + 13 * 8, 8, 0), 8);
    uint64_t stack[8];
    memset(stack, 0, sizeof stack);
    memset(&cpu, 0, sizeof cpu); cpu.rsp = (uintptr_t)&stack[2]; cpu.rcx = iface;
    if (!win64_dispatch_dynamic(&cpu, slot0) || cpu.rax || cpu.rsp != (uintptr_t)&stack[3]) steam_stop("probe");
    memset(&cpu, 0, sizeof cpu); cpu.rsp = (uintptr_t)&stack[2]; cpu.rcx = iface;
    if (!win64_dispatch_dynamic(&cpu, slot13) || cpu.rax || cpu.rsp != (uintptr_t)&stack[3]) steam_stop("slot13");
    if (!before) memcpy(win64_pointer(CONTEXT_RECORD + 0x78, 8, 1), &before, 8);
    if (!apps_before) memcpy(win64_pointer(CONTEXT_RECORD + 0x40, 8, 1), &apps_before, 8);
    uint64_t restored = 1, apps_restored = 1;
    memcpy(&restored, win64_pointer(CONTEXT_RECORD + 0x78, 8, 0), 8);
    memcpy(&apps_restored, win64_pointer(CONTEXT_RECORD + 0x40, 8, 0), 8);
    if (restored != before) steam_stop("restore");
    if (apps_restored != apps_before) steam_stop("apps restore");
    fprintf(stderr, "PREY_STEAM_CONTROLLER_SELF_TEST filled=1 probe_rax=0 slot13=0 restored=1 apps=1 passed\n");
}
