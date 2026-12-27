"""Every upscaler the launcher offers is known to native code and ships its licence."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LICENCES = {"bilinear": None, "fsr1": "FSR1.txt", "sgsr1": "SGSR1.BSD-3-Clause.txt"}


def option():
    found = []

    def walk(node):
        if isinstance(node, dict):
            if node.get("key") == "upscaler":
                found.append(node)
            for value in node.values():
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)

    walk(json.loads((ROOT / "android/port.json").read_text(encoding="utf-8")))
    assert len(found) == 1
    return found[0]


def test_choices_have_packaged_licences():
    build = (ROOT / "tools/build_android.py").read_text(encoding="utf-8")
    values = [choice["value"] for choice in option()["choices"]]
    assert set(values) == set(LICENCES)
    for value in values:
        licence = LICENCES[value]
        if licence:
            assert (ROOT / "licenses" / licence).stat().st_size > 200
            assert re.search(rf'ROOT / "licenses" / "{re.escape(licence)}"', build), licence


def test_every_language_names_both_upscalers():
    hint = option()["hint"]
    for language, text in hint.items():
        assert "FSR 1" in text and "SGSR 1" in text, language
