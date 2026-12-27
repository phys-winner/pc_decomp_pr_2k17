#pragma once
#include <dlfcn.h>
namespace rdvk {
/* cores: 0 the little ones, 1 those of the render thread, 2 all but the fastest, as the game's job workers. */
inline void native_worker(const char *name, int cores = 0) {
    using Apply = void (*)(const char *, int);
    static auto apply = reinterpret_cast<Apply>(dlsym(RTLD_DEFAULT, "prey_sched_native_worker"));
    if (apply) apply(name, cores);
}
}
