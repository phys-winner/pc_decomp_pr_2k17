#pragma once
#include "cpu64.h"
#include "../app/host_api.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Configure before creating guest windows. The API and its callbacks outlive
 * every HWND and acquired surface reference. This adapter owns event polling.
 * Replacement requires no live surface HWND or active adapter operation. */
enum { PREY_PROMPT_ATTRACT=1, PREY_PROMPT_POST_LOAD=2 };
unsigned prey_any_key_prompts(void);
void prey_any_key_prompt_state(unsigned prompt,int open);
void win64_window_configure(const FrostpunkAndroidHost *host);
/* USER32 handler; the parent import dispatcher alone pops the return address. */
int win64_window_call(CPU *cpu,const char *name);
int win64_window_fast_peek(CPU *cpu);
/* SHELL32's void DragAcceptFiles delegate; stores WS_EX_ACCEPTFILES only.
 * No Android file-drop delivery backend is provided. CPU/RSP are preserved. */
void win64_window_drag_accept_files(CPU *cpu);
/* A successful acquire owns a real Android window reference until release. */
ANativeWindow *win64_window_acquire(uint64_t hwnd,uint64_t *generation);
void win64_window_release(ANativeWindow *window);
/* DirectInput reads the same native pump: focused=1, unfocused=0, invalid=-1.
 * Valid HWNDs copy 256 Set-1/DIK key bytes; invalid HWNDs leave output intact. */
int win64_window_input_snapshot(uint64_t hwnd,uint8_t keys[256]);
/* Relative mouse since the previous snapshot. Same focus contract as the keys. */
int win64_window_mouse_snapshot(uint64_t hwnd,int32_t axes[3],uint8_t buttons[8]);
/* One DirectInput edge. `sequence` is the process-wide monotonic id. */
typedef struct { uint32_t ofs,data,time,sequence; } win64_input_edge;
uint32_t win64_window_input_sequence(void);
/* Test and host entry for a Set-1/DIK transition. Repeats of the same level are dropped. */
void win64_window_record_scan(unsigned index,int down);
/* Copy edges newer than *cursor for one device class. NULL out queries the count.
 * A full device buffer reports overflow and keeps the newest `limit` edges.
 * peek leaves *cursor unchanged. Returns the number of edges produced. */
int win64_window_read_edges(int mouse,uint32_t *cursor,uint32_t limit,win64_input_edge *out,uint32_t capacity,int peek,int *overflow);
/* Synthetic taps wait for delivery and a subsequent complete Game::Update, never screen rendering. */
uint64_t win64_window_ui_begin(void);
void win64_window_ui_end(uint64_t epoch);
int frostpunk_android_touch_ready(uint32_t ticket);
void win64_window_ime_key(uint32_t key,uint32_t scan);
/* ABI/headless checks only. The standalone fixture tests guest callbacks. */
void win64_window_self_test(void);
/* RegisterClassA / LoadIconA / LoadCursorA / GetStockObject on the import chain. */
void win64_window_ansi_self_test(void);
#ifdef __cplusplus
}
#endif
