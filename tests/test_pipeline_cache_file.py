"""The driver's pipeline cache on disk (android/vulkan/lib/pipeline_cache_file.h): torn, damaged and other
drivers' data never reaches vkCreatePipelineCache, bare files are consumed once, and a device loss empties the file."""
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r'''
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <io.h>
static int replacing(const char* from, const char* to) { remove(to); return rename(from, to); }
#define rename replacing   /* POSIX rename replaces the target */
#endif
#include "android/vulkan/lib/pipeline_cache_file.h"
using namespace rdvk::cache_file;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
using Bytes = std::vector<uint8_t>;

static Bytes data(const Owner& o, size_t n, uint8_t seed) {
    Bytes d(n);
    for (size_t i = 0; i < n; ++i) d[i] = uint8_t(i * 7 + seed);
    Body b{sizeof(Body), 1, o.vendor, o.device, {}};
    memcpy(b.uuid, o.uuid, 16);
    memcpy(d.data(), &b, sizeof b);
    return d;
}
static void write(const std::string& path, const Bytes& d, size_t n) {
    FILE* f = fopen(path.c_str(), "wb");
    CHECK(f && fwrite(d.data(), 1, n, f) == n && !fclose(f));
}
static Bytes read(const std::string& path) {
    Bytes d;
    if (FILE* f = fopen(path.c_str(), "rb")) { d.resize(size_t(file_size(f))); CHECK(fread(d.data(), 1, d.size(), f) == d.size()); fclose(f); }
    return d;
}
static bool exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }
static std::string state;
static Bytes get(const std::string& path, const Owner& o) { const char* s; Bytes d = load(path, o, &s); state = s; return d; }

int main(int, char** arg) {
    const std::string dir = arg[1], first = dir + "/rdvk-pipeline-cache.bin";
    const Owner turnip{0x5143, 0x43050a01, 18, {1, 2, 3}}, system{0x5143, 0x43050a01, 8, {9, 9, 9}}, mali{0x13b5, 0xb8a31030, 9, {4, 5, 6}};
    std::atomic<bool> dropped{false};

    /* A new installation: the common name, nothing to load, then a whole round trip. */
    CHECK(choose(dir, turnip) == first && get(first, turnip).empty() && state == "none");
    const Bytes a = data(turnip, 100003, 1);
    CHECK(save(first, turnip, a.data(), a.size(), dropped) && !exists(first + ".part"));
    CHECK(get(first, turnip) == a && state == "ok" && choose(dir, turnip) == first);

    /* Cut anywhere or changed anywhere: refused. */
    const Bytes whole = read(first);
    CHECK(whole.size() == a.size() + sizeof(Header));
    for (size_t n : {size_t(1), size_t(8), size_t(31), size_t(32), size_t(63), size_t(64), size_t(4096), whole.size() - 1}) {
        write(first, whole, n);
        CHECK(get(first, turnip).empty() && state == "torn");
    }
    for (size_t at : {size_t(20), size_t(24), size_t(32), size_t(5000), whole.size() - 1}) {
        Bytes bad = whole;
        bad[at] ^= 1;
        write(first, bad, bad.size());
        CHECK(get(first, turnip).empty() && state == "torn");
    }
    Bytes longer = whole;
    longer.push_back(0);
    write(first, longer, longer.size());
    CHECK(get(first, turnip).empty() && state == "torn");
    write(first, Bytes(5000, 0), 5000);
    CHECK(choose(dir, turnip) == first && get(first, turnip).empty() && state == "torn");
    write(first, {}, 0);
    CHECK(get(first, turnip).empty() && state == "empty");

    /* A save that was cut short leaves the last whole file, and its rest goes at the next start. */
    CHECK(save(first, turnip, a.data(), a.size(), dropped));
    write(first + ".part", whole, 777);
    CHECK(get(first, turnip) == a && !exists(first + ".part"));

    /* A file of an earlier version of the port: bare data, kept for its driver and written back checked. */
    write(first, a, a.size());
    CHECK(choose(dir, turnip) == first && get(first, turnip) == a && state == "bare");
    CHECK(exists(first) && read(first).empty());
    CHECK(get(first, turnip).empty() && state == "empty");
    /* A plausible header survives truncation. A crash during import must not repeat. */
    write(first, a, 37);
    CHECK(get(first, turnip).size() == 37 && state == "bare");
    CHECK(exists(first) && get(first, turnip).empty() && state == "empty");
    write(first, a, a.size());
    /* ... and not for the phone's other driver, which gets a file of its own; both stay. */
    const std::string own = choose(dir, system);
    CHECK(own == dir + "/rdvk-pipeline-cache-8.bin" && get(own, system).empty() && state == "none");
    CHECK(get(first, system).empty() && state == "foreign");
    CHECK(read(first) == a);
    const Bytes b = data(system, 50000, 2);
    CHECK(save(own, system, b.data(), b.size(), dropped) && save(first, turnip, a.data(), a.size(), dropped));
    CHECK(choose(dir, system) == own && get(own, system) == b && choose(dir, turnip) == first && get(first, turnip) == a);

    /* An updated driver keeps its file: its data is whole, the driver itself decides about it. */
    Owner updated = turnip;
    updated.uuid[0] = 77;
    CHECK(choose(dir, updated) == first && get(first, updated) == a && state == "ok");

    /* The APK's seed is another vendor's bare data: not loaded, and its place is used. */
    remove(own.c_str());
    write(first, a, a.size());
    CHECK(choose(dir, mali) == first && get(first, mali).empty() && state == "foreign");
    const Bytes m = data(mali, 40000, 3);
    CHECK(save(first, mali, m.data(), m.size(), dropped) && get(first, mali) == m);

    /* Device loss: empty, not missing (a missing file is seeded again), and nothing saves over it. */
    write(first + ".part", whole, 777);
    drop(first, dropped);
    CHECK(dropped && exists(first) && read(first).empty() && !exists(first + ".part"));
    CHECK(!save(first, mali, m.data(), m.size(), dropped) && read(first).empty() && !exists(first + ".part"));
    CHECK(choose(dir, mali) == first && get(first, mali).empty() && state == "empty");
    std::atomic<bool> next{false};
    CHECK(save(first, mali, m.data(), m.size(), next) && get(first, mali) == m);
    puts("PASS");
}
'''


def test_cache_file(tmp_path):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig c++ is required')
    source, binary, files = tmp_path / 'check.cpp', tmp_path / 'check.exe', tmp_path / 'files'
    files.mkdir()
    source.write_text(SOURCE, encoding='utf-8')
    subprocess.run([zig, 'c++', '-std=c++20', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
    result = subprocess.run([str(binary), str(files)], capture_output=True, text=True, timeout=60)
    assert result.returncode == 0 and result.stdout.strip() == 'PASS', result.stdout + result.stderr


def test_device_loss_drops_the_cache_and_only_that():
    main = (ROOT / 'android/vulkan/lib/rdvk_main.cpp').read_text(encoding='utf-8')
    failure = main[main.index('[[noreturn]] void renderer_failure('):]
    failure = failure[:failure.index('\n}\n')]
    assert 'if (device_lost) pipeline_cache_drop();' in failure
    assert failure.index('pipeline_cache_drop()') < failure.index('host->renderer_failed(line'), 'the host ends the process'
    # app.c seeds a missing file from the APK: the lost cache must stay in place, empty.
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    assert 'if (access(path, F_OK) == 0) continue;' in app[app.index('"rdvk-pipeline-cache.bin"'):]
    pipeline = (ROOT / 'android/vulkan/lib/pipeline.cpp').read_text(encoding='utf-8')
    assert pipeline.count('rdvk-pipeline-cache') == 0, 'one place names the files'


def test_delayed_save_retries_on_worker(tmp_path):
    zig = shutil.which('zig')
    if not zig:
        pytest.skip('zig c++ is required')
    lib = ROOT / 'android/vulkan/lib'
    present = (lib / 'present.cpp').read_text(encoding='utf-8')
    assert present.index('!pipeline_save_busy.exchange(true)') < present.index('count == pipelines_saved_')
    assert 'if (pipeline_cache_save_later()) pipelines_saved_ = count;' in present
    pipeline = (lib / 'pipeline.cpp').read_text(encoding='utf-8')
    start = pipeline.index('bool pipeline_cache_save_later()')
    worker = pipeline[start:pipeline.index('\n}', start) + 2]
    source = r'''
#include <atomic>
#include <cstdint>
#include <cstdlib>
uint64_t now, attempts[5];
int calls;
bool cache_dropped;
uint64_t steady_ms() { return now; }
#define usleep(us) do { now += (us)/1000; if (now > 600000) abort(); } while (0)
#define dlsym(...) nullptr_function()
void* nullptr_function() { return nullptr; }
bool pipeline_cache_save() {
    if (calls >= 5) abort();
    attempts[calls++] = now;
    if (calls == 5) cache_dropped = true;
    return calls == 3 || calls == 4;
}
''' + worker + r'''
int main() {
    if (!pipeline_cache_save_later() || calls != 3) return 1;
    if (attempts[0] != 60000 || attempts[1] != 120000 || attempts[2] != 180000) return 2;
    if (!pipeline_cache_save_later() || attempts[3] != 480000) return 3;
    cache_dropped = true;
    if (pipeline_cache_save_later() || calls != 4) return 4;
}
'''
    cpp, exe = tmp_path / 'worker.cpp', tmp_path / 'worker.exe'
    cpp.write_text(source, encoding='utf-8')
    subprocess.run([zig, 'c++', '-std=c++20', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True, timeout=10)
