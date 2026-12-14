#pragma once
#include <dlfcn.h>
namespace rdvk {
inline void native_worker(const char *name, bool foreground = false) {
    using Apply = void (*)(const char *, int);
    static auto apply = reinterpret_cast<Apply>(dlsym(RTLD_DEFAULT, "prey_sched_native_worker"));
    if (apply) apply(name, foreground);
}
}
