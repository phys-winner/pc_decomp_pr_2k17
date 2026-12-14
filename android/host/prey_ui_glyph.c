/* Scoped dynamic text density, pinned to GFx 3.3.94 in both images.
 * This changes raster cache selection, never movie matrices or line advances.
 * Static font textures, vectors and filtered text retain the existing path. */
#include "prey_edition.h"
#include "prey_ui_glyph_policy.h"
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/system_properties.h>

extern PreyUiScope prey_ui_scope_get(void);
extern int prey_ui_hook_state(void);
extern int prey_ui_percent(void);
extern int prey_screen_size(int *,int *);
extern int64_t prey_last_present_ns;
static int glyph_valid;
static _Thread_local struct { float factor; int eligible, changed; } glyph_batch;
static pthread_mutex_t glyph_lock = PTHREAD_MUTEX_INITIALIZER;
/* Only scaled packages need records. Grow before the probe chains become long;
 * rebuilding a key at 1x retires it with backward-shift deletion. */
typedef struct { uint64_t manager, handle; float factor, height; int changed; } GlyphRecord;
static GlyphRecord glyph_initial[4096], *glyph_records = glyph_initial;
static size_t glyph_capacity = 4096, glyph_count;
static int glyph_untracked; /* allocation failure: retain conservative validation until restart */
static atomic_uint glyph_rebuilds, glyph_selections;
static atomic_size_t glyph_touched; /* outstanding scaled records, plus an OOM sentinel */
static atomic_uint glyph_packages, glyph_guest_rejects;
static atomic_llong glyph_stats_stamp;
static _Thread_local int glyph_stats_enabled;

static int glyph_enabled(void) {
    static _Thread_local int64_t frame_seen = -1;
    static _Thread_local int enabled;
    int64_t frame = __atomic_load_n(&prey_last_present_ns,__ATOMIC_RELAXED);
    if (frame_seen != frame) {
        char p[PROP_VALUE_MAX] = {0};
        __system_property_get("debug.prey.ui_glyph",p);
        enabled = prey_ui_glyph_enabled(p);
        p[0]=0;
        __system_property_get("debug.prey.ui_glyph_stats",p);
        glyph_stats_enabled = !strcmp(p,"1");
        if (glyph_stats_enabled) {
            long long stamp=atomic_load_explicit(&glyph_stats_stamp,memory_order_relaxed);
            if (frame-stamp >= INT64_C(2000000000) &&
                atomic_compare_exchange_strong_explicit(&glyph_stats_stamp,&stamp,frame,memory_order_relaxed,memory_order_relaxed))
                fprintf(stderr,"PREY_UI_GLYPH_STATS ns=%lld enabled=%d packages=%u forced_rebuilds=%u selections=%u guest_rejects=%u\n",
                    (long long)frame,enabled,atomic_load(&glyph_packages),atomic_load(&glyph_rebuilds),
                    atomic_load(&glyph_selections),atomic_load(&glyph_guest_rejects));
        }
        frame_seen = frame;
    }
    return enabled;
}
static float glyph_factor(void) {
    PreyUiScope s=prey_ui_scope_get();
    int w=0,h=0,percent=prey_ui_percent();
    if (!percent || !prey_ui_hook_state() || !glyph_enabled() ||
        !prey_screen_size(&w,&h) || w<=0 || h<=0) return 1.0f;
    /* Scope width/height describe the guest command canvas, not necessarily
     * RDVK's higher composition extent. Use the same target policy as RDVK. */
    s.width=prey_ui_extent((uint32_t)w,s.render_width,percent);
    s.height=prey_ui_extent((uint32_t)h,s.render_height,percent);
    return prey_ui_glyph_factor(s,1);
}
/* All table helpers require glyph_lock. Capacities are powers of two. */
static size_t glyph_hash(uint64_t manager, uint64_t handle) {
    return (size_t)((manager>>5) ^ (handle>>4) ^ (handle>>16));
}
static int glyph_grow(void) {
    if (glyph_capacity > SIZE_MAX / 2 / sizeof(GlyphRecord)) return 0;
    size_t capacity = glyph_capacity * 2;
    GlyphRecord *records = calloc(capacity,sizeof(*records));
    if (!records) return 0;
    for (size_t i=0;i<glyph_capacity;++i) if (glyph_records[i].handle) {
        GlyphRecord record=glyph_records[i];
        size_t slot=glyph_hash(record.manager,record.handle)&(capacity-1);
        while (records[slot].handle) slot=(slot+1)&(capacity-1);
        records[slot]=record;
    }
    if (glyph_records!=glyph_initial) free(glyph_records);
    glyph_records=records; glyph_capacity=capacity;
    return 1;
}
static size_t glyph_slot(uint64_t manager, uint64_t handle, int insert) {
    size_t start=glyph_hash(manager,handle)&(glyph_capacity-1);
    for (size_t n=0;n<glyph_capacity;++n) {
        size_t slot=(start+n)&(glyph_capacity-1);
        if (glyph_records[slot].manager==manager && glyph_records[slot].handle==handle) return slot;
        if (!glyph_records[slot].handle) {
            if (!insert) return SIZE_MAX;
            if (glyph_count >= glyph_capacity-glyph_capacity/4) {
                if (!glyph_grow()) return SIZE_MAX;
                return glyph_slot(manager,handle,1);
            }
            return slot;
        }
    }
    return SIZE_MAX;
}
static void glyph_erase(size_t slot) {
    size_t mask=glyph_capacity-1, hole=slot;
    for (size_t next=(hole+1)&mask;glyph_records[next].handle;next=(next+1)&mask) {
        size_t home=glyph_hash(glyph_records[next].manager,glyph_records[next].handle)&mask;
        if (((next-home)&mask) > ((hole-home)&mask)) {
            glyph_records[hole]=glyph_records[next]; hole=next;
        }
    }
    glyph_records[hole]=(GlyphRecord){0};
    --glyph_count;
    atomic_store_explicit(&glyph_touched,glyph_count+glyph_untracked,memory_order_relaxed);
}
void prey_ui_glyph_init(void) {
    const PreyEditionDesc *e = prey_edition();
    glyph_valid = e->image_base == UINT64_C(0x180000000);
    for (unsigned i=0; i<3 && glyph_valid; ++i) {
        uint64_t a=e->glyph.address[i]; uint32_t n=e->glyph.bytes[i];
        glyph_valid = e->glyph.original[i] && n && a>=e->image_base &&
            a-e->image_base<=e->image_bytes && n<=e->image_bytes-(a-e->image_base) &&
            prey_ui_glyph_signature((const unsigned char *)(uintptr_t)a,n)==e->glyph.signature[i];
    }
    uint64_t r=e->glyph.select_return;
    if (glyph_valid) glyph_valid = r>=e->image_base+5 && r-e->image_base<=e->image_bytes &&
        rd8(r-5)==0xe8 && (uint64_t)((int64_t)r+(int32_t)rd32(r-4))==e->glyph.address[0];
    fprintf(stderr,"PREY_UI_GLYPH edition=%s valid=%d enabled=%d mode=plain_dynamic default=on\n",
            e->id,glyph_valid,glyph_enabled());
}
/* The wrapper around CreateBatchPackage supplies the current density even when
 * individual glyphs do not need rasterization. No guest structure is changed. */
void prey_ui_glyph_batch(CPU *c) {
    const PreyEditionDesc *e = prey_edition();
    if (!glyph_valid) { e->glyph.original[1](c); return; }
    float factor=glyph_factor();
    if (glyph_stats_enabled) atomic_fetch_add_explicit(&glyph_packages,1,memory_order_relaxed);
    if (factor==1.0f && !atomic_load_explicit(&glyph_touched,memory_order_relaxed) && glyph_batch.factor<=1.0f) {
        e->glyph.original[1](c); return;
    }
    uint64_t manager=c->rcx, stack=c->rsp;
    uint64_t geometry=rd64(stack+0x38), params=rd64(stack+0x40);
    float height=geometry ? rdss(geometry+0x48) : 0.0f;
    float saved_factor=glyph_batch.factor;
    int saved_eligible=glyph_batch.eligible, saved_changed=glyph_batch.changed;
    glyph_batch.factor=factor;
    glyph_batch.eligible=prey_ui_glyph_plain((const unsigned char *)(uintptr_t)params);
    glyph_batch.changed=0;
    e->glyph.original[1](c);
    if (c->rax) {
        pthread_mutex_lock(&glyph_lock);
        size_t slot=glyph_slot(manager,c->rax,factor!=1.0f);
        if (slot!=SIZE_MAX) {
            if (factor==1.0f) glyph_erase(slot);
            else {
                if (!glyph_records[slot].handle) ++glyph_count;
                glyph_records[slot].manager=manager; glyph_records[slot].handle=c->rax;
                glyph_records[slot].factor=factor; glyph_records[slot].height=height;
                glyph_records[slot].changed=glyph_batch.changed;
                atomic_store_explicit(&glyph_touched,glyph_count+glyph_untracked,memory_order_relaxed);
            }
        } else if (factor!=1.0f) {
            glyph_untracked=1;
            atomic_store_explicit(&glyph_touched,glyph_count+1,memory_order_relaxed);
        }
        pthread_mutex_unlock(&glyph_lock);
    }
    glyph_batch.factor=saved_factor;
    glyph_batch.eligible=saved_eligible; glyph_batch.changed=saved_changed;
}
/* PrepareGlyphParams: stack+38 -> key, +40 -> FontSize (1/16 pixel),
 * +48 -> RasterScale (1/256). The guest still performs the 48px slot clamp. */
void prey_ui_glyph_select(CPU *c) {
    const PreyEditionDesc *e=prey_edition();
    unsigned old=(unsigned)c->r8, next=old;
    uint64_t output_scale=0;
    int readability=0;
    if (glyph_valid && glyph_batch.eligible && glyph_batch.factor>1.0f) {
        uint64_t params=rd64(c->rsp+0x30);
        /* This one pinned caller holds the source outline in RBX and the
         * native raster/hint selection in R15b. Hinted outlines are already
         * in the old pixel grid; changing only their key can shrink the text.
         * A broader patch must requery the font provider before this point. */
        if (rd64(c->rsp)==e->glyph.select_return && c->rbx && !(c->r15&255u) &&
            !rd8(c->rbx+0x39) && params && !rd8(params+0x0c) && !rd8(params+0x0d)) {
            next=prey_ui_glyph_size(old,glyph_batch.factor);
            readability=(rd8(params+0x0b)&1)!=0;
            output_scale=rd64(c->rsp+0x48);
        }
    }
    if (next!=old) c->r8=next;
    e->glyph.original[0](c);
    if (next!=old) {
        /* Readability quads divide by RasterScale*HeightRatio rather than
         * FontSize. Compensate that second path using the ACTUAL rounded ratio.
         * Max possible result is 256*255, safely within uint16. */
        if (readability && output_scale) {
            unsigned scale=rd16(output_scale);
            unsigned adjusted=(unsigned)(((uint64_t)scale*next+old/2)/old);
            wr16(output_scale,(uint16_t)adjusted);
        }
        glyph_batch.changed=1;
        unsigned count=atomic_fetch_add_explicit(&glyph_selections,1,memory_order_relaxed);
        if (count<8) fprintf(stderr,"PREY_UI_GLYPH_SELECT old=%u new=%u f=%.4f readability=%d\n",
                            old,next,glyph_batch.factor,readability);
    }
}
void prey_ui_glyph_validate(CPU *c) {
    const PreyEditionDesc *e=prey_edition();
    if (!glyph_valid) { e->glyph.original[2](c); return; }
    float factor=glyph_factor(), height=c->xmm[3].f32[0];
    if (factor==1.0f && !atomic_load_explicit(&glyph_touched,memory_order_relaxed)) {
        e->glyph.original[2](c); return;
    }
    int known, match, changed;
    pthread_mutex_lock(&glyph_lock);
    size_t slot=glyph_slot(c->rcx,c->rdx,0);
    known=slot!=SIZE_MAX;
    match=known ? glyph_records[slot].factor==factor : factor==1.0f && !glyph_untracked;
    changed=known && glyph_records[slot].changed;
    if (changed && height!=0.0f && height!=glyph_records[slot].height) match=0;
    pthread_mutex_unlock(&glyph_lock);
    XMM input=c->xmm[3];
    /* With an enlarged batch, the old size-bucket comparison would reject it
     * forever. Compare source scale above, then retain the guest's complete
     * atlas residency/eviction and renderer checks with that comparison off. */
    if (changed) c->xmm[3].f32[0]=0.0f;
    e->glyph.original[2](c);
    if (glyph_stats_enabled && !c->rax) atomic_fetch_add_explicit(&glyph_guest_rejects,1,memory_order_relaxed);
    c->xmm[3]=input;
    if (!match) {
        c->rax=0;
        atomic_fetch_add_explicit(&glyph_rebuilds,1,memory_order_relaxed);
    }
}
