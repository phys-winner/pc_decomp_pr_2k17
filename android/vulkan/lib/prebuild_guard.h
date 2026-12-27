/* A recipe that crashes the driver's compiler must not do it again at every start of the game.
 *
 * Each thread that builds pipelines in advance writes the hash of its recipe into a small file before the driver call and
 * clears it afterwards; what the page cache holds outlives the process.  open() reads what the last run left:
 *   the thread itself crashed          its recipe is never built in advance again
 *   another crash, or a killed app     nobody knows: the second time the same recipe is met it is left out as well,
 *                                      until the game itself has built it without trouble. That way back is open once:
 *                                      left out again it stays out, or kills and new tries could take turns for ever
 * Two starts in a row whose crash was in such a thread switch the prebuild off. A crash elsewhere during a build is mostly
 * the game's and does not count there; but a driver may die in a thread of its own, so six of them in a row do.
 * A driver can also take the whole phone down. Then no signal handler ran and the marks may never have reached the storage:
 * no recipe is blamed, but the second time switches the prebuild off (working()).  All this belongs to one `scope` (driver
 * version, recipe lists, shader library): another one starts with an empty file.  No Vulkan calls. */
#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <unistd.h>

namespace rdvk::prebuild_guard {
inline constexpr unsigned SLOTS = 4, LISTED = 64, OTHERS = 6;
inline constexpr uint32_t OTHER_THREAD = 100;
inline constexpr uint32_t CRASHED = 1, FORGIVEN = 2;
struct File {
    char magic[8];
    uint64_t scope;
    uint32_t crashes, count;      /* starts in a row that crashed; entries of list */
    uint32_t crash;               /* written by the signal handler: 1 + slot of the thread, or OTHER_THREAD */
    uint32_t others;              /* starts in a row that crashed elsewhere while something was built */
    uint64_t slot[SLOTS];         /* the recipe in work, 0: none */
    struct { uint64_t recipe; uint32_t points, crashed; } list[LISTED];   /* left out from 2 points on; crashed: CRASHED | FORGIVEN */
    uint64_t building;            /* unix time at which the prebuild began to build, 0: it rests or is done */
    uint32_t restarts, unused;    /* times the phone went down with a prebuild since the last one that reached its end */
};
static_assert(sizeof(File) == 48 + 8 * SLOTS + 16 * LISTED);
struct Guard {
    std::mutex mutex;
    File file{};
    int fd = -1;
    std::atomic<int> thread[SLOTS]{};
    std::atomic<bool> unsynced{false};  /* open() held something against a recipe */
    std::atomic<bool> unsaved{false};   /* forgiven() changed the list in memory */
    std::mutex note;                    /* working(): threads of the prebuild only, it is held over a sync */
    unsigned at_work = 0;
    bool stored = false;                /* the storage has the note */
    bool left = false;                  /* leave() */
};
inline Guard guard;

inline void store(size_t at, const void* data, size_t bytes) {
    if (guard.fd >= 0 && pwrite(guard.fd, data, bytes, off_t(at)) != ssize_t(bytes)) { /* best effort */ }
}

/* The entry of a recipe. A full list gives up one that went through since, else the one with the least against it; a
 * recipe that crashed the driver stays. Null: 64 of those. Under the lock. */
inline auto entry_for(uint64_t recipe) -> decltype(&guard.file.list[0]) {
    File& f = guard.file;
    for (unsigned i = 0; i < f.count; ++i) if (f.list[i].recipe == recipe) return &f.list[i];
    auto* e = f.count < LISTED ? &f.list[f.count++] : nullptr;
    if (!e) for (auto& old : f.list) if (!(old.crashed & CRASHED) && (!e || old.points * 2 + old.crashed < e->points * 2 + e->crashed)) e = &old;
    if (e) *e = {recipe, 0, 0};
    return e;
}

inline bool off_locked() { return guard.file.crashes >= 2 || guard.file.others >= OTHERS || guard.file.restarts >= 2; }

/* Unix time at which this phone was started. */
inline uint64_t booted_at() {
    timespec now{}, up{};
    clock_gettime(CLOCK_REALTIME, &now);
    clock_gettime(CLOCK_BOOTTIME, &up);
    return uint64_t(now.tv_sec - up.tv_sec);
}

/* Once, before any thread builds. */
inline void open(const std::string& path, uint64_t scope, uint64_t booted = booted_at()) {
    std::lock_guard lock(guard.mutex);
    File& f = guard.file;
    guard.fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (guard.fd < 0 || read(guard.fd, &f, sizeof f) != ssize_t(sizeof f) || memcmp(f.magic, "RDVKPG01", 8) || f.scope != scope || f.count > LISTED) {
        f = File{};
        memcpy(f.magic, "RDVKPG01", 8);
        f.scope = scope;
    }
    /* The phone was started again within the hour after a prebuild began that neither ended nor crashed. The marks are from
     * the last time the system wrote the file, most likely of recipes that went through since. */
    const bool fell = !f.crash && f.building && booted > f.building && booted - f.building < 3600;
    /* The app ended there and the phone went on: two falls count only one after the other. Once off it stays off. */
    if (f.building && booted <= f.building && f.restarts < 2) f.restarts = 0;
    f.building = 0;
    if (fell) {
        ++f.restarts;
        memset(f.slot, 0, sizeof f.slot);
        guard.unsynced = true;
    }
    bool working = false;
    uint64_t scored[SLOTS] = {};
    for (unsigned k = 0; k < SLOTS; ++k) {
        const uint64_t recipe = f.slot[k];
        f.slot[k] = 0;
        if (!recipe) continue;
        working = true;
        const bool own = f.crash == 1 + k;
        if (f.crash && f.crash != OTHER_THREAD && !own) continue;   /* the guilty one is known */
        if (!own && std::find(scored, scored + k, recipe) != scored + k) continue;   /* two threads, one end */
        scored[k] = recipe;
        auto* e = entry_for(recipe);
        if (!e) { if (own) f.crashes = 2; continue; }
        e->points += own ? 2 : 1;
        if (own) e->crashed |= CRASHED;
        guard.unsynced = true;
    }
    if (!fell && !off_locked()) {
        if (!f.crash) f.crashes = f.others = 0;
        else if (f.crash != OTHER_THREAD) ++f.crashes;
        else f.others += working;
    }
    f.crash = 0;
    store(0, &f, sizeof f);
}
/* What a crash taught must outlast a power cut or a phone that restarts itself: at most one sync a start, none after a
 * normal end, on a thread that nobody waits for (it can take seconds). The marks around each recipe have none: about 2000
 * syncs in a prebuild would hold up all other writes. working() has the only other one. */
inline void sync() { if (guard.unsynced.exchange(false) && guard.fd >= 0 && fdatasync(guard.fd)) { /* best effort */ } }
/* A thread of the prebuild begins to build (now: unix time) or rests while the player plays, or is done (0). The first one to
 * begin waits until the storage has the note, and the others with it: a phone that goes down in the first recipe must leave
 * it. So one sync for each stretch of work, none in play (`play`: the system writes the note within half a minute).
 * Worker 3 is the warm list's thread: it builds the same recipes, as soon as the game has their shaders. */
inline void working(unsigned worker, uint64_t now, bool play = false) {
    std::lock_guard lock(guard.note);
    const unsigned before = guard.at_work;
    guard.at_work = now && !guard.left ? before | 1u << worker : before & ~(1u << worker);
    if (!before != !guard.at_work) {
        store(offsetof(File, building), &now, 8);
        guard.stored = false;
    }
    if (!now || play || !guard.at_work || guard.stored) return;
    guard.stored = true;
    if (guard.fd >= 0 && fdatasync(guard.fd)) { /* best effort */ }
}
/* The game ends by itself, and the player may switch the phone off next: no note from here on, though the threads build until
 * the process is gone. In the background they rest (library_jobs). */
inline void leave() {
    std::lock_guard lock(guard.note);
    const uint64_t none = 0;
    guard.left = true;
    guard.at_work = 0;
    store(offsetof(File, building), &none, 8);
}
inline bool off() { std::lock_guard lock(guard.mutex); return off_locked(); }

/* The whole list went through: the crashes before it were not the driver's end. */
inline void finished() {
    {
        std::lock_guard lock(guard.mutex);
        if (off_locked()) return;
        guard.file.crashes = guard.file.others = guard.file.restarts = 0;
    }   /* forgive() on the render thread must not wait for the storage */
    const uint32_t none = 0;
    store(offsetof(File, crashes), &none, 4);
    store(offsetof(File, others), &none, 4);
    store(offsetof(File, restarts), &none, 4);
}

/* 0: build it; 1: it crashed the driver; 2: the app ended twice in it. */
inline int skip(uint64_t recipe) {
    std::lock_guard lock(guard.mutex);
    for (unsigned i = 0; i < guard.file.count; ++i)
        if (guard.file.list[i].recipe == recipe && guard.file.list[i].points >= 2) return guard.file.list[i].crashed & CRASHED ? 1 : 2;
    return 0;
}
inline bool any() { std::lock_guard lock(guard.mutex); return guard.file.count != 0; }

/* The game built this recipe itself (a draw, a dispatch): only a kill was held against it, and that was chance. The next
 * start builds it in advance again. On the render thread, so in memory only; save_forgiven() writes it. */
inline bool forgive(uint64_t recipe) {
    std::lock_guard lock(guard.mutex);
    for (unsigned i = 0; i < guard.file.count; ++i) {
        auto& entry = guard.file.list[i];
        if (entry.recipe != recipe || entry.points < 2 || entry.crashed) continue;
        entry.points = 0;
        entry.crashed = FORGIVEN;
        guard.unsaved = true;
        return true;
    }
    return false;
}
inline void save_forgiven() {
    if (!guard.unsaved.exchange(false)) return;
    decltype(File::list) list;
    { std::lock_guard lock(guard.mutex); memcpy(&list, &guard.file.list, sizeof list); }
    for (unsigned i = 0; i < LISTED; ++i)
        if (list[i].crashed == FORGIVEN && !list[i].points) store(offsetof(File, list) + sizeof list[0] * i, &list[i], sizeof list[0]);
}

/* Around everything a recipe asks of the driver: its shader modules, the pipeline, their release. One at a time per slot. */
struct Mark {
    unsigned slot;
    uint64_t recipe;
    Mark(unsigned slot, uint64_t recipe, int thread) : slot(slot), recipe(recipe) {
        guard.thread[slot] = thread;
        store(offsetof(File, slot) + 8 * slot, &recipe, 8);
    }
    Mark(const Mark&) = delete;
    ~Mark() {
        const uint64_t none = 0;
        store(offsetof(File, slot) + 8 * slot, &none, 8);
        guard.thread[slot] = 0;
        std::unique_lock lock(guard.mutex);   /* it went through: the app ended in it by chance */
        for (unsigned i = 0; i < guard.file.count; ++i) {
            if (guard.file.list[i].recipe != recipe || !guard.file.list[i].points) continue;
            guard.file.list[i].points = 0;
            const auto entry = guard.file.list[i];
            lock.unlock();   /* forgive() on the render thread must not wait for the storage */
            store(offsetof(File, list) + sizeof entry * i, &entry, sizeof entry);
            break;
        }
    }
};

/* In the signal handler: async-signal-safe. */
inline void crashed(int thread) {
    uint32_t who = OTHER_THREAD;
    for (unsigned k = 0; k < SLOTS; ++k) if (guard.thread[k].load(std::memory_order_relaxed) == thread) who = 1 + k;
    store(offsetof(File, crash), &who, 4);
}
}  // namespace rdvk::prebuild_guard
