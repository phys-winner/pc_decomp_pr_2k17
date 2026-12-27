#pragma once
/* The first picture that never comes (present.cpp). Plain C++, tests/test_black_screen.py runs it. */
#include <cstdint>
#ifdef __ANDROID__
#include <dlfcn.h>
#endif

namespace rdvk {
/* Counts the time in which pictures could be shown and none was: between presents that have a window with the game
 * in front. Behind another app or without a window nothing counts, and one step counts at most 2.5 s (an acquire
 * waits up to 2 s; a longer gap is the game loading). */
struct StartWatch {
    static constexpr uint64_t STEP = 2500000000ull, LIMIT = 20000000000ull;
    uint64_t last = 0, without_picture = 0, epoch = 0;

    static uint64_t current_epoch() {
#ifdef __ANDROID__
        static auto get = reinterpret_cast<uint64_t (*)()>(dlsym(RTLD_DEFAULT, "prey_android_start_epoch"));
        if (get) return get();
#endif
        return 0;
    }

    /* At the end of each present before the first picture; true: it will not come. */
    bool step(uint64_t now, bool usable, uint64_t generation = current_epoch()) {
        if (generation != epoch) { epoch = generation; last = 0; }
        if (!usable) { last = 0; return false; }
        if (last) without_picture += now - last < STEP ? now - last : STEP;
        last = now;
        return without_picture > LIMIT;
    }
};
}
