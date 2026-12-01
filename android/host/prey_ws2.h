#pragma once
#include "cpu64.h"

/* Guest call target returned by WSAIoctl(SIO_GET_EXTENSION_FUNCTION_POINTER)
 * for WSAID_CONNECTEX. Not an image address and not an import slot. */
#define PREY_CONNECTEX_SENTINEL UINT64_C(0xE5ED8000)

int prey_ws2_import(CPU *c, const char *dll, const char *name);
void prey_ws2_connectex(CPU *c);
