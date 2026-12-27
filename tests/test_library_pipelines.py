"""debug.prey.rdvk_library: recipes of the warm list built from the shader library of the APK alone.  All recipes of the
shipped seed ask the driver for exactly the pipelines that the game's own shader objects give, for the three ways of
dual-source blending; an interrupted run is finished by the next start, a complete one is not repeated; in play one worker runs and nothing is left behind."""
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
LIB = ROOT / 'android/vulkan/lib'
DXBC = ROOT / 'build/shader-offline/dxbc'
SHADERLIB = ROOT / 'build/shader-offline/rdvk-shaderlib.bin'
sys.path.insert(0, str(ROOT / 'tools'))

SEEDS = [ROOT / 'config/rdvk-pipeline-priority.bin', ROOT / 'build/shader-seed/rdvk-pipeline-warm.bin']
# pwrite: seek + write under one lock for the whole program. `static inline` would give each source file a lock of its own, and a mark lands at another thread's offset.
SHIMS = {
    'sys/resource.h': '#pragma once\n#define PRIO_PROCESS 0\ninline int setpriority(int, int, int) { return 0; }\n',
    'dlfcn.h': '#pragma once\n#define RTLD_DEFAULT nullptr\n#define RTLD_NOW 0\n#define RTLD_LOCAL 0\nvoid* dlsym(void*, const char*);\ninline void* dlopen(const char*, int) { return nullptr; }\n',
    'sys/mman.h': '#pragma once\n#include <cstddef>\n#include <cstdint>\n#define MAP_FAILED ((void*)-1)\n#define PROT_READ 1\n#define MAP_PRIVATE 2\nvoid* mmap(void*, size_t, int, int, int, int64_t);\ninline int munmap(void*, size_t) { return 0; }\n#define _SC_PAGESIZE 1\ninline long sysconf(int) { return 4096; }\n',
    'android/asset_manager.h': '#pragma once\n#include <cstdint>\nstruct AAssetManager; struct AAsset;\nenum { AASSET_MODE_RANDOM = 1, AASSET_MODE_BUFFER = 3 };\nAAsset* AAssetManager_open(AAssetManager*, const char*, int);\nint AAsset_openFileDescriptor64(AAsset*, int64_t*, int64_t*);\nvoid AAsset_close(AAsset*);\nint64_t AAsset_getLength64(AAsset*);\nconst void* AAsset_getBuffer(AAsset*);\n',
    'pre.h': '#pragma once\n#include <cstdio>\n#include <direct.h>\n#include <io.h>\n#include <stdint.h>\nstatic inline int replacing(const char* a, const char* b) { remove(b); return rename(a, b); }\n#define rename replacing\n#include <fcntl.h>\n#define O_CLOEXEC _O_BINARY\n#define CLOCK_BOOTTIME CLOCK_MONOTONIC\nextern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);\nstatic inline int gettid() { return int(GetCurrentThreadId()); }\ninline long long pwrite(int fd, const void* d, size_t n, long long at) { static int busy; while (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) {} _lseeki64(fd, at, SEEK_SET); long long r = _write(fd, d, unsigned(n)); __atomic_store_n(&busy, 0, __ATOMIC_RELEASE); return r; }\ninline int syncs = 0;\ninline int fdatasync(int) { ++syncs; puts("SYNC"); fflush(stdout); return 0; }\ninline int mkdir(const char* p, int) { return _mkdir(p); }\ntypedef void* PFN_vkCreateAndroidSurfaceKHR;\n',
}


def cut(text, start):
    first = text.index(start)
    return text[first:text.index('\n}\n', first) + 3]


def is_compute(data):
    for at in struct.unpack_from(f'<{struct.unpack_from("<I", data, 28)[0]}I', data, 32):
        if data[at:at + 4] in (b'SHEX', b'SHDR'):
            return struct.unpack_from('<I', data, at + 8)[0] >> 16 == 5


def recipes(data):
    at, out = 0, []
    while at + 16 <= len(data):
        magic, size, _ = struct.unpack_from('<IIQ', data, at)
        if magic != 0x4D575052:
            break
        if data[at + 16:at + 20] != b'RDCS':       # a compute recipe
            out.append(struct.unpack_from('<5Q', data, at + 16))
        at += 16 + size
    return out


@pytest.fixture(scope='module')
def program(tmp_path_factory):
    zig = shutil.which('zig')
    seeds = SEEDS
    if not zig or sys.platform != 'win32' or not DXBC.is_dir() or not SHADERLIB.is_file() or not all(s.is_file() for s in seeds):
        pytest.skip('zig on Windows, the shader library, its DXBC files and the seeds are needed')
    import build_rdvk
    work = tmp_path_factory.mktemp('library')
    for name, text in SHIMS.items():
        (work / 'shim' / name).parent.mkdir(parents=True, exist_ok=True)
        (work / 'shim' / name).write_text(text)
    context = (LIB / 'context.cpp').read_text(encoding='utf-8')
    objects = (LIB / 'objects.cpp').read_text(encoding='utf-8')
    (work / 'cuts.cpp').write_text('#include "context.h"\n#include "pipeline.h"\n#include "formats.h"\n#include "dual_source.h"\n#include "stability.h"\n#include "rdvk.h"\nnamespace rdvk {\n'
                                   + cut(context, 'Shader* shader_texel_variant(Shader* base') + cut(objects, 'uint64_t blend_attachment_key(')
                                   + 'void check_vertex_format(VkFormat) {}\nconst Format& format(uint32_t) { static Format f; return f; }\n}\n', encoding='utf-8')
    (work / 'globals.cpp').write_text('namespace rdvk { alignas(64) char gpu[1 << 22]; alignas(64) char g_ctx[1 << 22]; }\n')
    include = ['-I' + str(p) for p in [work / 'shim', ROOT / 'third_party/zlib', ROOT / 'third_party/dxvk/include/vulkan/include', *build_rdvk.includes(False)]]
    parts = []
    for source in [LIB / 'pipeline.cpp', LIB / 'shaders.cpp', LIB / 'shader_library.cpp', LIB / 'texel_specialize.cpp', ROOT / 'tests/test_library_pipelines.cpp', work / 'cuts.cpp', work / 'globals.cpp',
                   *[ROOT / 'third_party/zlib' / f for f in ('uncompr.c', 'inflate.c', 'inffast.c', 'inftrees.c', 'adler32.c', 'crc32.c', 'zutil.c')]]:
        out = work / (source.stem + '.o')
        cpp = source.suffix == '.cpp'
        flags = ['-std=c++17', '-include', str(work / 'shim/pre.h')] if cpp and source.name != 'globals.cpp' else []
        done = subprocess.run([zig, 'c++' if cpp else 'cc', '-O2', '-w', '-fno-sanitize=undefined', *flags, *(include if cpp else ['-I' + str(ROOT / 'third_party/zlib')]), '-c', str(source), '-o', str(out)],
                              capture_output=True, text=True, timeout=600)
        assert done.returncode == 0, f'{source.name}: {done.stderr[-3000:]}'
        parts.append(str(out))
    exe = work / 'library.exe'
    done = subprocess.run([zig, 'c++', '-o', str(exe), *parts], capture_output=True, text=True, timeout=600)
    assert done.returncode == 0, done.stderr[-3000:]
    assets = work / 'assets'
    assets.mkdir()
    shutil.copy(SHADERLIB, assets / 'rdvk-shaderlib.bin')
    names = set()
    for seed in seeds:
        shutil.copy(seed, assets / seed.name)
        for stages in recipes(seed.read_bytes()):
            names |= {(i, h) for i, h in enumerate(stages) if h}
    import shader_seed
    compute = shader_seed.compute_recipes()
    (assets / 'rdvk-pipeline-compute.bin').write_bytes(compute)
    # every compute shader of the library, found without its help
    names |= {(5, int(p.stem, 16)) for p in DXBC.iterdir() if is_compute(p.read_bytes())}
    assert {struct.unpack_from('<Q', r, 16 + 8)[0] for r in shader_seed.records(compute)} == {h for i, h in names if i == 5}
    (work / 'shaders.txt').write_text(''.join(f'{i} {h:016x}\n' for i, h in sorted(names)))

    def run(mode, caps, cache=None, *more, code=0, files=None, deadly=(), end='crash'):
        """cache: the pipelines the driver knows from an earlier run; files: the app's folder of that run."""
        out = work / f'{mode}-{caps}{"-again" if cache else ""}.txt'
        env = {**os.environ, **({'LIBRARY_FILES': str(files)} if files else {}), 'LIBRARY_DEADLY': ','.join(deadly), 'LIBRARY_END': end}
        done = subprocess.run([str(exe), mode, str(assets), str(DXBC), str(work / 'shaders.txt'), caps, str(out), *([str(cache)] if cache else []), *more],
                              capture_output=True, text=True, timeout=400, env=env)
        assert done.returncode == code, done.stdout[-3000:] + done.stderr[-2000:]
        print(mode, caps, done.stdout)
        return done.stdout, out
    return run


@pytest.mark.parametrize('caps', ['mali', 'panvk', 'turnip'])
def test_same_pipelines_as_from_the_games_shaders(program, caps):
    text, game = program('game', caps)
    assert int(re.search(r' pipelines=(\d+)', text)[1]) > 1500, text
    text, library = program('menu', caps)
    a, b = game.read_text().split(), library.read_text().split()
    assert set(a) == set(b), (len(set(a)), len(set(b)), len(set(a) - set(b)), len(set(b) - set(a)))
    done = re.search(r'RDVK_LIBRARY done recipes=(\d+) built=(\d+) .*cached=(\d+) .*no_shader=(\d+) variants=(\d+) failed=(\d+) .*saved=1', text)
    assert done and done[4] == '0' and done[6] == '0', text
    # the compute shaders stand first: no frame can go on without them
    compute = re.search(r'compute=(\d+)/(\d+)/(\d+)/(\d+) ', text)
    assert compute and int(compute[1]) == int(compute[2]) + int(compute[3]) >= 28 and compute[4] == '0', text   # hits by time: this driver needs none
    assert 'plain_left_out=0' in text, text
    assert int(re.search(r'after_graphics=(\d+)', text)[1]) < 40, text      # the warm list's own thread runs beside it
    # every pipeline and shader module that was made only for the cache is gone again
    assert int(re.search(r'live_modules=(\d+)', text)[1]) < 200
    # a second start knows from the header of the cache file that nothing is left to do
    text, _ = program('menu', caps, library, files=f'{library}.files')
    assert 'RDVK_LIBRARY complete' in text and int(re.search(r' pipelines=(\d+)', text)[1]) < 10, text


def test_arms_driver_gets_the_plain_form_only_where_it_draws_it(program, tmp_path):
    """Beside a form with words of a fixed size the plain form is left out, with ARM's driver (9) alone."""
    done = r'RDVK_LIBRARY done recipes=(\d+) .*no_shader=(\d+) variants=0 failed=0 '
    lists = {}
    for driver in ('driver9', 'driver20'):                       # 20: PanVK
        (tmp_path / driver).mkdir()
        text, out = program('menu', 'mali', driver, files=tmp_path / driver)
        lists[driver] = set(out.read_text().split()), int(re.search(r'plain_left_out=(\d+)', text)[1]), int(re.search(done, text)[1])
    (arm, left_out, recipes), (other, none, every) = lists['driver9'], lists['driver20']
    assert none == 0 and left_out > 200 and every - recipes == left_out
    assert arm < other and len(other - arm) == left_out, (len(arm), len(other), left_out)   # one pipeline less for each, nothing else


def test_compute_recipes_of_the_device_are_recorded(program):
    """The light lists of a Mali GPU have a form of their own for each picture size, which no list can name."""
    text, first = program('compute', 'mali')
    slow = re.findall(r'^RDVK_COMPUTE_COMPILE shader=Shader_([0-9a-f]{16}) ms=([\d.]+) cache_hit=0 texel_slots=(\d)', text, re.M)
    assert len(slow) == int(re.search(r'computes=(\d+)', text)[1]) == int(re.search(r'render_compiles=(\d+)', text)[1]) >= 28, text
    assert max(int(s[2]) for s in slow) == 3, text
    text, again = program('again', 'mali', files=f'{first}.files')
    assert set(first.read_text().split()) <= set(again.read_text().split()), text
    done = re.search(r' compute=(\d+)/(\d+)/0/0 ', text)
    assert done and int(done[2]) == int(done[1]) + 1, text


def test_a_recipe_that_crashes_the_driver_is_left_out(program, tmp_path):
    _, compute = program('compute', 'mali')
    compute = compute.read_text().split()
    text, graphics = program('menu', 'mali', files=tmp_path / 'whole')
    assert ' skipped=0 ' in text and 'RDVK_LIBRARY skip' not in text, text
    assert text.count('SYNC') == 1, text          # a whole prebuild: the note that it runs
    graphics = sorted(set(graphics.read_text().split()) - set(compute))
    known = set(program('menu', 'mali', files=tmp_path / 'computes')[1].read_text().split()) & set(compute)
    one, two = graphics[7], graphics[-7]

    def start(name, deadly, end='crash', code=0, *more):
        text, out = program('menu', 'mali', *(more or (None,)), files=tmp_path / name, deadly=deadly, end=end, code=code)
        return text, set(out.read_text().split()) if not code else set()
    for name, bad, stage in (('graphics', one, 'vs'), ('compute', sorted(known)[3], 'cs')):
        start(name, [bad], code=9)
        text, seen = start(name, [bad])           # the next start leaves it out and does all the rest
        assert len(re.findall(rf'^RDVK_LIBRARY skip recipe=[0-9a-f]{{16}} {stage}=[0-9a-f]{{16}} .*reason=crashed_before', text, re.M)) == 1, text
        assert ' skipped=1 ' in text and 'saved=1' in text and bad not in seen and len(seen) > 1500, text
        assert text.count('SYNC') == 2, text      # what the crash taught, and the note
        text, seen = start(name, [bad])           # and it counts as done
        assert 'RDVK_LIBRARY complete' in text and bad not in seen and 'SYNC' not in text, text
    # the driver may die in a shader module already, before any pipeline
    modules = [line.split() for line in Path(f"{program('game', 'mali')[1]}.modules").read_text().splitlines()]
    used = [h for seed in SEEDS for stages in recipes(seed.read_bytes()) for h in set(stages) if h]
    digests = [m[2] for m in modules]
    single = next(m for m in modules if m[0] == '4' and used.count(int(m[1], 16)) == 1 and digests.count(m[2]) == 1)
    for name, module, stage in (('ps-module', single, 'ps'), ('cs-module', [m for m in modules if m[0] == '5'][5], 'cs')):
        start(name, [module[2]], code=9)
        text, seen = start(name, [module[2]])
        assert re.search(rf'^RDVK_LIBRARY skip recipe=[0-9a-f]{{16}} .*{stage}={module[1]} reason=crashed_before', text, re.M), text
        assert 'saved=1' in text and len(seen) > 1500, text

    start('driver', [one], code=9)
    start('driver', [one], 'crash', 9, 'driver8')          # another driver does not inherit the list

    start('killed', [one], 'kill', 9)             # the player may have closed the app: once more
    start('killed', [one], 'kill', 9)
    text, seen = start('killed', [one], 'kill')
    assert 'reason=ended_twice' in text and 'RDVK_LIBRARY done' in text and one not in seen and len(seen) > 1500, text

    start('twice', [one, two], code=9)
    start('twice', [one, two], code=9)
    for _ in range(2):                            # it stays off
        text, seen = start('twice', [one, two])
        assert 'RDVK_LIBRARY off reason=crashed_twice_in_a_row' in text and len(seen) < 10, text


def test_a_phone_that_went_down_twice_in_the_prebuild_is_left_alone(program, tmp_path):
    files = tmp_path / 'down'
    program('menu', 'mali', files=files)
    guard, = files.glob('rdvk-prebuild-guard-*.bin')
    whole = guard.read_bytes()
    assert whole[-16:] == bytes(16)               # done: no note, nothing counted
    booted = int(time.time() - time.clock_gettime(time.CLOCK_MONOTONIC)) if hasattr(time, 'clock_gettime') else int(time.time() - time.monotonic())
    for restarts, off in ((0, False), (1, True)):
        for cache in files.glob('rdvk-pipeline-cache*'):
            cache.unlink()
        guard.write_bytes(whole[:-16] + struct.pack('<QII', booted - 60, restarts, 0))
        text, out = program('menu', 'mali', files=files)
        assert f'RDVK_LIBRARY phone_restarted={restarts + 1}' in text, text
        assert ('RDVK_LIBRARY off reason=phone_restarted_twice' in text) == off == (len(out.read_text().split()) < 10), text
        if not off:                               # it went through: counted no more
            assert 'saved=1' in text and guard.read_bytes()[-16:] == bytes(16), text


def test_the_workers_rest_and_leave_no_note_while_the_app_is_in_the_background(program, tmp_path):
    """The phone switched off after HOME, or after the game's own exit, is not a phone that went down in the prebuild."""
    text, _ = program('home', 'mali', files=tmp_path)
    assert 'home note=1 away=0 built_away=0 back=1' in text and 'RDVK_LIBRARY done' in text, text
    assert text.count('SYNC') == 2, text          # one for each stretch in the menu
    assert 'prebuild_guard::leave();' in cut((LIB / 'rdvk_main.cpp').read_text(encoding='utf-8').replace('}\n', '\n}\n'), 'void clean_exit()')


def test_the_warm_list_leaves_a_note_and_stops_after_two_restarts(program, tmp_path, monkeypatch):
    """Its thread builds the shipped recipes as soon as the game has their shaders; a phone can go down in it as in a worker."""
    def counts(text):
        return [int(n) for n in re.search(r'in_advance=(\d+) no_note=(\d+) syncs=(\d+)', text).groups()]
    files = tmp_path / 'f'
    text, _ = program('game', 'mali', files=files)          # no prebuild, every shader there
    built, no_note, syncs = counts(text)
    assert built > 2000 and not no_note and syncs == 1, text
    guard, = files.glob('rdvk-prebuild-guard-*.bin')
    data = bytearray(guard.read_bytes())
    booted = int(time.time() - time.monotonic())
    data[-16:] = struct.pack('<QII', booted - 60, 1, 0)
    # The player's own list: shipped recipes with another sample mask.
    seed, at, own = SEEDS[1].read_bytes(), 0, b''
    for _ in range(20):
        magic, size, _ = struct.unpack_from('<IIQ', seed, at)
        payload = bytearray(seed[at + 16:at + 16 + size])
        struct.pack_into('<I', payload, 108, 0x7FFFFFFF)
        h = 1469598103934665603
        for b in payload:
            h = (h ^ b) * 1099511628211 & (1 << 64) - 1
        own += struct.pack('<IIQ', magic, size, h) + payload
        at += 16 + size
    monkeypatch.setenv('LIBRARY_OWN', '1')
    for restarts in (0, 1):
        struct.pack_into('<I', data, len(data) - 8, restarts)
        guard.write_bytes(data)
        (files / 'rdvk-pipeline-warm.bin').write_bytes(own)
        text, _ = program('game', 'mali', files=files)
        assert f'phone_restarted={restarts + 1}' in text, text
        assert counts(text)[:2] == [20 if restarts else built + 20, 0], text


def test_a_recipe_the_game_built_itself_comes_back(program, tmp_path):
    """Two kills left it out; a dispatch of the game compiles it, so the next start builds it in advance again. The one that crashed stays out."""
    import shader_seed
    # a compute shader without texel slots: the harness dispatches it as the recipe has it
    payload = next(r[16:] for r in shader_seed.records(shader_seed.compute_recipes()) if len(r) == 16 + 20)
    key = payload[8:16]

    def fnv(data):
        h = 1469598103934665603
        for b in data:
            h = (h ^ b) * 1099511628211 & (1 << 64) - 1
        return h
    killed, crashed = fnv(payload), fnv(key)      # the recipe, and the mark of its shader's module
    program('menu', 'mali', files=tmp_path / 'f')
    guard = next((tmp_path / 'f').glob('rdvk-prebuild-guard-*'))
    data = bytearray(guard.read_bytes())

    def leave_out(*entries):
        struct.pack_into('<I', data, 20, len(entries))
        for i, entry in enumerate(entries):
            struct.pack_into('<QII', data, 64 + 16 * i, *entry)
        guard.write_bytes(data)
        (tmp_path / 'f/rdvk-pipeline-cache.bin').unlink(missing_ok=True)       # or the list counts as done

    def listed():
        now = guard.read_bytes()
        return [struct.unpack_from('<QII', now, 64 + 16 * i) for i in range(struct.unpack_from('<I', now, 20)[0])]
    leave_out((killed, 2, 0))
    text, _ = program('menu', 'mali', files=tmp_path / 'f')      # the game never needs it: it stays out
    assert re.search(rf'^RDVK_LIBRARY skip recipe={killed:016x} .*reason=ended_twice', text, re.M) and listed() == [(killed, 2, 0)], text
    text, _ = program('ready', 'mali', files=tmp_path / 'f')     # the game dispatches it
    assert listed() == [(killed, 0, 2)]
    (tmp_path / 'f/rdvk-pipeline-cache.bin').unlink(missing_ok=True)
    text, _ = program('menu', 'mali', files=tmp_path / 'f')
    assert 'RDVK_LIBRARY skip' not in text and ' skipped=0 ' in text, text
    leave_out((killed, 2, 1), (crashed, 2, 0))
    text, _ = program('ready', 'mali', files=tmp_path / 'f')
    assert listed() == [(killed, 2, 1), (crashed, 0, 2)], text


def test_the_workers_do_not_wait_for_the_warm_list(program, tmp_path, monkeypatch):
    """All shaders are there, so all recipes stand in the queue of the warm list's one thread: the three workers help."""
    text, ready = program('ready', 'mali')
    assert int(re.search(r' peak=(\d+)', text)[1]) >= 3, text
    assert 'twice_at_once=0' in text, text                       # nobody takes what another one has in hand
    done = re.search(r'RDVK_LIBRARY done recipes=(\d+) built=(\d+) .*no_shader=0 variants=0 failed=0 ', text)
    assert done and int(done[2]) > 500, text
    wanted = set(ready.read_text().split())
    text, menu = program('menu', 'mali')
    assert set(menu.read_text().split()) <= wanted
    # The last five take 300 ms each: the warm list's thread comes to the end of its queue while the workers have those in hand.
    monkeypatch.setenv('LIBRARY_SLOW_FROM', str(len(wanted) - 5))
    text, slow = program('ready', 'mali', files=tmp_path / 'f')
    assert 'twice_at_once=0' in text and set(slow.read_text().split()) == wanted, text


def test_an_interrupted_run_is_finished_by_the_next(program):
    text, part = program('cut', 'mali')
    files = f'{part}.files'
    first = set(part.read_text().split())
    assert 'RDVK_LIBRARY done' not in text and 250 < len(first) < 1000, text
    text, rest = program('menu', 'mali', part, files=files)
    done = re.search(r'RDVK_LIBRARY done recipes=(\d+) built=(\d+) .*cached=(\d+) ', text)
    assert done and int(done[2]) > 500 and int(done[3]) > 200, text
    both = first | set(rest.read_text().split())
    text, whole = program('game', 'mali')
    assert both == set(whole.read_text().split())
    all_known = rest.with_name('all.txt')
    all_known.write_text('\n'.join(sorted(both)))
    text, _ = program('menu', 'mali', all_known, files=files)
    assert 'RDVK_LIBRARY complete' in text, text


def test_in_play_one_worker(program):
    text, _ = program('play', 'mali')
    assert int(re.search(r'peak=(\d+)', text)[1]) <= 2, text   # the warm list's own thread may build beside it
    assert set(re.findall(r'^cores (.*)$', text, re.M)) == {'rdvk-library 0'}, text


def test_rest_in_play_ends_with_the_pause_menu(program):
    text, _ = program('play-rest', 'mali')
    assert 5 <= int(re.search(r'built_in_play=(\d+)', text)[1]) <= 18 and 'RDVK_LIBRARY done' in text, text   # 4 s, 240 ms each


@pytest.mark.parametrize('mode,caps,driver', [('play-menu', 'turnip', []), ('play-default', 'mali', []), ('play-default', 'panvk', []), ('play-default', 'turnip', []),
                                              # Qualcomm, PowerVR, Samsung's Xclipse, none known
                                              ('play-default', 'mali', ['driver8']), ('play-default', 'mali', ['driver7']), ('play-default', 'mali', ['driver21']), ('play-default', 'mali', ['driver0'])])
def test_default_by_driver(program, tmp_path, mode, caps, driver):
    """The program itself checks that the other drivers build nothing in play."""
    text, _ = program(mode, caps, *driver, files=tmp_path)   # a folder each: the finished cache of one would end the next
    assert 'RDVK_LIBRARY done' in text and f"mode={'menu' if mode == 'play-menu' or driver else 'play'} " in text, text
    assert f"hits_by={'time' if caps == 'turnip' else 'driver'} " in text, text


def test_serialized_driver_builds_nothing_in_play(program):
    """PowerVR and safe mode: a compile on any thread stops the render thread at its next pass."""
    text, _ = program('play-serial', 'mali')
    assert 'RDVK_LIBRARY done' in text, text


def test_device_loss_in_a_worker_is_reported(program):
    text, _ = program('lost', 'mali', code=3)       # vk_check: the renderer failure of the launcher
    assert 'vk vkCreateGraphicsPipelines -4' in text, text


def test_seed_of_the_apk_survives_an_early_kill(program):
    text, _ = program('bare', 'mali')
    assert 'bare file saved with a header' in text


def test_a_mesh_stays_left_out_instead_of_stopping_the_frame(program):
    """The render thread asks for a pipeline every frame; the compile lasts 40 frames, or until a call has waited 0.5 s for it."""
    def rows(hold, *more):
        text, _ = program('hold', 'mali', 'none', hold, *more)
        assert set(re.findall(r'^cores (.*)$', text, re.M)) == {'rdvk-pipeline 2'}, text
        return {m[1]: {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', m[2])} for m in re.finditer(r'^(\w+) (waited=.*)$', text, re.M)}
    def waits(row):         # at once after 8 frames
        return row['waited'] == 1 and row['frames'] == 8 and row['longest_call'] < 100
    def left_out(row, frames):  # no call waits before the 2 s are over; a PC so slow that they end first is no fault
        return row['longest_call'] < 100 and (row['frames'] > 8 and row['began'] > 1900 if row['waited'] else row['frames'] >= frames)
    new, old = rows('1'), rows('0')
    assert waits(old['mesh']), old
    assert left_out(new['mesh'], 40), new
    for name in ('fullscreen', 'shadow'):       # a gap there is a flash: these still wait after 8 frames
        assert waits(new[name]), (name, new)
    late = new['too_long']                      # 2 s, then the next frame waits
    assert late['waited'] and left_out(late, 0) and late['began'] < 2050 + 2 * late['longest_frame'], new
    # behind eight other builds, of which the two workers have two in hand for 12 frames: next in line after 8 frames
    assert left_out(new['queued'], 12) and 1 <= new['queued']['rank'] <= 3, new
    # with one mutex around the driver the worker would stop the render thread anyway: as in 0.2-dev
    serial = rows('1', 'serial')
    assert waits(serial['mesh']), serial
