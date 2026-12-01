#pragma once
#include "cpu64.h"

void prey_port_enter_game_thread(void);
void prey_port_first_frame(void);
void prey_port_world_frame(void);
void prey_port_pump(CPU *cpu);
unsigned prey_port_movie_value(unsigned selector);
/* AS2 Key.getAscii's third argument carries one source and ten capability bits. */
enum { HUD_CAPS_SELECTOR = 32768, HUD_CAPS_SOURCES = 10 };
int prey_port_hud_caps(unsigned packed);
int prey_port_movie_report(const char *command, const char *args);
void prey_port_weapon_cycle(int direction);
