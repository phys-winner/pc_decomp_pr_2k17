#include "prey_edition.h"
#include "recomp_dispatch.h"
#include "recomp_hosted.h"
#define PREY_HOT_BASE 1
#include "native_hot_bindings.inc"
extern PreyGuestFn prey_native_block(uint64_t);
extern PreyGuestFn prey_switch_block(uint64_t);
extern PreyGuestFn prey_extra_block(uint64_t);
extern void prey_switch_tail_self_test(void);
extern void __real_L_000180E68A40(CPU *);
extern void __real_L_0001819E2FC0(CPU *);
extern void R_0001802413A0(CPU *) __attribute__((weak));
extern void prey_native_inflate_fast(CPU *);
extern void prey_native_voice_limit(CPU *);
/* --wrap now applies only within this edition. The common library sees raw bodies
 * through lookup_original, so its fallbacks cannot recurse through the wrappers. */
void __wrap_L_000180E68A40(CPU *c) { prey_native_inflate_fast(c); }
void __wrap_L_0001819E2FC0(CPU *c) { prey_native_voice_limit(c); }
extern void __real_L_0001818AB710(CPU *);
extern void L_0001818A8250(CPU *);
extern void prey_ui_display(CPU *);
extern void __real_L_000180E8C770(CPU *);
extern void prey_ui_playback(CPU *);
extern void prey_ui_command_playback(CPU *);
extern void __real_L_000180DBD830(CPU *);
void __wrap_L_000180DBD830(CPU *c) { prey_ui_command_playback(c); }
void __wrap_L_000180E8C770(CPU *c) { prey_ui_playback(c); }
void __wrap_L_0001818AB710(CPU *c) { prey_ui_display(c); }
extern void __real_L_0001818F95E0(CPU *);
extern void prey_ui_glyph_select(CPU *);
void __wrap_L_0001818F95E0(CPU *c) { prey_ui_glyph_select(c); }
extern void __real_L_0001818482E0(CPU *);
extern void prey_ui_glyph_batch(CPU *);
void __wrap_L_0001818482E0(CPU *c) { prey_ui_glyph_batch(c); }
extern void __real_L_000181848140(CPU *);
extern void prey_ui_glyph_validate(CPU *);
void __wrap_L_000181848140(CPU *c) { prey_ui_glyph_validate(c); }
static PreyGuestFn original(uint64_t va) {
    if (va == UINT64_C(0x1818F95E0)) return __real_L_0001818F95E0;
    if (va == UINT64_C(0x1818482E0)) return __real_L_0001818482E0;
    if (va == UINT64_C(0x181848140)) return __real_L_000181848140;
    if (va == UINT64_C(0x180DBD830)) return __real_L_000180DBD830;
    if (va == UINT64_C(0x180E8C770)) return __real_L_000180E8C770;
    if (va == UINT64_C(0x1818AB710)) return __real_L_0001818AB710;
    PreyGuestFn hot = prey_hot_original(va);
    if (hot) return hot;
    if (va == UINT64_C(0x180E68A40)) return __real_L_000180E68A40;
    if (va == UINT64_C(0x1819E2FC0)) return __real_L_0001819E2FC0;
    if (va == UINT64_C(0x1802413A0)) return R_0001802413A0;
    uint32_t lo = 0, hi = recomp_dispatch_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi-lo)/2;
        if (recomp_dispatch_table[mid].va < va) lo = mid+1; else hi = mid;
    }
    if (lo < recomp_dispatch_count && recomp_dispatch_table[lo].va == va)
        return recomp_dispatch_table[lo].fn;
    return prey_extra_block(va);
}
static const unsigned char prologue[] = {0x40,0x53,0x48,0x81,0xEC,0x40,0x01,0,0};
__attribute__((visibility("default"))) const PreyEditionDesc *prey_edition_get(void) {
    static PreyEditionDesc desc;
    desc = (PreyEditionDesc){
        .abi=PREY_EDITION_ABI, .struct_bytes=sizeof(desc), .id="base",
        .dll_sha256="7d6e322f61b28331095a400f0ba5f09bd9a39c57bf993602285dd6acb05311a7",
        .image_base=UINT64_C(0x180000000), .entry_main=UINT64_C(0x1800A8CE0),
        .image_bytes=0x2e1d000, .dll_entry_rva=0x1b77fd4,
        .entry_prologue=prologue, .entry_prologue_bytes=sizeof(prologue),
        .dispatch_table=(const PreyDispatchEntry *)recomp_dispatch_table,
        .dispatch_count=recomp_dispatch_count, .imports=(const PreyImport *)recomp_imports,
        .import_count=HLE_COUNT, .hosted=recomp_hosted, .hosted_count=RECOMP_HOSTED_COUNT,
        .native_block=prey_native_block,
        .lookup_original=original, .switch_block=prey_switch_block,
        .extra_block=prey_extra_block, .switch_self_test=prey_switch_tail_self_test,
        .features=PREY_FEATURE_FOCUS|PREY_FEATURE_SCOPE,
        .offsets={
#include "base_offsets.inc"
        },
        .addresses={
#include "base_addresses.inc"
        }
    };
    desc.originals.subtract_vector_elements = original(UINT64_C(0x18036FA20));
    desc.originals.vector_copy = original(UINT64_C(0x1810826D0));
    desc.originals.format_job_name = original(UINT64_C(0x180A94700));
    desc.originals.raster_rows = original(UINT64_C(0x1802423CD));
    desc.originals.raster_rows_epilogue = original(UINT64_C(0x180242615));
    desc.originals.dilate_coverage = original(UINT64_C(0x1802426E5));
    desc.originals.dilate_coverage_epilogue = original(UINT64_C(0x180242BA6));
    desc.originals.audio_limiter = original(UINT64_C(0x181AD10CC));
    desc.originals.audio_limiter_epilogue = original(UINT64_C(0x181AD1719));
    desc.originals.raster_region = original(UINT64_C(0x1802413A0));
    desc.originals.paint_spans = original(UINT64_C(0x18023CFC8));
    desc.originals.paint_spans_epilogue = original(UINT64_C(0x18023D154));
    desc.originals.render_depth = original(UINT64_C(0x180F373B0));
    desc.originals.fit_primitives = original(UINT64_C(0x180C4FEE0));
    desc.originals.voxelize_geometry = original(UINT64_C(0x180661AB0));
    desc.originals.twofish_block = original(UINT64_C(0x181B68450));
    desc.originals.twofish_schedule = original(UINT64_C(0x181B67E80));
    desc.originals.inflate_fast = original(UINT64_C(0x180E68A40));
    desc.originals.inflate = original(UINT64_C(0x180E68F10));
    desc.originals.inflate_reset = original(UINT64_C(0x180E6A570));
    desc.originals.set_voice_limit = original(UINT64_C(0x1819E2FC0));
    desc.originals.fscommand = original(UINT64_C(0x1802FC410));
    desc.originals.force_feedback = original(UINT64_C(0x1809D6350));
    desc.originals.movie_get_ascii = original(UINT64_C(0x1819661D0));
    desc.originals.movie_argument = original(UINT64_C(0x181871A20));
    desc.originals.options_dropdown = original(UINT64_C(0x181395FF0));
    desc.originals.movie_open = original(UINT64_C(0x1819209E0));
    desc.originals.movie_destroy = original(UINT64_C(0x180E8EE30));
    desc.originals.movie_read = original(UINT64_C(0x180E8F040));
    desc.originals.lua_protected_call = original(UINT64_C(0x180D36C80));
    desc.ui.vtable = UINT64_C(0x181EB4B60);
    desc.ui.set_viewport = UINT64_C(0x1818A8250);
    desc.ui.get_viewport = UINT64_C(0x1818A84B0);
    desc.ui.display = UINT64_C(0x1818AB710);
    desc.ui.original_display = __real_L_0001818AB710;
    desc.ui.original_set_viewport = L_0001818A8250;
    desc.ui.command_playback = UINT64_C(0x180DBD830);
    desc.ui.interpreter = UINT64_C(0x180DB5790);
    desc.ui.original_command_playback = __real_L_000180DBD830;
    desc.ui.flash_render_slot = UINT64_C(0x181DB58B8);
    desc.ui.playback = UINT64_C(0x180E8C770);
    desc.ui.original_playback = __real_L_000180E8C770;
    desc.glyph.select_return = UINT64_C(0x181849CE3);
    desc.glyph.address[0] = UINT64_C(0x1818F95E0);
    desc.glyph.bytes[0] = 0x1EA;
    desc.glyph.signature[0] = UINT64_C(0xEC5EC6C6558C1171);
    desc.glyph.original[0] = __real_L_0001818F95E0;
    desc.glyph.address[1] = UINT64_C(0x1818482E0);
    desc.glyph.bytes[1] = 0x21F;
    desc.glyph.signature[1] = UINT64_C(0x916496A0F0ACA1A8);
    desc.glyph.original[1] = __real_L_0001818482E0;
    desc.glyph.address[2] = UINT64_C(0x181848140);
    desc.glyph.bytes[2] = 0x192;
    desc.glyph.signature[2] = UINT64_C(0x480F5B02E7A4AB1F);
    desc.glyph.original[2] = __real_L_000181848140;
    return &desc;
}
