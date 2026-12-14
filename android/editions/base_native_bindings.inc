/* Base native kernels: bind retail addresses and raw fallbacks at compile time. */
extern void L_00018036FA20(CPU *);
extern void L_0001810826D0(CPU *);
extern void L_000180A94700(CPU *);
extern void L_0001802423CD(CPU *);
extern void L_000180242615(CPU *);
extern void L_0001802426E5(CPU *);
extern void L_000180242BA6(CPU *);
extern void L_000181AD10CC(CPU *);
extern void L_000181AD1719(CPU *);
extern void R_0001802413A0(CPU *) __attribute__((weak));
extern void L_00018023CFC8(CPU *);
extern void L_00018023D154(CPU *);
extern void L_000180F373B0(CPU *);
extern void L_000180C4FEE0(CPU *);
extern void L_000180661AB0(CPU *);
extern void L_000181B68450(CPU *);
extern void L_000181B67E80(CPU *);
extern void __real_L_000180E68A40(CPU *);
extern void L_000180E68F10(CPU *);
extern void L_000180E6A570(CPU *);
extern void __real_L_0001819E2FC0(CPU *);
extern void L_0001802FC410(CPU *);
extern void L_0001809D6350(CPU *);
extern void L_0001819661D0(CPU *);
extern void L_000181871A20(CPU *);
extern void L_000181395FF0(CPU *);
extern void L_0001819209E0(CPU *);
extern void L_000180E8EE30(CPU *);
extern void L_000180E8F040(CPU *);
extern void L_000180D36C80(CPU *);
static const PreyEditionDesc prey_base_native_edition = {
    .addresses={
#include "base_addresses.inc"
    },
    .offsets={
#include "base_offsets.inc"
    },
    .originals={
        .subtract_vector_elements=L_00018036FA20,
        .vector_copy=L_0001810826D0,
        .format_job_name=L_000180A94700,
        .raster_rows=L_0001802423CD,
        .raster_rows_epilogue=L_000180242615,
        .dilate_coverage=L_0001802426E5,
        .dilate_coverage_epilogue=L_000180242BA6,
        .audio_limiter=L_000181AD10CC,
        .audio_limiter_epilogue=L_000181AD1719,
        .raster_region=R_0001802413A0,
        .paint_spans=L_00018023CFC8,
        .paint_spans_epilogue=L_00018023D154,
        .render_depth=L_000180F373B0,
        .fit_primitives=L_000180C4FEE0,
        .voxelize_geometry=L_000180661AB0,
        .twofish_block=L_000181B68450,
        .twofish_schedule=L_000181B67E80,
        .inflate_fast=__real_L_000180E68A40,
        .inflate=L_000180E68F10,
        .inflate_reset=L_000180E6A570,
        .set_voice_limit=__real_L_0001819E2FC0,
        .fscommand=L_0001802FC410,
        .force_feedback=L_0001809D6350,
        .movie_get_ascii=L_0001819661D0,
        .movie_argument=L_000181871A20,
        .options_dropdown=L_000181395FF0,
        .movie_open=L_0001819209E0,
        .movie_destroy=L_000180E8EE30,
        .movie_read=L_000180E8F040,
        .lua_protected_call=L_000180D36C80,
    }
};
