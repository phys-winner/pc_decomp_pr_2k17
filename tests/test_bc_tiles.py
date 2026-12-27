"""Tiles of a BC atlas (the terrain's) on a driver without BC formats: the picture that the ASTC 6x6 image holds is the
game's, never the magenta of invalid blocks (android/vulkan/lib/bc_tiles.h and texcache.cpp)."""
import shutil
import subprocess
import sys

import pytest

from test_library_pipelines import LIB, ROOT, SHIMS


def test_tiles_of_an_atlas(tmp_path):
    zig = shutil.which('zig')
    if not zig or sys.platform != 'win32':
        pytest.skip('zig on Windows is needed')
    sys.path.insert(0, str(ROOT / 'tools'))
    import build_rdvk
    import build_texconv
    for name, text in SHIMS.items():
        (tmp_path / 'shim' / name).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / 'shim' / name).write_text(text)
    (tmp_path / 'globals.cpp').write_text('namespace rdvk { alignas(64) char gpu[1 << 22]; alignas(64) char g_ctx[1 << 22]; alignas(64) char vk[1 << 16]; const void* host; }\n')
    include = ['-I' + str(p) for p in [tmp_path / 'shim', ROOT / 'third_party/dxvk/include/vulkan/include', *build_rdvk.includes(False)]]
    astc = ['-DASTCENC_NEON=0', '-DASTCENC_SVE=0', '-DASTCENC_SSE=20', '-DASTCENC_AVX=0', '-DASTCENC_POPCNT=0', '-DASTCENC_F16C=0']
    jobs = []
    for source in [ROOT / 'tests/test_bc_tiles.cpp', LIB / 'formats.cpp', tmp_path / 'globals.cpp', *build_texconv.astc_sources()]:
        out = tmp_path / (source.stem + '.o')
        flags = ['-include', str(tmp_path / 'shim/pre.h')] if source.parent.name in ('tests', 'lib') else []
        jobs.append((source, out, [zig, 'c++', '-std=c++17', '-O2', '-w', '-fno-sanitize=undefined', *astc, *flags, *include, '-c', str(source), '-o', str(out)]))
    for i in range(0, len(jobs), 3):
        for source, _, p in [(s, o, subprocess.Popen(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)) for s, o, c in jobs[i:i + 3]]:
            text = p.communicate(timeout=600)[0]
            assert not p.returncode, f'{source.name}: {text[-3000:]}'
    exe = tmp_path / 'tiles.exe'
    done = subprocess.run([zig, 'c++', '-o', str(exe), *[str(o) for _, o, _ in jobs]], capture_output=True, text=True, timeout=600)
    assert not done.returncode, done.stderr[-3000:]
    done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=300)
    print(done.stdout)
    assert not done.returncode and 'BC_TILES_OK' in done.stdout, done.stdout[-2000:]
    assert done.stdout.count('tile refused') >= 1 and 'RDVK_TEXCACHE tiles 2048x2048 dxgi=76 tile=256x256' in done.stdout


def test_the_renderer_uses_it():
    context = (LIB / 'context.cpp').read_text(encoding='utf-8')
    update = context[context.index('void Context::update_subresource('):]
    update = update[:update.index('\n}\n')]
    assert update.index('if (t->six()) {') < update.index('tile_upload(') < update.index('if (blank) send(nullptr, 0, 0, full_w, full_h);') < update.index('send(src_data, x, y, w, h);')
    copy = context[context.index('void Context::copy_region('):]
    copy = copy[:copy.index('\n}\n')]
    assert copy.index('BcTiles::on_six(part, sw, sh)') < copy.index('(s->six() && d->atlas)') < copy.index('vk.vkCmdBlitImage(')
