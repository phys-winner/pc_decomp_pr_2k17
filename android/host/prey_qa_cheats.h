#pragma once
#include <stddef.h>

/* Reads debug.prey.qa_* once. Appends -devmode and +map only when those props are set.
 * command_line and full_command_line are the Win64 buffers filled before the engine starts. */
void prey_qa_cheats_init(char *command_line, size_t command_cap, char *full_command_line, size_t full_cap);
/* A level load should run the console cheats again. CVars do not all survive a load. */
void prey_qa_cheats_on_load(void);
enum QaLoadAction { QA_LOAD_NONE, QA_QUICKLOAD, QA_RELOAD };
enum QaLoadAction prey_qa_cheats_take_load(void);
int prey_qa_cheats_waiting(void);
/* Next console line that may run now, or NULL. inventory_ready gates i_giveitem and i_giveequipmentpack. */
const char *prey_qa_cheats_take(int inventory_ready);

/* Poll/drain the launch-gated live queue. Called only with a live player. */
const char *prey_qa_live_take(void);
