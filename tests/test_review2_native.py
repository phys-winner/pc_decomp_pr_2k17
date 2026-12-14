"""Offline regressions for the second review; never accesses adb or production objects."""
import hashlib
import importlib.util
import os
from pathlib import Path
import re
import subprocess
import sys
from types import SimpleNamespace

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import build_android as build
import compile_lifted as cl
import direct_calls as dc
import gfx_mods as gfx
import lift_one_whiplash as replay
import texcache_hook as hook


@pytest.fixture
def qa():
    spec = importlib.util.spec_from_file_location('review2_qa', ROOT / 'build/review2/qa_play.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_qa_choices_preserve_custom_keys_and_read_as_app(qa, monkeypatch):
    original = b'install.path=/sdcard/Custom\nrenderer=turnip\n'
    writes, calls = {}, []
    public = '/sdcard/Custom/userdata/launcher/choices.properties'
    monkeypatch.setattr(qa, 'userdata_dir', lambda: '/sdcard/Custom/userdata')
    def adb(*args, **kwargs):
        calls.append(args)
        assert args[:4] == ('exec-out', 'run-as', qa.PACKAGE, 'cat')
        return writes.get(args[4], original)
    monkeypatch.setattr(qa, 'adb', adb)
    monkeypatch.setattr(qa, 'shell', lambda command: None)
    monkeypatch.setattr(qa, '_write_runas', lambda path, data: writes.__setitem__(path, data))
    qa.set_launcher_edition('whiplash')
    assert writes[public] == original + b'option.edition=whiplash\n'
    assert writes['files/launcher/choices.properties'] == writes[public]
    writes.clear()
    monkeypatch.setattr(qa, 'adb', lambda *a, **k: (_ for _ in ()).throw(RuntimeError('unreadable')))
    with pytest.raises(RuntimeError, match='unreadable'):
        qa.set_launcher_edition('base')
    assert not writes


def test_qa_requires_device_before_subprocess(qa, monkeypatch):
    monkeypatch.setattr(qa, 'device', '')
    monkeypatch.setattr(qa.subprocess, 'run', lambda *a, **k: pytest.fail('must not launch adb'))
    with pytest.raises(ValueError, match='device required'):
        qa.connect()
    with pytest.raises(ValueError, match='device required'):
        qa.adb('devices')


@pytest.mark.parametrize('slot,edition', [('Mooncrash0/campaign1', 'base'), ('Campaign3/a', 'base'),
                                        ('Mooncrash0/../x', 'whiplash'), ('Mooncrash1/campaign1', 'whiplash')])
def test_qa_validates_before_state_changes(qa, monkeypatch, slot, edition):
    monkeypatch.setattr(qa, 'set_launcher_edition', lambda *a: pytest.fail('state changed'))
    with pytest.raises(ValueError, match='QA slot'):
        qa.load(slot, edition=edition)


def test_qa_stages_exact_mooncrash_slot_and_accepts_campaign_zero(qa, monkeypatch):
    assert qa.validate_slot('Mooncrash0/campaign0', 'whiplash') == ('whiplash', 0)
    events = []
    monkeypatch.setattr(qa, 'set_launcher_edition', lambda *a: None)
    monkeypatch.setattr(qa, 'stage_tree', lambda source, prefix: events.append(prefix))
    monkeypatch.setattr(qa, 'start', lambda *a: None)
    monkeypatch.setattr(qa, 'wait_title', lambda **k: 1)
    monkeypatch.setattr(qa, 'native_log', lambda: '')
    result = qa.load('Mooncrash0/campaign1', edition='whiplash', saves='local-saves', title_only=True)
    assert result['phase'] == 'title'
    assert events == ['SaveGames/Mooncrash0/campaign1']


@pytest.mark.parametrize('edition,slot', [('base', 'Campaign0/autosave2'), ('whiplash', 'Mooncrash0/campaign1')])
@pytest.mark.parametrize('path', ['fast', 'prompt-fast', 'prompt-normal'])
def test_qa_world_completion_calls_callback_once(qa, monkeypatch, edition, slot, path):
    events = []
    for name in ('set_launcher_edition', 'stage', 'start', 'tap'):
        monkeypatch.setattr(qa, name, lambda *a, **k: None)
    monkeypatch.setattr(qa.time, 'sleep', lambda *a: None)
    monkeypatch.setattr(qa, 'wait_title', lambda **k: 1)
    monkeypatch.setattr(qa, 'pid', lambda: '123')
    monkeypatch.setattr(qa, 'open_load_menu', lambda campaign: events.append('base'))
    monkeypatch.setattr(qa, 'open_whiplash_save', lambda: events.append('whiplash'))
    live = 'PREY_PT scene=world'
    logs = iter([live] if path == 'fast' else ['', live if path == 'prompt-fast' else ''])
    monkeypatch.setattr(qa, 'log_tail', lambda n: next(logs, live))
    monkeypatch.setattr(qa, 'native_log', lambda: live)
    monkeypatch.setattr(qa, 'screen', lambda: (None, object()))
    prompts = iter([True, False])
    monkeypatch.setattr(qa, 'post_load_prompt', lambda image: next(prompts))
    monkeypatch.setattr(qa, 'touch_shown', lambda p: True)
    result = qa.load(slot, edition=edition, on_world=lambda: events.append('world'))
    assert result['phase'] == 'world'
    assert events == [edition, 'world']


def test_replay_replaces_actual_owners_and_preserves_neighbors(tmp_path):
    path = tmp_path / 'recomp_funcs_0273.c'
    path.write_text('#include "cpu64.h"\nvoid L_000180ED0AE0(CPU *c) { old(); }\n'
                    'void L_000180ED0B80(CPU *c) { keep(); }\n')
    owners, _ = replay.source_owners(tmp_path)
    plans = replay.plan_sources(tmp_path, owners, {0x180ED0AE0: 'void L_000180ED0AE0(CPU *c) { fixed(); }'})
    assert set(plans) == {path}
    assert 'fixed();' in plans[path] and 'keep();' in plans[path] and 'old();' not in plans[path]
    (tmp_path / 'recomp_funcs_0675.c').write_text('void L_000180ED0AE0(CPU *c) {}\n')
    with pytest.raises(RuntimeError, match='duplicate definition'):
        replay.source_owners(tmp_path)


def test_mip_owner_is_instruction_based_and_unique(tmp_path):
    p = tmp_path / 'recomp_funcs_0299.c'
    p.write_text(hook.MARK + ' ' + hook.READ)
    assert hook.locate_unit(tmp_path) == p.stem
    (tmp_path / 'recomp_funcs_0002.c').write_bytes(p.read_bytes())
    with pytest.raises(SystemExit, match='expected one source'):
        hook.locate_unit(tmp_path)


def test_hook_environment_clears_opposite_profile_and_sources(monkeypatch, tmp_path):
    monkeypatch.setenv('PREY_EDITION', 'whiplash')
    monkeypatch.setenv('PREY_LIFTED_EXTRA_FLAGS', '-fprofile-instr-use=whiplash.profdata')
    monkeypatch.setenv('PREY_LIFTED_SOURCES', 'wrong')
    monkeypatch.setenv('PREY_LIFTED_OPT_SKIP', 'wrong')
    env = build.hook_environment('base', tmp_path)
    assert env['PREY_EDITION'] == 'base'
    assert env['PREY_LIFTED_EXTRA_FLAGS'] == ''
    assert Path(env['PREY_LIFTED_SOURCES']) == ROOT / 'build/localflags-r/src'
    assert 'PREY_LIFTED_OPT_SKIP' not in env


def test_descriptor_headers_change_only_descriptor_stamps(tmp_path, monkeypatch):
    editions = tmp_path / 'android/editions'
    editions.mkdir(parents=True)
    gen = tmp_path / 'generated/preydll'
    gen.mkdir(parents=True)
    for name in ('recomp_hosted.h', 'recomp_dispatch.h'):
        (gen / name).write_text('old')
    src = editions / 'base.c'
    src.write_text('descriptor')
    obj = tmp_path / 'base.o'
    monkeypatch.setattr(build, 'ROOT', tmp_path)
    def compile(cmd, **kwargs):
        Path(cmd[-1]).write_bytes(b'object')
        return SimpleNamespace(returncode=0)
    monkeypatch.setattr(build.subprocess, 'run', compile)
    assert build.compile_one(Path('cc'), Path('c++'), [], src, obj)[1] == 'compiled'
    assert build.compile_one(Path('cc'), Path('c++'), [], src, obj)[1] == 'reused'
    (gen / 'recomp_hosted.h').write_text('new')
    assert build.compile_one(Path('cc'), Path('c++'), [], src, obj)[1] == 'compiled'
    other = editions / 'profile.c'
    other.write_text('writer')
    obj2 = tmp_path / 'profile.o'
    assert build.compile_one(Path('cc'), Path('c++'), [], other, obj2)[1] == 'compiled'
    (gen / 'recomp_hosted.h').write_text('newer')
    assert build.compile_one(Path('cc'), Path('c++'), [], other, obj2)[1] == 'reused'


def test_profile_marker_adopts_then_invalidates_all_units_without_digest_change(tmp_path, monkeypatch):
    profile = tmp_path / 'prey.profdata'
    profile.write_bytes(b'first')
    flags = ('-fprofile-instr-use=' + str(profile),)
    cl.profile_digest.cache_clear()
    cl.profile_stale.cache_clear()
    assert not cl.profile_stale(tmp_path, flags)
    assert (tmp_path / '.prey-profile-sha256').read_text().strip() == hashlib.sha256(b'first').hexdigest()
    profile.write_bytes(b'second')
    # One invocation keeps one content digest; the next invocation notices replacement.
    assert not cl.profile_stale(tmp_path, flags)
    cl.profile_digest.cache_clear()
    cl.profile_stale.cache_clear()
    assert cl.profile_stale(tmp_path, flags)
    monkeypatch.setattr(cl, 'OUT', tmp_path)
    monkeypatch.setattr(cl, 'EXTRA_FLAGS', list(flags))
    monkeypatch.setattr(cl, 'RUNTIME_HEADERS', [])
    monkeypatch.setattr(cl, 'unit_flags', lambda *a: list(flags))
    def compile(cmd, **kwargs):
        Path(cmd[-1]).write_bytes(b'new object')
        return SimpleNamespace(returncode=0)
    monkeypatch.setattr(cl.subprocess, 'run', compile)
    for name in ('a', 'b', 'recomp_imports'):
        src = tmp_path / (name + '.c')
        src.write_bytes(b'unit')
        stamp = hashlib.sha256(b'unit')
        stamp.update('\0'.join(flags).encode())
        (tmp_path / (name + '.o')).write_bytes(b'old')
        (tmp_path / (name + '.stamp')).write_text(stamp.hexdigest())
        assert cl.compile_one(src)[1] == 'compiled'
        assert (tmp_path / (name + '.stamp')).read_text().strip() == stamp.hexdigest()


def test_hosted_tail_reversion_survives_second_pass(tmp_path, monkeypatch):
    path = tmp_path / 'recomp_funcs_0000.c'
    path.write_text('L_000180C55090(c); return;\npush64(c, 0x180123456ull); L_000180C55090(c);\n')
    monkeypatch.setattr(dc, 'entries', lambda: set(range(100000)) | {0x180C55090})
    monkeypatch.setattr(dc, 'host_addresses', lambda: {0x180C55090})
    monkeypatch.setattr(dc, 'write_hosted_header', lambda hosted: None)
    assert dc.transform(paths=[path])['reverted'] == 2
    first = path.read_bytes()
    assert b'dispatch(c, 0x180C55090ull); return;' in first
    assert dc.transform(paths=[path])['reverted'] == 0
    assert path.read_bytes() == first


def test_mip_hook_rebuilds_after_profile_content_change(tmp_path, monkeypatch):
    source_dir = tmp_path / 'sources'
    source_dir.mkdir()
    unit = 'recomp_funcs_0299'
    source = ('#include "cpu64.h"\nvoid function(CPU *c) {\n' + hook.MARK + ' */ ' + hook.READ + ';\n}\n').encode()
    (source_dir / (unit + '.c')).write_bytes(source)
    profile = tmp_path / 'prey.profdata'
    profile.write_bytes(b'current profile')
    flags = ['-fprofile-instr-use=' + str(profile)]
    base = tmp_path / 'objects'
    out = tmp_path / 'objects-tex'
    base.mkdir(); out.mkdir()
    current = hashlib.sha256(profile.read_bytes()).hexdigest()
    (base / '.prey-profile-sha256').write_text(current)
    (out / '.prey-profile-sha256').write_text('older profile')
    (out / (unit + '.o')).write_bytes(b'old hook')
    monkeypatch.setattr(hook, 'SOURCES', source_dir)
    monkeypatch.setattr(hook, 'PATCHED', tmp_path / 'patched')
    monkeypatch.setattr(hook, 'base_flags', lambda *args: flags)
    monkeypatch.setattr(cl, 'RUNTIME_HEADERS', [])
    (out / (unit + '.stamp')).write_text(hook.digest(hook.patch(source.decode()).encode(), flags))
    calls = []
    def compile(cmd, **kwargs):
        calls.append(cmd)
        Path(cmd[-1]).write_bytes(b'new hook')
        return SimpleNamespace(returncode=0)
    monkeypatch.setattr(hook.subprocess, 'run', compile)
    cl.profile_digest.cache_clear(); cl.profile_stale.cache_clear()
    hook.ensure(base, out)
    assert len(calls) == 1 and (out / (unit + '.o')).read_bytes() == b'new hook'
    assert (out / '.prey-profile-sha256').read_text().strip() == current


def test_gfx_interns_payloads_across_editions_without_changing_patches(tmp_path):
    original = b'abcdef'
    a = [('a.gfx', 6, gfx.fnv1a(original), 7, [(1, 2, b'xyz'), (5, 1, b'!')])]
    b = [('b.gfx', 6, gfx.fnv1a(original), 7, [(1, 2, b'xyz')])]
    base = tmp_path / 'prey_gfx_mods.inc'
    moon = tmp_path / 'prey_whiplash_gfx_mods.inc'
    originals = {'a.gfx': original, 'b.gfx': original}
    gfx.write_generated(a, out=base, originals=originals)
    gfx.write_generated(b, prefix='whiplash_gfx_mod', out=moon, originals=originals)
    shared = (tmp_path / 'prey_gfx_deltas.inc').read_text()
    assert shared.count('static const GfxDelta ') == 2
    assert gfx.write_generated(a, out=base, check=True, originals=originals)
    assert gfx.apply(b'abcdef', a[0][4]) == b'axyzde!'


def test_compiler_resolves_ndk_from_sdk_without_account_path(tmp_path):
    env = dict(os.environ, ANDROID_SDK=str(tmp_path), PREY_EDITION='base', PREY_LIFTED_EXTRA_FLAGS='')
    env.pop('ANDROID_NDK', None)
    code = 'import sys; sys.path.insert(0,"tools"); import compile_lifted as c; print(c.NDK)'
    result = subprocess.run([sys.executable, '-B', '-c', code], cwd=ROOT, env=env, capture_output=True, text=True, check=True)
    assert Path(result.stdout.strip()) == tmp_path / 'ndk/27.2.12479018'


def test_native_descriptor_validation_and_profile_snapshot(tmp_path):
    runner, work = [], str(tmp_path)
    if os.name == 'nt':
        runner = ['wsl', '--cd', str(ROOT), '--exec']
        work = subprocess.check_output([*runner, 'wslpath', '-u', work], text=True).strip()
    exe = work + '/review2-native'
    subprocess.run([*runner, 'cc', '-D_GNU_SOURCE', '-std=c11', '-O2', '-ffunction-sections', '-fdata-sections',
                    '-Iandroid/host', '-Inative/runtime64', 'tests/test_review2_native.c', '-Wl,--gc-sections',
                    '-pthread', '-ldl', '-o', exe], cwd=ROOT, check=True)
    result = subprocess.run([*runner, exe, work + '/snapshot.profraw'], cwd=ROOT, capture_output=True, text=True, check=True)
    assert 'REVIEW2_NATIVE_OK' in result.stdout
