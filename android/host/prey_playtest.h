#pragma once
#include <stdint.h>
#include <pthread.h>

void prey_pt_start(void);
void prey_pt_flush_stall(void);
void prey_pt_event(const char *kind, const char *detail);
void prey_pt_world_frame(void);
void prey_pt_role(unsigned role, pthread_t thread);
void prey_pt_present(uint64_t ns, uint64_t serial);
void prey_pt_work(uint32_t kind, uint64_t ns);
void prey_pt_gpu_time(uint64_t serial, uint64_t ns);
void prey_pt_pak(uint64_t bytes, uint64_t ns);
/* Path opened or pak-read during the open present gap. dur_ns 0 is an open.
 * No allocation. debug.prey.hitchfiles=0 turns this and world labels off. */
void prey_pt_note_file(const char *path, uint64_t dur_ns);
/* fread on a pack by the calling thread; time it only when prey_pt_fread_on(). */
int prey_pt_fread_on(void);
void prey_pt_fread(const char *pack, uint64_t bytes, uint64_t ns);
void prey_pt_world_label(const char *label);
uint64_t prey_pt_now(void);
void prey_present_serial(uint64_t serial);
int prey_ui_mode(void);
int prey_pt_in_gameplay(void);
