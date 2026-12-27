"""PowerVR: vkQueueSubmit and vkQueuePresentKHR on the queue thread (device.cpp). The real functions run
against a driver that notices every use of a fence, the queue or the swapchain by two threads at the same time."""
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
LIB = ROOT / "android/vulkan/lib"
DEVICE = (LIB / "device.cpp").read_text(encoding="utf-8")
HEADER = (LIB / "device.h").read_text(encoding="utf-8")
PRESENT = (LIB / "present.cpp").read_text(encoding="utf-8")

STUBS = r'''
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); fflush(stdout); _Exit(1); } } while (0)
using Clock = std::chrono::steady_clock;
uint64_t mono_ns() { return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count(); }
void nap(int us) { auto end = Clock::now() + std::chrono::microseconds(us); while (Clock::now() < end) std::this_thread::yield(); }
struct Owner { std::atomic<int> in{0}; void enter() { CHECK(in.fetch_add(1) == 0); } void leave() { in.fetch_sub(1); } };
/* A fence: 0 reset, 1 given to the driver, done 100 us later. */
struct Fence { Owner own; std::atomic<int> state{1}; std::atomic<uint64_t> done{0}; } fences[8];
Owner queue_owner, swapchain_owner;
Fence& F(VkFence f) { return fences[uint64_t(f) - 1]; }
std::vector<uint64_t> submitted, presented;
int slow;                                       /* the driver takes this long in submit and present, us */
bool overlap;                                   /* the render thread got on while the driver was busy */
std::atomic<bool> in_driver{false};
VkResult get_status(VkDevice, VkFence f) { Fence& x = F(f); x.own.enter(); CHECK(x.state == 1); bool d = mono_ns() >= x.done; x.own.leave(); return d ? VK_SUCCESS : VK_NOT_READY; }
VkResult wait_fences(VkDevice, uint32_t n, const VkFence* f, VkBool32, uint64_t) { CHECK(n == 1); Fence& x = F(*f); x.own.enter(); CHECK(x.state == 1); while (mono_ns() < x.done) std::this_thread::yield(); x.own.leave(); return VK_SUCCESS; }
VkResult reset_fences(VkDevice, uint32_t n, const VkFence* f) { Fence& x = F(*f); x.own.enter(); x.state = 0; x.own.leave(); return VK_SUCCESS; }
VkResult queue_submit(VkQueue, uint32_t, const VkSubmitInfo* i, VkFence f) {
    Fence& x = F(f); queue_owner.enter(); x.own.enter(); in_driver = true; nap(slow); CHECK(x.state == 0); x.done = mono_ns() + 100000; x.state = 1;
    submitted.push_back(uint64_t(i->pCommandBuffers[0])); in_driver = false; x.own.leave(); queue_owner.leave(); return VK_SUCCESS; }
VkResult idle(VkDevice) { queue_owner.enter(); queue_owner.leave(); return VK_SUCCESS; }
struct { VkResult (*vkGetFenceStatus)(VkDevice, VkFence) = get_status; VkResult (*vkWaitForFences)(VkDevice, uint32_t, const VkFence*, VkBool32, uint64_t) = wait_fences;
         VkResult (*vkResetFences)(VkDevice, uint32_t, const VkFence*) = reset_fences; VkResult (*vkQueueSubmit)(VkQueue, uint32_t, const VkSubmitInfo*, VkFence) = queue_submit;
         VkResult (*vkDeviceWaitIdle)(VkDevice) = idle; } vk;
void vk_check(VkResult r, const char*) { CHECK(r == VK_SUCCESS); }
const char* vk_result(VkResult) { return ""; }
void log(const char*, ...) {} void native_worker(const char*, bool) {} void note_device_lost(VkResult) { CHECK(false); }
template <class... A> void renderer_failure(A...) { CHECK(false); } template <class... A> void stop(A...) { CHECK(false); }
enum class Diag { Fence }; void diag_failure(Diag, const char*, int) { CHECK(false); }
struct Gpu {
    static constexpr uint32_t FRAMES = 4;
    struct Frame { VkFence fence{}; uint64_t serial = 0; } frames_[FRAMES];
    VkDevice device{}; VkQueue queue{}; struct { uint64_t submits, submit_ns, present_ns; } sync{};
'''

MEMBERS = r'''
    VkSemaphore timeline_{}; uint64_t timeline_last_ = 0; uint64_t serial_ = 1; std::mutex queue_mutex_;
    void wait_fence(VkFence fence, const char* what); void wait_idle(); void queue_handed_over();
    /* the parts of submit() and begin_frame() that touch fences */
    void begin_frame() { Frame& f = frames_[serial_ % FRAMES]; if (!(f.serial && handed_over(f.serial) && vk.vkGetFenceStatus(device, f.fence) == VK_SUCCESS)) wait_fence(f.fence, "frame"); f.serial = serial_; }
    void submit(std::function<void()> present) {
        Frame& f = frames_[serial_ % FRAMES]; Submission job; job.fence = f.fence; job.serial = serial_; job.count = 1; job.buffers[0] = VkCommandBuffer(serial_); job.present = std::move(present);
        vk.vkResetFences(device, 1, &f.fence);
        if (submit_thread_.joinable()) { { std::lock_guard l(submissions_mutex_); CHECK(submissions_.size() < FRAMES); submissions_.push_back(std::move(job)); } submissions_ready_.notify_all(); if (in_driver) overlap = true; }
        else submit_now(job);
        ++serial_; begin_frame();
    }
    void start() { submit_thread_ = std::thread([this] { submit_loop(); }); }
};
#define pthread_setname_np(...) 0
#define pthread_self() 0
'''

MAIN = r'''
int main(int argc, char** argv) {
    const bool async = atoi(argv[1]); slow = atoi(argv[2]);
    Gpu g; for (uint32_t i = 0; i < Gpu::FRAMES; ++i) g.frames_[i].fence = VkFence(uint64_t(i + 1));
    if (async) g.start();
    g.begin_frame();
    std::vector<uint64_t> want, shown; uint64_t frame = 0; srand(5);
    for (int i = 0; i < 900; ++i) {
        nap(rand() % 60);                                               /* recording */
        if (rand() % 8 == 0) { uint64_t s = g.serial_; g.submit({}); want.push_back(s); if (rand() % 2) g.wait_fence(g.frames_[s % Gpu::FRAMES].fence, "read back"); continue; }
        if (rand() % 200 == 0) { g.wait_idle(); swapchain_owner.enter(); swapchain_owner.leave(); }   /* a new swapchain */
        g.queue_handed_over(); swapchain_owner.enter(); nap(3); swapchain_owner.leave();                   /* vkAcquireNextImageKHR */
        want.push_back(g.serial_); shown.push_back(++frame);
        g.submit([frame] { swapchain_owner.enter(); nap(slow); presented.push_back(frame); swapchain_owner.leave(); });
    }
    g.wait_idle(); g.stop_submit_thread();
    CHECK(submitted == want && presented == shown);
    CHECK(async == overlap || !slow);                                   /* with the thread the recording does go on meanwhile */
    puts("ok");
}
'''


def function(source, head):
    start = source.index(head)
    return source[start:source.index("\n}\n", start) + 3]


def build(tmp_path, change=lambda text: text):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig is not installed")
    members = HEADER[HEADER.index("    struct Submission {"):HEADER.index("    uint64_t serial_ = 1;")]
    code = "".join(function(DEVICE, "void Gpu::" + name + "(") for name in
                   ("queue_handed_over", "wait_fence", "submit_now", "submit_loop", "wait_idle", "stop_submit_thread"))
    (tmp_path / "t.cpp").write_text(STUBS + members + MEMBERS + change(code) + MAIN, encoding="utf-8")
    built = subprocess.run([zig, "c++", "-std=c++20", "-O1", "-w", "-I", str(ROOT / "third_party/dxvk/include/vulkan/include"),
                            str(tmp_path / "t.cpp"), "-o", str(tmp_path / "t.exe")], capture_output=True, text=True)
    assert not built.returncode, built.stderr[-4000:]
    return lambda *a: subprocess.run([str(tmp_path / "t.exe"), *map(str, a)], capture_output=True, text=True, timeout=120).stdout


def test_order_and_ownership(tmp_path):
    run = build(tmp_path)
    for asynchronous in (0, 1):
        for slow in (0, 200):
            assert run(asynchronous, slow) == "ok\n", (asynchronous, slow)


def test_the_check_sees_a_missing_hand_over(tmp_path):
    """Without the hand-over the driver would get a fence or a swapchain that the queue thread is using."""
    run = build(tmp_path, lambda t: t.replace("    std::unique_lock lock(submissions_mutex_);\n    if (submissions_.empty() && !submitting_) return;", "    return;\n    std::unique_lock lock(submissions_mutex_);", 1))
    assert run(1, 400) != "ok\n"


def test_every_fence_and_the_acquire_are_guarded():
    lines = DEVICE.split("\n")
    init = next(i for i, l in enumerate(lines) if "Prey: diag_boot" in l or "void Gpu::diag_boot" in l) if "void Gpu::diag_boot" in DEVICE else len(lines)
    for i, line in enumerate(lines[:init]):
        if "vkGetFenceStatus(device" not in line or "timeouts" in line:
            continue
        near = "\n".join(lines[max(0, i - 28):i + 1])
        assert "handed_over(" in near or "retire_completed" in near or "best->fence" in line, (i + 1, line)
    acquire = PRESENT.index("vk.vkAcquireNextImageKHR(")
    assert "gpu.queue_handed_over();" in PRESENT[acquire - 300:acquire]
    assert "caps.vendor == 0x1010 && guard_level() == 0" in DEVICE
