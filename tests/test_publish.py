"""Publication checks exercise private data and the intentional guest/licence exceptions."""
import importlib.util
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('check_publish', ROOT / 'tools/check_publish.py')
check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check)


def test_private_values_detected_without_echoing_them():
    samples = [
        'C:' + '/Users/' + 'Private/source',
        '/home/' + 'private/work',
        '.'.join(('192', '168', '7', '15')),
        'dev' + '@example.net',
        'adb -s ' + '1234abcd',
        'DEV = ' + repr('1234abcd'),
        '-----BEGIN ' + 'RSA PRIVATE KEY-----',
        'ghp_' + 'a' * 40,
    ]
    for sample in samples:
        findings = check.scan('tools/example.py', sample.encode())
        assert findings, sample
        assert all(sample not in str(f) for f in findings)


def test_guest_paths_and_legal_attribution_survive():
    guest = ('C:' + '/' + '/'.join(('Users', 'Android', 'AppData'))).encode()
    assert not check.scan('android/host/bootstrap.c', guest)
    assert check.scan('tools/example.py', guest)
    assert not check.scan('licenses/vendor.txt', ('contact' + '@example.net').encode())
    assert check.scan('android/host/bootstrap.c', ('C:' + '/' + '/'.join(('Users', 'Private', 'secret'))).encode())


def test_publishable_untracked_and_ignored(tmp_path):
    subprocess.run(['git', 'init', '-q', str(tmp_path)], check=True)
    (tmp_path / '.gitignore').write_text('private\n')
    (tmp_path / 'private').write_text('input')
    (tmp_path / 'new.py').write_text('source')
    assert check.publishable(tmp_path) == ['.gitignore', 'new.py']
    (tmp_path / 'new.py').write_text('contact=' + repr('private' + '@example.net'))
    result = subprocess.run([sys.executable, str(ROOT / 'tools/check_publish.py'), '--root', str(tmp_path)],
                            capture_output=True, text=True)
    assert result.returncode == 1 and 'email' in result.stdout
    assert 'private' + '@example.net' not in result.stdout


def test_game_derived_outputs_are_rejected_on_published_paths(tmp_path):
    target = tmp_path / 'android' / 'host' / 'prey_extra_lifted.c'
    target.parent.mkdir(parents=True)
    target.write_text('int x;\n')
    assert check.derived_findings(tmp_path) == [('android/host/prey_extra_lifted.c', 1, 'game-derived output')]
    assert check.derived_findings(tmp_path / 'empty') == []


def test_current_manifest_and_readme_agree():
    manifest = ET.parse(ROOT / 'android/app/AndroidManifest.xml').getroot()
    android = '{http://schemas.android.com/apk/res/android}'
    assert manifest.get(android + 'versionCode') == '5'
    assert manifest.get(android + 'versionName') == '0.2-dev'
    assert '**Version: 0.2-dev (versionCode 5)**' in (ROOT / 'readme.md').read_text(encoding='utf-8')
