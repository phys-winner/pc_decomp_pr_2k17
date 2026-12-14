#include "prey_edition.h"
/* Retail Scaleform movies with the port's touch adaptations (tools/gfx_mods.py).
 *
 * GFx opens movies through the game's file opener 0x1819209E0, which returns a GFx File
 * (vtable 0x181DB64D8) whose every method forwards to ICryPak (file+16) with the CryPak handle
 * (file+24): +296 FReadRaw, +360 FGetSize, +416 FSeek, +424 FTell, +432 FClose, +448 FError.
 * For a movie with edits, the opener reads the retail bytes once, checks length and FNV-1a hash,
 * restores a bounds-checked difference stream and closes the CryPak
 * handle; file+16 then points at a small guest object whose vtable holds host sentinels
 * (prey_gfx_dispatch), file+24 at the host buffer. Nothing is written to the paks, and a movie
 * that differs from the expected retail bytes stays untouched (PREY_GFX_MOD unrecognized).
 *
 * debug.prey.gfxdump=1 copies every Libs/UI movie opened to files/gfxdump/<name> (the input of
 * tools/gfx_mods.py). */
#include "prey_playtest.h"
#include "win64.h"
#include "prey_platform.h"
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/system_properties.h>


#include "prey_gfx_delta.h"
#include "prey_gfx_mods.inc"
#include "prey_whiplash_gfx_mods.inc"
static GfxPack gfx_pack={gfx_delta_encoded,sizeof(gfx_delta_encoded)-1,gfx_delta_dictionary_size,gfx_delta_dictionary_compressed_size,NULL,PTHREAD_MUTEX_INITIALIZER};

#define GFX_SENTINEL UINT64_C(0xE5EF0000)
#define GFX_SLOTS 64u
#define FILE_VTABLE (prey_edition()->addresses.movie_file_vtable)

typedef struct { uint32_t magic; uint32_t pos, size; uint8_t *data; const char *name; } MemoryMovie;
#define MOVIE_MAGIC 0x5846474Du /* 'MGFX' */

static pthread_mutex_t movie_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t fake_pak; /* guest object: one word, the sentinel vtable */

/* Invoke a GFx File method on a separate copy of the volatile guest context,
 * below the caller's guest stack. */
static uint64_t file_call(CPU *cpu, uint64_t file, unsigned slot, uint64_t arg, unsigned n) {
    CPU c=*cpu;
    c.rsp=((cpu->rsp-64)&~UINT64_C(15))-8;
    wr64(c.rsp,0);
    c.rcx=file; c.rdx=arg; c.r8=n;
    dispatch(&c,rd64(rd64(file)+slot));
    return c.rax;
}

static uint64_t pak_object(void) {
    pthread_mutex_lock(&movie_lock);
    if (!fake_pak) {
        uint64_t table=win64_alloc(GFX_SLOTS*8,1), object=win64_alloc(16,1);
        if (table && object) {
            for (unsigned i=0;i<GFX_SLOTS;++i) wr64(table+i*8,GFX_SENTINEL+i*8);
            wr64(object,table);
            fake_pak=object;
        }
    }
    uint64_t object=fake_pak;
    pthread_mutex_unlock(&movie_lock);
    return object;
}

static uint8_t *read_whole(CPU *cpu, uint64_t file, uint32_t len) {
    if ((uint32_t)file_call(cpu,file,0x20,0,0)!=0) return NULL;
    uint8_t *buffer=malloc(len);
    if (!buffer) return NULL;
    win64_region_add((uintptr_t)buffer,len,1);
    uint32_t got=(uint32_t)file_call(cpu,file,0x50,(uintptr_t)buffer,len);
    win64_region_remove((uintptr_t)buffer);
    if (got!=len) { free(buffer); return NULL; }
    return buffer;
}

static void dump_movie(CPU *cpu, const char *name, uint64_t file, uint32_t len) {
    uint8_t *buffer=read_whole(cpu,file,len);
    file_call(cpu,file,0x70,0,0);
    if (!buffer) return;
    const char *files=getenv("PREY_PORT_DIR");
    char out[512];
    snprintf(out,sizeof out,"%s/gfxdump",files?files:".");
    mkdir(out,0700);
    snprintf(out,sizeof out,"%s/gfxdump/%s",files?files:".",name);
    FILE *f=fopen(out,"wb");
    if (f) { fwrite(buffer,1,len,f); fclose(f); }
    fprintf(stderr,"PREY_GFX_DUMP %s bytes=%u\n",out,len);
    free(buffer);
}

static void close_original(CPU *cpu, uint64_t file) {
    uint64_t pak=rd64(file+16), handle=rd64(file+24);
    if (!pak || !handle) return;
    CPU c=*cpu;
    c.rsp=((cpu->rsp-64)&~UINT64_C(15))-8;
    wr64(c.rsp,0);
    c.rcx=pak; c.rdx=handle;
    dispatch(&c,rd64(rd64(pak)+432-prey_edition()->offsets.cry_pak_slot_bias));
}

static void apply_mod(CPU *cpu, const GfxMod *mod, uint64_t file, uint32_t len) {
    if (len!=mod->len) { fprintf(stderr,"PREY_GFX_MOD unrecognized %s len=%u\n",mod->name,len); return; }
    uint8_t *retail=read_whole(cpu,file,len);
    if (!retail) { file_call(cpu,file,0x70,0,0); fprintf(stderr,"PREY_GFX_MOD read_failed %s\n",mod->name); return; }
    MemoryMovie *m=calloc(1,sizeof *m);
    uint8_t *out=gfx_restore(mod,&gfx_pack,retail,len);
    free(retail);
    uint64_t pak=pak_object();
    if (!m || !out || !pak) {
        free(m); free(out); file_call(cpu,file,0x70,0,0);
        fprintf(stderr,"PREY_GFX_MOD fallback %s invalid_delta_or_original\n",mod->name);
        return;
    }
    m->magic=MOVIE_MAGIC; m->size=mod->new_len; m->data=out; m->name=mod->name;
    close_original(cpu,file);
    wr64(file+16,pak);
    wr64(file+24,(uint64_t)(uintptr_t)m);
    fprintf(stderr,"PREY_GFX_MOD applied %s %u -> %u delta=%u\n",mod->name,len,mod->new_len,mod->delta->size);
}

static MemoryMovie *movie_of(uint64_t handle) {
    MemoryMovie *m=(MemoryMovie *)(uintptr_t)handle;
    return handle && m->magic==MOVIE_MAGIC ? m : NULL;
}

int prey_gfx_dispatch(CPU *c, uint64_t target) {
    if (target<GFX_SENTINEL || target>=GFX_SENTINEL+GFX_SLOTS*8 || (target&7)) return 0;
    unsigned offset=(unsigned)(target-GFX_SENTINEL);
    switch (offset+prey_edition()->offsets.cry_pak_slot_bias) {
    case 296: { /* FReadRaw(this, data, elem, count, handle) */
        MemoryMovie *m=movie_of(win64_argument(c,4));
        uint64_t elem=c->r8, count=c->r9, want=elem*count;
        if (!m || !elem) { c->rax=0; break; }
        uint64_t left=m->size-m->pos;
        if (want>left) want=left-left%elem;
        if (want) memcpy(win64_pointer(c->rdx,(size_t)want,1),m->data+m->pos,(size_t)want);
        m->pos+=(uint32_t)want;
        c->rax=want/elem;
        break;
    }
    case 360: { MemoryMovie *m=movie_of(c->rdx); c->rax=m?m->size:0; break; }
    case 416: { /* FSeek(this, handle, offset, origin) */
        MemoryMovie *m=movie_of(c->rdx);
        int64_t base=0, off=(int64_t)(int32_t)(uint32_t)c->r8;
        if (!m) { c->rax=(uint64_t)-1; break; }
        if ((uint32_t)c->r9==1) base=m->pos; else if ((uint32_t)c->r9==2) base=m->size;
        if (base+off<0 || base+off>(int64_t)m->size) { c->rax=(uint64_t)-1; break; }
        m->pos=(uint32_t)(base+off); c->rax=0;
        break;
    }
    case 424: { MemoryMovie *m=movie_of(c->rdx); c->rax=m?m->pos:(uint64_t)-1; break; }
    case 432: { /* FClose */
        MemoryMovie *m=movie_of(c->rdx);
        if (m) { m->magic=0; free(m->data); free(m); }
        c->rax=0;
        break;
    }
    case 448: c->rax=0; break; /* FError / FEof: none */
    default: {
        static int logged;
        if (logged<16) { ++logged; fprintf(stderr,"PREY_GFX_MOD unexpected CryPak slot=%u\n",offset); }
        c->rax=0;
    }
    }
    return 1;
}

void prey_flat_open(CPU *cpu) {
    const char *path=(const char *)(uintptr_t)cpu->rdx;
    char path_copy[256];
    snprintf(path_copy,sizeof path_copy,"%s",path?path:"");
    const char *name=strrchr(path_copy,'/'); name=name?name+1:path_copy;
    int is_movie=!strncasecmp(path_copy,"Libs/UI/",8) && strrchr(name,'.') && !strcasecmp(strrchr(name,'.'),".gfx");
    if (is_movie) { prey_pt_event("movie_open",name); prey_pt_world_label(name); }
    (prey_edition()->originals.movie_open)(cpu);
    uint64_t file=cpu->rax;
    if (!file || strncasecmp(path_copy,"Libs/UI/",8) || rd64(file)!=FILE_VTABLE || !rd64(file+24)) return;
    CPU saved=*cpu;
    uint32_t len=(uint32_t)file_call(cpu,file,0x30,0,0);
    static int dump=-1;
    if (dump<0) { char v[PROP_VALUE_MAX]={0}; __system_property_get("debug.prey.gfxdump",v); dump=v[0]=='1'; }
    if (dump) {
        static char seen[96][48];
        static unsigned seen_count;
        int fresh=1;
        pthread_mutex_lock(&movie_lock);
        for (unsigned i=0;i<seen_count;++i) if (!strcasecmp(seen[i],name)) fresh=0;
        if (fresh && seen_count<96) snprintf(seen[seen_count++],sizeof seen[0],"%s",name);
        pthread_mutex_unlock(&movie_lock);
        if (fresh && len && len<64u*1024*1024) dump_movie(cpu,name,file,len);
    }
    const GfxMod *mods=prey_edition_is_base() ? gfx_mods : whiplash_gfx_mods;
    size_t count=prey_edition_is_base() ? sizeof gfx_mods/sizeof *gfx_mods : sizeof whiplash_gfx_mods/sizeof *whiplash_gfx_mods;
    for (size_t i=0;i<count;++i)
        if (!strcasecmp(name,mods[i].name)) { apply_mod(cpu,&mods[i],file,len); break; }
    if (is_movie) prey_pt_event("movie_ready",name);
    *cpu=saved;
    cpu->rax=file;
}

/* Kept as pass-through hooks (bootstrap.c names them): the earlier same-length byte patches
 * matched the pre-patch.pak movies only. */
void prey_flat_read(CPU *cpu) { (prey_edition()->originals.movie_read)(cpu); }
void prey_flat_destroy(CPU *cpu) { (prey_edition()->originals.movie_destroy)(cpu); }
