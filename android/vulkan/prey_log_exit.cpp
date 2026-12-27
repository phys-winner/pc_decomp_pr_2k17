/* RDVK is linked separately and can run without the game host. Resolve the
 * optional global host hook at load time, never from a fatal signal handler. */
#include <atomic>
#include <signal.h>

extern "C" void prey_log_drain(int) __attribute__((weak, visibility("default")));
extern "C" [[noreturn]] void __real__Exit(int);
extern "C" [[noreturn]] void __wrap__Exit(int code) {
    if (prey_log_drain) prey_log_drain(2000);
    __real__Exit(code);
}

/* stability.cpp installs one SA_SIGINFO callback for all its fatal signals.
 * Drain before that callback can chain to the VM, guest handler or raise().
 * The crash mark of the next start goes first: Android may kill the app while the log drains.
 * Keep the original siginfo, context, flags, mask and saved dispositions.
 * Restoring the previous action passes no old-action pointer. */
namespace rdvk { void crash_mark(); }
using Handler = void (*)(int, siginfo_t*, void*);
static std::atomic<Handler> fatal;
static_assert(decltype(fatal)::is_always_lock_free);
static void drain_then_report(int sig, siginfo_t* info, void* context) {
    rdvk::crash_mark();
    prey_log_drain(1000);
    fatal.load()(sig, info, context);
}

extern "C" int __real_sigaction(int, const struct sigaction*, struct sigaction*);
extern "C" int __wrap_sigaction(int sig, const struct sigaction* action, struct sigaction* old) {
    if (prey_log_drain && action && old && (action->sa_flags & SA_SIGINFO) &&
        (action->sa_flags & SA_ONSTACK) && action->sa_sigaction) {
        struct sigaction wrapped = *action;
        fatal.store(action->sa_sigaction);
        wrapped.sa_sigaction = drain_then_report;
        return __real_sigaction(sig, &wrapped, old);
    }
    return __real_sigaction(sig, action, old);
}
