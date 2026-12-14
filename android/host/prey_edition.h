#pragma once
#include "cpu64.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PREY_EDITION_ABI 9u
#define PREY_FEATURE_FOCUS 1u
#define PREY_FEATURE_SCOPE 2u
typedef void (*PreyGuestFn)(CPU *);
typedef struct { uint64_t va; PreyGuestFn fn; } PreyDispatchEntry;
typedef struct { uint64_t slot; const char *dll, *name; } PreyImport;

/* Guest addresses belong to an edition, even when the host ABI is shared. */
typedef struct {
    uint64_t voice_limit;
    uint64_t job_name_format;
    uint64_t occlusion_context;
    uint64_t float_one;
    uint64_t float_negative_one;
    uint64_t float_two;
    uint64_t float_half;
    uint64_t raster_x_start;
    uint64_t raster_x_step;
    uint64_t dilation_mask_first;
    uint64_t dilation_mask_second;
    uint64_t dilation_mask_third;
    uint64_t dilation_mask_fourth;
    uint64_t dilation_mask_fifth;
    uint64_t dilation_mask_sixth;
    uint64_t dilation_mask_seventh;
    uint64_t limiter_coefficient;
    uint64_t limiter_secondary_coefficient;
    uint64_t limiter_double_mask;
    uint64_t raster_test_increment;
    uint64_t dilation_test_mask;
    uint64_t primitive_fit_globals;
    uint64_t inflate_bad_distance;
    uint64_t inflate_bad_code;
    uint64_t inflate_distance_too_far;
    uint64_t mooncrash_menu_command;
    uint64_t network;
    uint64_t audio_bank;
    uint64_t audio_bank_critical_section;
    uint64_t audio_io_thread;
    uint64_t audio_device_list;
    uint64_t lua_protected_call;
    uint64_t movie_open;
    uint64_t movie_read;
    uint64_t movie_destroy;
    uint64_t movie_get_ascii;
    uint64_t options_dropdown;
    uint64_t fscommand;
    uint64_t force_feedback;
    uint64_t audio_sink_vtable, audio_frames, audio_rate, audio_refills;
    uint64_t audio_process_event, audio_last_api, movie_file_vtable;
    uint64_t game, actions, ark_game, environment, renderer, console, system;
    uint64_t equipment_can_select, select_ability, set_dev_mode, is_dev_mode;
    uint64_t render_preset, render_mode, render_enabled, engine_3d;
    uint64_t cvar_allowlist, steam_context, steam_context_filler;
    uint64_t native_vector_copy, native_format_job_name;
    uint64_t lua_jump_return, lua_saved_rip, lua_recovery_rip;
    uint64_t bank_base_vtable, bank_live_vtable, bank_wait, bank_thread;
    uint64_t settings_system;
    uint64_t native_subtract_vector_elements;
    uint64_t native_merge_entry, native_merge_rip;
    uint64_t render_wait_return, main_wait_return;
    uint64_t native_twofish_block, native_inflate_fast;
    uint64_t loading_wait_return, occlusion_wait_return;
    uint64_t occlusion_grid, occlusion_object, occlusion_first, occlusion_second;
    uint64_t occlusion_paint_first, occlusion_paint_second, occlusion_paint_box;
    uint64_t audio_reset_stub, audio_reset_return, audio_replace, audio_replace_return;
    uint64_t cull_owner, render_device, guest_code_end;
    uint64_t sized_free_thunk, sized_free_target;
} PreyEditionAddresses;

typedef struct {
    uint32_t lua_state, lua_previous, lua_status, lua_frame;
    uint32_t lua_jump_buffer, lua_saved_rsp, lua_state_jump;
    uint32_t bank_wake, bank_count, bank_completion_event;
    uint32_t cry_pak_slot_bias;
    uint32_t game_framework, framework_local_actor, framework_map_command;
    uint32_t console_system, system_is_dev, ark_inventory_service, inventory_service_ready;
    uint32_t options_page, player_components, focus_controller, player_equipment;
    uint32_t render_flush_flag, render_quit;
    uint32_t focus_select_action, focus_cancel_action;
} PreyEditionOffsets;

typedef struct {
    PreyGuestFn subtract_vector_elements;
    PreyGuestFn vector_copy;
    PreyGuestFn format_job_name;
    PreyGuestFn raster_rows;
    PreyGuestFn raster_rows_epilogue;
    PreyGuestFn dilate_coverage;
    PreyGuestFn dilate_coverage_epilogue;
    PreyGuestFn audio_limiter;
    PreyGuestFn audio_limiter_epilogue;
    PreyGuestFn raster_region;
    PreyGuestFn paint_spans;
    PreyGuestFn paint_spans_epilogue;
    PreyGuestFn render_depth;
    PreyGuestFn fit_primitives;
    PreyGuestFn voxelize_geometry;
    PreyGuestFn twofish_block;
    PreyGuestFn twofish_schedule;
    PreyGuestFn inflate_fast;
    PreyGuestFn inflate;
    PreyGuestFn inflate_reset;
    PreyGuestFn set_voice_limit;
    PreyGuestFn fscommand;
    PreyGuestFn force_feedback;
    PreyGuestFn movie_get_ascii;
    PreyGuestFn movie_argument;
    PreyGuestFn options_dropdown;
    PreyGuestFn movie_open;
    PreyGuestFn movie_destroy;
    PreyGuestFn movie_read;
    PreyGuestFn lua_protected_call;
} PreyEditionOriginals;

typedef struct {
    uint32_t abi, struct_bytes;
    const char *id, *dll_sha256;
    uint64_t image_base, entry_main;
    uint32_t image_bytes, dll_entry_rva;
    const unsigned char *entry_prologue;
    size_t entry_prologue_bytes;
    const PreyDispatchEntry *dispatch_table;
    uint32_t dispatch_count;
    const PreyImport *imports;
    uint32_t import_count;
    const uint64_t *hosted;
    size_t hosted_count;
    PreyGuestFn (*lookup_original)(uint64_t);
    PreyGuestFn (*switch_block)(uint64_t);
    PreyGuestFn (*extra_block)(uint64_t);
    void (*switch_self_test)(void);
    PreyEditionAddresses addresses;
    PreyEditionOffsets offsets;
    const char *relaunch_command, *relaunch_dialog;
    const char *const *intentionally_absent; /* NULL-terminated diagnostic field names. */
    uint32_t features;
    PreyEditionOriginals originals;
    PreyGuestFn (*native_block)(uint64_t); /* Bound once; base kernels live beside their lift. */
    struct {
        uint64_t vtable, set_viewport, get_viewport, display;
        uint64_t flash_render_slot, playback, command_playback, interpreter;
        PreyGuestFn original_display, original_set_viewport, original_playback, original_command_playback;
    } ui;
    struct {
        /* PrepareGlyphParams, CreateBatchPackage wrapper, ValidateBatchPackage. */
        uint64_t address[3], signature[3], select_return;
        uint32_t bytes[3];
        PreyGuestFn original[3];
    } glyph;
} PreyEditionDesc;

/* Loaded once before guest threads start; never unload an edition with cached targets. */
const PreyEditionDesc *prey_edition_get(void); /* edition library export, resolved with dlsym */
extern const PreyEditionDesc *prey_active_edition;
const char *prey_edition_select(void);
void prey_edition_load(void);
const char *prey_edition_prepare_root(const char *game_root);
extern int prey_is_whiplash; /* Bound once before guest threads start. */
static inline int prey_edition_is_base(void) { return !prey_is_whiplash; }
static inline const PreyEditionDesc *prey_edition(void) { return prey_active_edition; }
static inline PreyGuestFn prey_edition_original(uint64_t va) {
    return prey_active_edition->lookup_original(va);
}
