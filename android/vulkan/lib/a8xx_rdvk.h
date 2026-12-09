/* Fixed Adreno 8xx policy. A set debug.prey.* prop wins. */
#pragma once
#include "../a8xx_compat.h"
#include <cstdlib>
#include <string>
extern "C" int rdvk_gpu_is_adreno8xx(void);

namespace rdvk {
std::string property(const char *name);
inline int a8xx_device_now() {
    if (property("debug.prey.force_a8xx") == "1") return 1;
    return rdvk_gpu_is_adreno8xx();
}
/* 1 when the named prop is non-empty (caller keeps the prop's own meaning). */
inline int a8xx_prop_set(const char *name) { return !property(name).empty(); }

inline int a8xx_map_wait(const char *prop_name) {
    std::string prop = property(prop_name);
    if (!prop.empty()) return prop == "1";
    return 0;
}
inline int a8xx_fold_clear() {
    std::string prop = property("debug.prey.rdvk_foldclear");
    if (!prop.empty()) return prop != "0";
    return !a8xx_device_now();
}
inline int a8xx_bigpad() {
    std::string prop = property("debug.prey.rdvk_bigpad");
    if (!prop.empty()) {
        int v = atoi(prop.c_str());
        if (v < 0) v = 0;
        if (v > 16) v = 16;
        return v;
    }
    if (a8xx_device_now()) return 0;
    return 5;
}
/* 1 = use the FP16 EASU shader when the device has shaderFloat16. */
inline int a8xx_fsr_half(int shader_float16) {
    std::string prop = property("debug.prey.fsr_half");
    if (!prop.empty()) return shader_float16 && prop != "0";
    if (a8xx_device_now()) return 0;
    return shader_float16 ? 1 : 0;
}
/* Diagnostics are opt-in through the debug property only. */
inline int a8xx_gpu_diagnostics() {
    return property("debug.prey.rdvk_selftest") == "1";
}
}
