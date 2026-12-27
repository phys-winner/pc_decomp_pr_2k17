"""The launcher and the native host pin the same PreyDll.dll of each edition, and a start that stops
before the first picture names its reason."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DLL = 'Binaries/Danielle/x64/Release/PreyDll.dll'


def read(name):
    return (ROOT / name).read_text(encoding='utf-8')


def native_hash(edition):
    found = re.findall(r'\.dll_sha256\s*=\s*"([0-9a-f]{64})"', read(f'android/editions/{edition}.c'))
    assert len(found) == 1, edition
    return found[0]


def test_launcher_and_host_pin_the_same_files():
    parts = [p for d in json.loads(read('android/port.json'))['distributions'] for p in d['parts']]
    assert len(parts) == 1
    part = parts[0]
    assert part['sha256'] == {DLL: native_hash('base'), 'Whiplash/' + DLL: native_hash('whiplash')}
    # Every edition has its pin: an edition added without one would start with any DLL.
    assert set(part['requiredByEdition']) == {'base', 'whiplash'}
    for files in part['requiredByEdition'].values():
        assert len(set(files) & set(part['sha256'])) == 1


def test_a_native_mismatch_uses_the_launchers_words():
    host, activity = read('android/host/bootstrap.c'), read('android/app/GameActivity.java')
    prefix = re.search(r'reason\.startsWith\("([^"]+)"\)', activity).group(1)
    assert f'stop("{prefix} does not match selected edition")' in host
    assert f'"{DLL}"' in activity


def test_a_stop_before_the_first_frame_reaches_the_launcher():
    host, app, activity = read('android/host/bootstrap.c'), read('android/app/app.c'), read('android/app/GameActivity.java')
    fail = host[host.index('static _Noreturn void fail('):host.index('#define stop(')]
    assert fail.index('fflush(stderr)') < fail.index('prey_start_stopped(reason)') < fail.index('_Exit(code)')
    report = host[host.index('void prey_start_stopped('):host.index('static _Noreturn void fail(')]
    assert report.index('prey_last_present_ns') < report.index('prey_android_start_failed(text)'), 'only while the player has seen nothing'
    bridge = app[app.index('void prey_android_start_failed('):]
    assert '"onStartFailed", "(Ljava/lang/String;)V"' in bridge[:bridge.index('\n}\n')]
    assert 'public void onStartFailed(String reason)' in activity
    created = activity[activity.index('launch = Launch.attach(this);'):]
    assert created.index('launch.archiveProblem()') < created.index('super.onCreate(state)')
    # A start whose process ended comes back from the recent apps with a used reservation: to the launcher at once.
    assert created.index('launch = null;') < created.index('Launch.reopen(this);') < created.index('launch.archiveProblem()')
    failed = activity[activity.index('public void onStartFailed(String reason)'):]
    failed = failed[:failed.index('\n    }\n')]
    assert 'else Launch.refused(this, reason);' in failed, 'also without the launcher\'s record (a tool\'s start)'
    launch = read('android/launcher/android/src/port/launcher/Launch.java')
    reopen = launch[launch.index('public static void reopen(Activity activity)'):]
    assert 'getStringExtra(GameAccess.EXTRA) == null) return;' in reopen[:reopen.index('leave(')], 'tools start without a reservation'
    refused = launch[launch.index('public static void refused(Activity activity, String reason)'):]
    refused = refused[:refused.index('\n    }\n')]
    assert refused.index('recordStart(') < refused.index('recordFailure(') < refused.index('leave('), 'the old record may have reached=1'
