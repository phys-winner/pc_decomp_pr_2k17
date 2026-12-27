#include "prey_edition.h"
#include <dlfcn.h>
#include <dirent.h>
#include <strings.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <unistd.h>
#include "zip_files.h"

const PreyEditionDesc *prey_active_edition;
int prey_is_whiplash;
/* app.c: asks GameActivity for the unpacked edition library (blocks until it is ready); weak so
 * host tests without the activity glue link. Returns NULL for the bare name in lib/. */
const char *prey_android_game_library(const char *id) __attribute__((weak));
static const char *detected_edition = "base";
static char edition_root[PATH_MAX];
/* Every end of this file: the log line, the reason for the launcher (bootstrap.c), abort. */
extern void prey_start_stopped(const char *reason) __attribute__((weak));
static _Noreturn void refuse(const char *format, ...) {
    char reason[512];
    va_list ap;
    va_start(ap, format);
    vsnprintf(reason, sizeof reason, format, ap);
    va_end(ap);
    fprintf(stderr, "STOP %s\n", reason);
    fflush(stderr);
    if (prey_start_stopped) prey_start_stopped(reason);
    abort();
}

static int dll_present(const char *root, const char *prefix) {
    char path[PATH_MAX]; struct stat st;
    if (snprintf(path,sizeof path,"%s%s/Binaries/Danielle/x64/Release/PreyDll.dll",root,prefix)>=(int)sizeof path) return 0;
    if (!stat(path,&st) && S_ISREG(st.st_mode)) return 1;
    return fp_data_stat(*prefix ? "Whiplash/Binaries/Danielle/x64/Release/PreyDll.dll" : "Binaries/Danielle/x64/Release/PreyDll.dll",&st);
}
static int direct_whiplash(const char *root) {
    char path[PATH_MAX]; unsigned char dos[64]={0}, nt[88]={0}; uint32_t offset,entry,size;
    if (snprintf(path,sizeof path,"%s/Binaries/Danielle/x64/Release/PreyDll.dll",root)>=(int)sizeof path) return 0;
    FILE *f=fp_data_fopen(path,"rb"); if (!f) return 0;
    int ok=fread(dos,1,sizeof dos,f)==sizeof dos && dos[0]=='M' && dos[1]=='Z';
    memcpy(&offset,dos+60,4);
    ok=ok && offset<1024*1024 && !fseek(f,(long)offset,SEEK_SET) && fread(nt,1,sizeof nt,f)==sizeof nt && !memcmp(nt,"PE\0\0",4);
    fclose(f); if (!ok) return 0;
    memcpy(&entry,nt+24+16,4); memcpy(&size,nt+24+56,4);
    return entry==0x1CA7174u && size==0x2FB9000u;
}
const char *prey_edition_prepare_root(const char *root) {
    char nested[NAME_MAX + 2] = "/Whiplash";
    DIR *dir = opendir(root);
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir))) if (!strcasecmp(entry->d_name, "Whiplash")) {
            snprintf(nested, sizeof nested, "/%s", entry->d_name); break;
        }
        closedir(dir);
    }
    const char *chosen = getenv("PORT_OPTION_EDITION");
    /* An explicit choice needs no probe: Mooncrash must run without any base-game file. */
    if (!chosen || !*chosen)
        detected_edition = (direct_whiplash(root) || (!dll_present(root, "") && dll_present(root, nested))) ? "whiplash" : "base";
    if (!strcmp(prey_edition_select(),"whiplash") && dll_present(root,nested)) {
        if (snprintf(edition_root,sizeof edition_root,"%s%s",root,nested)>=(int)sizeof edition_root) refuse("the path of the game folder is too long");
        fp_data_set_subroot(nested + 1);
        /* A ZIP mount can have a virtual subdirectory but still needs a real
         * directory for POSIX cwd and the Win32 path resolver's root fd. */
        if (fp_data_root_matches(edition_root) && mkdir(edition_root,0770) && errno!=EEXIST)
            refuse("cannot create the folder %s: %s",edition_root,strerror(errno));
        return edition_root;
    }
    return root;
}
const char *prey_edition_select(void) {
    const char *edition = getenv("PORT_OPTION_EDITION");
    return edition && *edition ? edition : detected_edition;
}

static int intentionally_absent(const PreyEditionDesc *desc, const char *field) {
    if (desc->intentionally_absent)
        for (const char *const *p=desc->intentionally_absent; *p; ++p)
            if (!strcmp(*p,field)) return 1;
    return 0;
}

static int descriptor_valid(const PreyEditionDesc *desc, const char *id) {
    if (!desc || desc->abi != PREY_EDITION_ABI || desc->struct_bytes != sizeof(*desc) ||
        !desc->id || !id || strcmp(desc->id, id) || !desc->dll_sha256 ||
        strlen(desc->dll_sha256) != 64 || strspn(desc->dll_sha256, "0123456789abcdef") != 64 ||
        !desc->lookup_original || !desc->native_block || !desc->switch_block ||
        !desc->extra_block || !desc->switch_self_test || !desc->dispatch_table ||
        !desc->dispatch_count || desc->dispatch_count > 1000000 ||
        !desc->imports || !desc->import_count || desc->import_count > 4096 ||
        (desc->hosted_count && !desc->hosted) || desc->hosted_count > 1000000 ||
        !desc->image_base || desc->image_bytes < 8 || desc->image_bytes > 64u*1024u*1024u ||
        desc->image_base > UINT64_MAX - desc->image_bytes ||
        desc->entry_main < desc->image_base || desc->entry_main - desc->image_base >= desc->image_bytes ||
        desc->dll_entry_rva >= desc->image_bytes || !desc->entry_prologue || !desc->entry_prologue_bytes ||
        desc->entry_prologue_bytes > desc->image_bytes - (desc->entry_main - desc->image_base)) return 0;
    for (uint32_t i=0; i<desc->dispatch_count; ++i) {
        const PreyDispatchEntry *entry = desc->dispatch_table + i;
        if (!entry->fn || entry->va < desc->image_base || entry->va - desc->image_base >= desc->image_bytes ||
            (i && entry[-1].va >= entry->va)) return 0;
    }
    for (size_t i=0; i<desc->hosted_count; ++i)
        if (i && desc->hosted[i-1] >= desc->hosted[i]) return 0;
    for (uint32_t i=0; i<desc->import_count; ++i)
        if (!desc->imports[i].dll || !desc->imports[i].name ||
            desc->imports[i].slot < desc->image_base ||
            desc->imports[i].slot - desc->image_base > desc->image_bytes - 8u) return 0;
    return 1;
}

void prey_edition_load(void) {
    if (prey_active_edition) return;
    const char *id = prey_edition_select();
    /* Explicit whitelist: the environment never supplies an arbitrary library path. */
    if (strcmp(id, "base") && strcmp(id, "whiplash")) refuse("unsupported Prey edition: %s", id);
    id = !strcmp(id,"whiplash") ? "whiplash" : "base";
    setenv("PORT_OPTION_EDITION",id,1);
    const char *name = !strcmp(id,"whiplash") ? "libprey_game_whiplash.so" : "libprey_game_base.so";
    /* A release APK carries the library as xz in assets/native: GameActivity unpacks it into
     * the app's private files (temp name, checked, renamed) and returns that absolute path.
     * NULL (no activity, or a development APK with the library in lib/): the bare name. */
    const char *unpacked = prey_android_game_library ? prey_android_game_library(id) : NULL;
    char path[PATH_MAX];
    if (unpacked && *unpacked) {
        size_t length = strlen(unpacked), base = strlen(name);
        /* Only the activity's own answer for this edition, never an arbitrary library. */
        if (unpacked[0] != '/' || length <= base || unpacked[length - base - 1] != '/' ||
            strcmp(unpacked + length - base, name) || snprintf(path, sizeof path, "%s", unpacked) >= (int)sizeof path)
            refuse("unexpected Prey library path: %s", unpacked);
        name = path;
    }
    fprintf(stderr, "PREY_EDITION_LIBRARY %s\n", name);
    void *handle = dlopen(name, RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        const char *error = dlerror();
        refuse("the game library cannot be loaded: %s", error ? error : name);
    }
    const PreyEditionDesc *(*get)(void) = dlsym(handle, "prey_edition_get");
    const PreyEditionDesc *desc = get ? get() : NULL;
    if (!descriptor_valid(desc, id)) refuse("invalid Prey edition descriptor");
    prey_active_edition = desc;
    extern PreyGuestFn (*prey_native_lookup)(uint64_t);
    prey_native_lookup = desc->native_block;
    prey_is_whiplash = !strcmp(id,"whiplash");
    extern void prey_texture_edition_configure(uint64_t, uint64_t);
    prey_texture_edition_configure(prey_is_whiplash ? 0x182C95AF4ull : 0x182B1C4ECull,
                                   prey_is_whiplash ? 0x182C95AF8ull : 0x182B1C4F0ull);
    extern intptr_t prey_lookup_anchor;
    extern uint32_t prey_import_count;
    prey_lookup_anchor = (intptr_t)(uintptr_t)desc->dispatch_table[0].fn;
    prey_import_count = desc->import_count;
    extern uint32_t prey_image_bytes;
    prey_image_bytes = desc->image_bytes;
    extern void prey_occlusion_configure(void);
    prey_occlusion_configure();
#define PREY_ADDRESS_FIELD(field) if (!desc->addresses.field && !intentionally_absent(desc, #field)) fprintf(stderr, "PREY_EDITION_MISSING %s\n", #field);
#include "../editions/address_fields.inc"
#undef PREY_ADDRESS_FIELD
#define PREY_ORIGINAL_FIELD(field) if (!desc->originals.field && !intentionally_absent(desc, "originals." #field)) fprintf(stderr, "PREY_EDITION_MISSING originals.%s\n", #field);
#include "../editions/original_fields.inc"
#undef PREY_ORIGINAL_FIELD
    fprintf(stderr, "PREY_EDITION id=%s abi=%u\n", desc->id, desc->abi);
}
