"""APK facts retain the signer across Android build-tools output formats."""
import importlib.util
from pathlib import Path
from subprocess import CompletedProcess

import pytest

SPEC = importlib.util.spec_from_file_location(
    "prey_update_manifest", Path(__file__).resolve().parents[1] / "android/launcher/tools/update_manifest.py")
updater = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(updater)


@pytest.mark.parametrize("prefix", ["Signer #1", "V3.0 Signer:"])
@pytest.mark.parametrize("returncode", [0, 1])
def test_apk_signer_formats(monkeypatch, prefix, returncode):
    digest = "ab" * 32
    badging = ("package: name='com.prey.staticrecomp' versionCode='5' versionName='0.2-dev'\n"
               "minSdkVersion:'30'\nnative-code: 'arm64-v8a'\n")
    monkeypatch.setattr(updater, "tool", lambda tools, name: name)
    def run(*args):
        if args[0] == "aapt2":
            return CompletedProcess(args, 0, badging, "")
        return CompletedProcess(args, returncode, f"{prefix} certificate SHA-256 digest: {digest}\n", "")
    monkeypatch.setattr(updater, "run", run)
    facts = updater.apk_facts(Path("prey.apk"), Path("build-tools"))
    assert facts["signer"] == (digest if returncode == 0 else None)
    assert facts["versionCode"] == 5
    assert facts["versionName"] == "0.2-dev"
    assert facts["package"] == "com.prey.staticrecomp"
