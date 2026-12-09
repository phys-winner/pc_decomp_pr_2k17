"""Touch overlay must survive menu fscommands sent during play (2026-12-09 regression)."""
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[1]


def _function(text, name):
    start = text.index(name)
    depth = 0
    for i in range(text.index("{", start), len(text)):
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        if depth == 0:
            return text[start:i + 1]
    raise AssertionError(name)


def test_modal_latch_ignored_while_cursor_hidden():
    body = _function((ROOT / "android/app/app.c").read_text(encoding="utf-8"), "void prey_touch_modal(void)")
    guard = body.index("ui_cursor_count")
    latch = body.index("__atomic_store_n(&ui_modal, 1")
    assert guard < latch
    assert re.search(r"ui_cursor_count[^;]*\)\s*<\s*0\)\s*\{[^}]*return;", body, re.S)


def test_reload_on_by_default_with_weapon():
    text = (ROOT / "android/app/TouchControls.java").read_text(encoding="utf-8")
    line = next(l for l in text.splitlines() if "case TouchInput.RELOAD: return" in l)
    assert "CAP_FIRE" in line and "CAP_WEAPON" in line and "CAP_RELOAD" in line
    layout = (ROOT / "android/app/TouchLayout.java").read_text(encoding="utf-8")
    assert "RELOAD" in layout
