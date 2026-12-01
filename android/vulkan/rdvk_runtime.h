#pragma once
#include <vulkan/vulkan.h>
#include "cpu64.h"

/* Set once before starting guest threads. The selected Vulkan loader stays alive. */
int prey_rdvk_configure(PFN_vkGetInstanceProcAddr get, uint32_t width, uint32_t height);
int prey_rdvk_import(CPU *cpu, const char *dll, const char *name);
int prey_rdvk_dispatch(CPU *cpu, uint64_t target);
