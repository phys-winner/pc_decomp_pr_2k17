#pragma once
#include "cpu64.h"

int prey_platform_import(CPU *c, const char *dll, const char *name);
int prey_slist_fast_pop(CPU *c);
int prey_slist_fast_push(CPU *c);
int prey_export_extra(const char *module, const char *name);
/* Native AAudio Wwise sink (prey_aaudio_sink.c), the only audio output.
 * create replaces the CAkSinkXAudio2 creator 0x181A52010 and returns 1 when
 * rax is the result; dispatch handles the sink's vtable sentinels (the
 * dispatcher pops the guest return address). No XAudio2, MMDevice or
 * DirectSound class is emulated: CoCreateInstance reports them unregistered. */
int prey_aasink_create(CPU *c);
int prey_aasink_dispatch(CPU *c, uint64_t target);
int prey_gfx_dispatch(CPU *c, uint64_t target);   /* prey_menu_flat.c: memory movies */
void prey_aasink_pause(int paused);
void prey_version_self_test(void);
void prey_wsa_self_test(void);
void prey_volume_self_test(void);
void prey_wow64_self_test(void);
void prey_locale_self_test(void);
void prey_profile_self_test(void);
void prey_wide_self_test(void);
/* The launcher's renderer failure policy (prey_platform.c): init after the launcher's environment is set,
 * failed when the selected renderer did not start or its device was lost (does not return). */
void prey_renderer_failure_init(void);
_Noreturn void prey_renderer_failed(const char *reason, int device_lost);
