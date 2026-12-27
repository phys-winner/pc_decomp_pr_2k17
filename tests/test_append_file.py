"""The warm list on a full storage: a record that was written only in part does not take the later ones with it.
warm_append of pipeline.cpp and append_file.h with a write() that stops in the middle; read back as warm_start does."""
import os
import shutil
import subprocess
from pathlib import Path

import pytest

import test_library_pipelines as library
from test_fx2 import block

ROOT = Path(__file__).resolve().parents[1]
CODE = r'''
#include <cerrno>
#include <cstdlib>
#include <vector>
#include <string>
#include <unistd.h>
#include <fcntl.h>
static int fail_after = -1, stuck;   /* bytes until the storage is full; ftruncate calls that fail */
static int full_write(int fd, const void* d, size_t n) {
    if (fail_after < 0) return int(write(fd, d, unsigned(n)));
    if (!fail_after) { errno = ENOSPC; return -1; }
    const size_t k = n < size_t(fail_after) ? n : size_t(fail_after);
    fail_after -= int(k);
    return int(write(fd, d, unsigned(k)));
}
static int may_truncate(int fd, long long at) { if (stuck) { --stuck; errno = EIO; return -1; } return ftruncate(fd, off_t(at)); }
#define write full_write
#define ftruncate may_truncate
#include "android/vulkan/lib/append_file.h"
#undef write
#undef ftruncate
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
constexpr uint32_t kWarmMagic = 0x4D575052u;
static uint64_t fnv_bytes(const void* p, size_t n) { uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; ++i) { h ^= static_cast<const uint8_t*>(p)[i]; h *= 1099511628211ull; } return h; }
struct Wake { void notify_one() {} };
struct Warm { rdvk::AppendFile append; std::vector<std::vector<uint8_t>> unwritten; Wake wake; };
@APPEND@
static std::string path;
static std::vector<int> records() {
    std::vector<int> out; FILE* f = fopen(path.c_str(), "rb"); CHECK(f);
    for (;;) {
        uint32_t head[2]; uint64_t sum;
        if (fread(head, 4, 2, f) != 2 || fread(&sum, 8, 1, f) != 1 || head[0] != kWarmMagic || head[1] > 100000) break;
        std::vector<uint8_t> p(head[1]);
        if (fread(p.data(), 1, p.size(), f) != p.size() || fnv_bytes(p.data(), p.size()) != sum) break;
        out.push_back(p[0]);
    }
    fclose(f); return out;
}
static void add(Warm& w, int name) { std::vector<uint8_t> p(size_t(300 + 40 * name), uint8_t(name)); warm_append(w, p, fnv_bytes(p.data(), p.size()));
    CHECK(w.unwritten.size() == 1);   /* the caller, perhaps the render thread, wrote nothing */
    for (auto& r : w.unwritten) w.append.append(r.data(), r.size());   /* warm_jobs */
    w.unwritten.clear(); }
using List = std::vector<int>;
int main(int, char** argv) {
    path = argv[1];
    { Warm w; w.append.open(path); add(w, 1); add(w, 2); close(w.append.fd); }
    Warm w; w.append.open(path); add(w, 3);   /* a second start goes on at the end */
    CHECK((records() == List{1, 2, 3}));
    for (int part : {0, 5, 100}) {            /* nothing, a piece of the head, a piece of the data */
        fail_after = part; add(w, 9); fail_after = -1; add(w, 4);
        List now = records(); printf("after %d bytes:", part); for (int i : now) printf(" %d", i); puts("");
        CHECK(now.back() == 4 && std::count(now.begin(), now.end(), 9) == 0);
    }
    CHECK((records() == List{1, 2, 3, 4, 4, 4}));
    fail_after = 50; stuck = 1; add(w, 9); fail_after = -1; add(w, 5);        /* cut back only at the next record */
    CHECK((records() == List{1, 2, 3, 4, 4, 4, 5}));
    fail_after = 50; stuck = 2; add(w, 9); fail_after = -1; add(w, 9); add(w, 6);   /* not even then: this one is left out */
    CHECK((records() == List{1, 2, 3, 4, 4, 4, 5, 6}));
    puts("append ok"); return 0;
}
'''


def test_a_torn_record_does_not_hide_the_later_ones(tmp_path):
    zig = shutil.which('zig')
    if not zig or os.name != 'nt':
        pytest.skip('zig on Windows is required')
    for name, text in library.SHIMS.items():
        (tmp_path / 'shim' / name).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / 'shim' / name).write_text(text)
    append = block((ROOT / 'android/vulkan/lib/pipeline.cpp').read_text(encoding='utf-8'), 'void warm_append(')
    (tmp_path / 't.cpp').write_text('#include <algorithm>\n' + CODE.replace('@APPEND@', append))
    exe = tmp_path / 't.exe'
    done = subprocess.run([zig, 'c++', '-std=c++17', '-w', '-I', str(tmp_path / 'shim'), '-include', str(tmp_path / 'shim/pre.h'), '-I', str(ROOT), str(tmp_path / 't.cpp'), '-o', str(exe)],
                          capture_output=True, text=True)
    assert not done.returncode, done.stderr[-3000:]
    done = subprocess.run([str(exe), str(tmp_path / 'warm.bin')], capture_output=True, text=True, timeout=60)
    assert not done.returncode and 'append ok' in done.stdout, done.stdout + done.stderr
