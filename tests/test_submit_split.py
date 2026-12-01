"""Replay split eligibility and counter rotation without a PowerVR driver."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1] / "android/vulkan/lib"


def test_split_frames(tmp_path):
    context = (ROOT / "context.cpp").read_text()
    device = (ROOT / "device.cpp").read_text()
    present = (ROOT / "present.cpp").read_text()

    def through(text, first, last):
        start = text.index(first)
        return text[start:text.index(last, start) + len(last)]

    replay = r"""
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <string>
struct { struct { bool split_submits; } caps; unsigned serial = 1;
    unsigned cmd() { return serial; } void submit() { ++serial; }
} gpu;
void policy(std::string split) {
    auto& caps = gpu.caps;
    POLICY
}
struct Context {
    uint64_t draws = 0, passes = 0, batch_start_passes_ = 0, batch_start_draws_ = 0;
    unsigned batch_dispatches_ = 0, frame_splits_ = 0, peak_splits_ = 0, interval_splits_ = 0;
    unsigned cmd_ = 1;
    struct { void flush(unsigned cmd) { assert(cmd == gpu.cmd()); } } barriers;
    void reset_command_state() { RESET }
    void maybe_split_submit();
    void submit_commands();
    void pass(unsigned n) { maybe_split_submit(); ++passes; draws += n; }
    void dispatch() { maybe_split_submit(); ++batch_dispatches_; }
    void finish(unsigned expected) {
        assert(frame_splits_ == expected);
        std::printf(" %u", frame_splits_);
        submit_commands();
        PRESENT
    }
};
SPLIT
SUBMIT
int main() {
    for (std::string prop : {"", "0", "1"}) {
        policy(prop);
        const bool enabled = prop == "1";
        assert(gpu.caps.split_submits == enabled);
        Context c;
        c.cmd_ = gpu.cmd();
        auto first = gpu.serial;
        std::printf("split=%s extra submits per frame:", prop.empty() ? "default" : prop.c_str());
        // Title/title/world draw totals from retry-native.log. The report has no per-pass trace.
        c.pass(26); c.finish(0);
        c.pass(11); c.finish(0);
        for (unsigned i = 0; i < 8; ++i) c.pass(179);
        c.finish(enabled ? 7 : 0);
        for (unsigned i = 0; i < 16; ++i) c.dispatch();
        c.pass(1); c.finish(enabled ? 1 : 0);
        for (unsigned i = 0; i < 15; ++i) c.pass(1);
        c.submit_commands(); // Ordinary Flush starts a new batch within the frame.
        c.pass(1); c.finish(0);
        assert(c.peak_splits_ == (enabled ? 7u : 0u));
        assert(c.interval_splits_ == (enabled ? 8u : 0u));
        assert(gpu.serial - first == 6 + c.interval_splits_);
        std::puts("");
    }
}
"""
    parts = {
        "POLICY": through(device, "caps.split_submits =", ";"),
        "RESET": through(context, "batch_start_passes_ = passes;", "batch_dispatches_ = 0;"),
        "PRESENT": through(present, "interval_splits_ += frame_splits_;", "frame_splits_ = 0;"),
        "SPLIT": through(context, "void Context::maybe_split_submit()", "\n}"),
        "SUBMIT": through(context, "void Context::submit_commands()", "\n}"),
    }
    for tag, body in parts.items():
        replay = replay.replace(tag, body)
    src = tmp_path / "split.cpp"
    src.write_text(replay)
    exe = tmp_path / "split.exe"
    subprocess.run(["zig", "c++", "-std=c++17", src, "-o", exe], check=True)
    subprocess.run([exe], check=True)
