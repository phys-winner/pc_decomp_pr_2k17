/* Stability guards of the native device.
 *
 * Safe mode across launches (external-theories T05 g, doom-port SafeMode.java; our variant):
 * files/rdvk-guard.txt counts native sessions that ended in a fatal signal or a STOP of this
 * library.  One such session -> the next launch serializes the driver's compiler calls on every
 * GPU (level 1), even after repeated crashes; the renderer never changes. Five minutes of
 * native frames reset the counter, and a new library build starts from zero.
 * debug.fp.rdvk_guard=0 disables the counter. LMK and swipe-away kills are not counted.
 *
 * Crash report (T10 c): a handler for fatal signals, chained in front of the app's crash marker,
 * writes one fixed raw record to a preopened rdvk-fault.raw. Native PC/LR and
 * library base are symbolized offline; no unwinding or loader/stdio locks in a handler.
 *
 * Driver serialization (T05 e, doom-port DM_GFX_PIPE_SERIAL): one mutex around the driver calls
 * that run its compiler.  The PowerVR DXT-48 driver crashed in PSCCompileToHw under vkCmdCopyImage
 * while loader threads recorded uploads. */
#include "stability.h"
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <fcntl.h>
#include <mutex>
#include <set>
#include <string>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#include "device.h"
#include "prebuild_guard.h"
#include "rdvk.h"

namespace rdvk {
namespace {
const char BUILD[] = __DATE__ " " __TIME__;
const int FATAL[] = {SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE, SIGTRAP};
int guard_fd = -1, fault_fd = -1;
uintptr_t fault_base;
int level = 0;
bool stable = false;
uint64_t start_ns = 0;
/* The marker the signal handler writes, prepared in advance (two slots: switched atomically). */
char crash_text[2][160];
size_t crash_len[2] = {0, 0};
std::atomic<int> crash_slot{0};
std::atomic<bool> handling{false};
struct sigaction previous[NSIG];

uint64_t now_ns() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec);
}

/* Async-signal-safe: pwrite and ftruncate. */
void write_guard(const char* text, size_t len) {
    if (guard_fd < 0 || !len) return;
    if (pwrite(guard_fd, text, len, 0) == ssize_t(len) && ftruncate(guard_fd, off_t(len))) { /* best effort */ }
}

void prepare_crash_text(unsigned crashes) {
    int slot = crash_slot.load() ^ 1;
    int n = snprintf(crash_text[slot], sizeof(crash_text[slot]), "crashes=%u build=%s state=crashed\n", crashes + 1, BUILD);
    crash_len[slot] = n > 0 ? size_t(n) : 0;
    crash_slot.store(slot);
}

void write_crash_marker() {
    int slot = crash_slot.load();
    write_guard(crash_text[slot], crash_len[slot]);
}

std::atomic<bool> marked{false};
}  // namespace

/* What the next start must know about a crash; async-signal-safe.  drain_then_report (prey_log_exit.cpp) calls it before
 * it waits for the log, on_fatal for a build without that wrapper.  The first thread that crashed counts. */
void crash_mark() {
    if (marked.exchange(true)) return;
    write_crash_marker();
    prebuild_guard::crashed(int(syscall(SYS_gettid)));
}

namespace {
/* Fixed little-endian uint64_t record (88 bytes): RDVKFLT1, signal,
 * si_code, address, native PC/LR/SP, library base, Linux TID, guard level,
 * reserved. A single write bypasses stderr even if another thread owns it. */
void on_fatal(int sig, siginfo_t* info, void* context) {
    crash_mark();
    if (!handling.exchange(true)) {
        uint64_t record[11] = {UINT64_C(0x31544c464b564452), uint64_t(sig)};
        record[2] = info ? uint64_t(int64_t(info->si_code)) : 0;
        record[3] = info ? uintptr_t(info->si_addr) : 0;
#if defined(__aarch64__)
        if (const auto* uc = static_cast<const ucontext_t*>(context)) {
            record[4] = uc->uc_mcontext.pc;
            record[5] = uc->uc_mcontext.regs[30];
            record[6] = uc->uc_mcontext.sp;
        }
#endif
        record[7] = fault_base;
        record[8] = uint64_t(syscall(SYS_gettid));
        record[9] = uint64_t(level);
        if (fault_fd >= 0) (void)write(fault_fd, record, sizeof record);
    }
    /* Preserve the original siginfo/ucontext for the guest raw record. Re-raising
     * first would replace the fault PC/address with the chaining machinery. */
    const auto& old = previous[sig];
    if (old.sa_handler != SIG_DFL && old.sa_handler != SIG_IGN) {
        if (old.sa_flags & SA_SIGINFO) old.sa_sigaction(sig, info, context);
        else old.sa_handler(sig);
        return;
    }
    sigaction(sig, &previous[sig], nullptr);
    raise(sig);
}

void install_crash_report() {
    std::string path = std::string(diagnostics_dir()) + "/rdvk-fault.raw";
    fault_fd = open(path.c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NONBLOCK, 0660);
    if (fault_fd < 0) log("RDVK_CRASH raw_open_failed");
    Dl_info native{};
    if (dladdr(reinterpret_cast<void*>(on_fatal), &native)) fault_base = reinterpret_cast<uintptr_t>(native.dli_fbase);
    struct sigaction action{};
    action.sa_sigaction = on_fatal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (int sig : FATAL) sigaction(sig, &action, &previous[sig]);
}

/* ---------------------------------------------------------------- driver serialization */
std::mutex& driver_mutex() {
    static std::mutex m;
    return m;
}
template <typename F> struct Serial;
template <typename R, typename... A> struct Serial<R (*)(A...)> {
    template <R (**Real)(A...)> static R call(A... a) {
        std::lock_guard<std::mutex> lock(driver_mutex());
        return (*Real)(a...);
    }
};
#define RDVK_SERIAL_LIST(X)                                                                                                   \
    X(vkCreateGraphicsPipelines) X(vkCreateComputePipelines) X(vkCreateShaderModule) X(vkCmdCopyImage) X(vkCmdBlitImage)     \
    X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdCopyBuffer) X(vkCmdClearColorImage)                          \
    X(vkCmdClearDepthStencilImage) X(vkCmdClearAttachments) X(vkCmdFillBuffer) X(vkCmdUpdateBuffer) X(vkCmdBeginRendering)
#define RDVK_SERIAL_SLOT(name) PFN_##name real_##name = nullptr;
RDVK_SERIAL_LIST(RDVK_SERIAL_SLOT)
#undef RDVK_SERIAL_SLOT
}  // namespace

int guard_init() {
    install_crash_report();
    start_ns = now_ns();
    if (property("debug.fp.rdvk_guard") == "0") {
        log("RDVK_GUARD disabled (debug.fp.rdvk_guard=0) crash_report=1");
        return 1;
    }
    std::string path = std::string(diagnostics_dir()) + "/rdvk-guard.txt";
    unsigned crashes = 0;
    if (FILE* f = fopen(path.c_str(), "r")) {
        char line[256] = {};
        if (fgets(line, sizeof(line), f)) {
            unsigned n = 0;
            const char* b = strstr(line, " build=");
            const char* e = b ? strstr(b, " state=") : nullptr;
            if (sscanf(line, "crashes=%u", &n) == 1 && b && e && size_t(e - b - 7) == strlen(BUILD) && !strncmp(b + 7, BUILD, strlen(BUILD)))
                crashes = n;
        }
        fclose(f);
    }
    // Retain the native backend in safe mode, even after repeated crashes.
    level = crashes >= 1 ? 1 : 0;
    guard_fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    char text[160];
    int n = snprintf(text, sizeof(text), "crashes=%u build=%s state=running\n", crashes, BUILD);
    if (n > 0) write_guard(text, size_t(n));
    prepare_crash_text(crashes);
    if (level) log("RDVK_SAFE_MODE level=1 crashes=%u: the previous native session crashed; driver compiler calls are serialized", crashes);
    log("RDVK_GUARD crashes=%u level=%d build=%s crash_report=1", crashes, level, BUILD);
    return 1;
}

int guard_level() { return level; }

void guard_fatal() { write_crash_marker(); }
void guard_clean_exit() {
    if (guard_fd < 0) return;
    char text[160];
    int n = snprintf(text, sizeof text, "crashes=0 build=%s state=clean\n", BUILD);
    if (n > 0) write_guard(text, size_t(n));
    fsync(guard_fd);
}

void guard_present(uint64_t frames) {
    if (stable || guard_fd < 0 || frames % 600 || frames < 6000 || now_ns() - start_ns < 300ull * 1000000000ull) return;
    stable = true;
    char text[160];
    int n = snprintf(text, sizeof(text), "crashes=0 build=%s state=stable\n", BUILD);
    if (n > 0) write_guard(text, size_t(n));
    prepare_crash_text(0);
    log("RDVK_GUARD stable: five minutes of native frames, crash counter reset");
}

static std::atomic<bool> serialized{false};
bool driver_serialized() { return serialized; }
void serialize_driver(const char* reason) {
    serialized = true;
#define RDVK_SERIAL_WRAP(name) \
    if (vk.name && !real_##name) { real_##name = vk.name; vk.name = &Serial<PFN_##name>::template call<&real_##name>; }
    RDVK_SERIAL_LIST(RDVK_SERIAL_WRAP)
#undef RDVK_SERIAL_WRAP
    log("RDVK_DRIVER_SERIAL %s: pipeline/shader creation and transfer recording under one mutex", reason);
}

bool first_time(const char* key) {
    static std::mutex m;
    static std::set<std::string> seen;
    std::lock_guard<std::mutex> lock(m);
    return seen.insert(key).second;
}

void check_image_format(VkFormat format, VkImageUsageFlags usage) {
    static std::mutex m;
    static std::set<uint64_t> seen;
    {
        std::lock_guard<std::mutex> lock(m);
        if (!seen.insert((uint64_t(format) << 32) | usage).second) return;
    }
    VkFormatProperties p{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical, format, &p);
    VkFormatFeatureFlags need = 0;
    if (usage & VK_IMAGE_USAGE_SAMPLED_BIT) need |= VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if (usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) need |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
    if (usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) need |= VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (usage & VK_IMAGE_USAGE_STORAGE_BIT) need |= VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
    if (usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) need |= VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
    if (usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT) need |= VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    VkFormatFeatureFlags missing = need & ~p.optimalTilingFeatures;
    if (missing) log("RDVK_FORMAT_LIMITED image format=%d usage=0x%x missing_features=0x%x", int(format), usage, missing);
}

void check_vertex_format(VkFormat format) {
    static std::mutex m;
    static std::set<int> seen;
    {
        std::lock_guard<std::mutex> lock(m);
        if (!seen.insert(int(format)).second) return;
    }
    VkFormatProperties p{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical, format, &p);
    if (!(p.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT))
        log("RDVK_FORMAT_LIMITED vertex format=%d: no VERTEX_BUFFER support on this driver", int(format));
}
}  // namespace rdvk
