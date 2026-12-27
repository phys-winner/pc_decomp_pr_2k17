/* Stability guards of the native device (stability.cpp): safe mode across launches, the crash
 * report, driver serialization and the fallback logs.  Ideas from the external ports collected in
 * external-theories (T02, T05, T10); the implementation is ours. */
#pragma once
#include <cstdint>
#include "vk.h"

namespace rdvk {
/* Reads files/rdvk-guard.txt and installs the crash report without changing the backend. */
int guard_init();
/* 0 normal; 1 after one crashed session: driver compiler calls serialized on every GPU. */
int guard_level();
/* STOP of the library: counts as a crash of the native renderer. */
void guard_fatal();
void guard_clean_exit();
/* Once per present: a long stable session resets the crash counter. */
void guard_present(uint64_t frames);
/* One mutex around the driver calls that run its shader compiler (PowerVR is not thread safe). */
void serialize_driver(const char* reason);
/* A compile on any thread stops the render thread at its next pass: workers must hold back. */
bool driver_serialized();
/* First occurrence of a key, for fallback logs. */
bool first_time(const char* key);
/* Logs (once per format and usage) features the driver lacks for an image or vertex format. */
void check_image_format(VkFormat format, VkImageUsageFlags usage);
void check_vertex_format(VkFormat format);
}  // namespace rdvk
