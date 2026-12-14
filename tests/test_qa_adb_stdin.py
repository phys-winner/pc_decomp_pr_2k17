import os
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'tools'))
import qa_play  # noqa: E402
import qa_saves  # noqa: E402


@pytest.mark.parametrize('module', [qa_play, qa_saves])
@pytest.mark.parametrize('blob', [b'ELF\x1arest', b'line\r\n'])
def test_binary_stdin_through_adb_shell_is_refused(monkeypatch, module, blob):
    monkeypatch.setattr(module, 'device', 'serial-for-test', raising=False)
    monkeypatch.setattr(module.subprocess, 'run', lambda *a, **k: pytest.fail('adb must not run'))
    with pytest.raises(ValueError, match='binary stdin'):
        module.adb('shell', 'run-as x tar -xf -', data=blob)
