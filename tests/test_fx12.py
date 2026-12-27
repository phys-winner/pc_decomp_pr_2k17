"""Instructions-menu lease and the default camera button vs the subtitle band."""
import re
from pathlib import Path

from tools.gfx_rules import RULES

ROOT = Path(__file__).resolve().parents[1]


def test_instructions_menu_has_pause_lease():
    chunks = [new for _, _, new in RULES["danielle_tutoriallist.gfx"]]
    text = "\n".join(chunks)
    assert 'fscommand("portPauseMenu","1|5")' in text
    assert 'fscommand("portPauseMenu","0|5")' in text
    assert "_root.list.isOpenBool" in text
    assert "portPauseTick" in text
    app = (ROOT / "android/app/app.c").read_text(encoding="utf-8")
    bridge = (ROOT / "android/host/prey_input_bridge.c").read_text(encoding="utf-8")
    assert "ui_pause_until[6]" in app
    assert "prey_touch_instructions_menu" in app and "prey_touch_instructions_menu" in bridge
    assert "args[2] == '5'" in bridge


def _floats(text, name):
    body = re.search(r"static final float\[\] %s = \{([^}]+)\}" % name, text).group(1)
    return [float(part.strip()) for part in body.split(",") if part.strip()]


def _ints(text, name):
    body = re.search(r"static final int\[\] %s = \{([^}]+)\}" % name, text).group(1)
    names = {"BOTTOM_RIGHT": 0, "BOTTOM_LEFT": 1, "TOP_LEFT": 2, "TOP_RIGHT": 3}
    return [names[part.strip()] for part in body.split(",") if part.strip()]


def _bools(text):
    body = re.search(r"static final boolean\[\] HIDDEN = \{([^}]+)\}", text).group(1)
    return [part.strip() == "true" for part in body.split(",") if part.strip()]


def _rects(width, height, density, scale, left_handed=False):
    text = (ROOT / "android/app/TouchLayout.java").read_text(encoding="utf-8")
    dx, dy, size = _floats(text, "DX"), _floats(text, "DY"), _floats(text, "SIZE")
    corner, hidden = _ints(text, "CORNER"), _bools(text)
    hidden[19] = False  # the camera button is optional: its place once the player shows it
    names = {
        "FIRE": 0, "JUMP": 2, "ALT": 1, "DUCK": 3, "WEAPON": 5, "USE": 4, "SPECIAL": 18,
        "RELOAD": 6, "FIRE2": 13, "SPRINT": 7, "MORE": 8, "PAUSE": 9, "TAB": 10,
        "LEAN_LEFT": 11, "LEAN_RIGHT": 12, "STICK": 14, "FLASHLIGHT": 15,
        "PREVIOUS_WEAPON": 16, "NEXT_WEAPON": 17, "SCREENSHOT": 19,
    }
    order = [names[part.strip()] for part in re.search(r"static final int\[\] ORDER = \{([^}]+)\}", text).group(1).split(",")]
    mirrored = set(range(0, 8)) | set(range(11, 15)) | {16, 17, 18}
    limit = max(0.5, (height / density - 40) / 266)
    scale = max(0.5, min(scale, limit))

    def anchor(control):
        spot = corner[control]
        if left_handed and control in mirrored:
            spot = {0: 1, 1: 0, 2: 3, 3: 2}[spot]
        spacing = max(scale, 44 / 56) if control in mirrored else 1
        column = control
        if left_handed and control == 16:
            column = 17
        if left_handed and control == 17:
            column = 16
        ox = dx[column] * density * spacing
        oy = dy[control] * density * spacing
        x = width - ox if spot in (0, 3) else ox
        y = height - oy if spot in (0, 1) else oy
        return x, y

    def diameter(control):
        return max(44, size[control] * (scale if control in mirrored else 1)) * density

    def overlaps(a, b, gap):
        return a[0] < b[2] + gap and a[2] + gap > b[0] and a[1] < b[3] + gap and a[3] + gap > b[1]

    def place(cx, cy, diam, occupied):
        def box(x, y):
            return (x, y, x + diam, y + diam)
        preferred = box(cx - diam / 2, cy - diam / 2)
        if all(not overlaps(preferred, other, 4 * density) for other in occupied):
            return preferred
        best, score = None, float("inf")
        step = 4 * density
        y = 0
        while y <= height - diam + 0.01:
            x = 0
            while x <= width - diam + 0.01:
                dist = (x + diam / 2 - cx) ** 2 + (y + diam / 2 - cy) ** 2
                if dist < score:
                    candidate = box(x, y)
                    if all(not overlaps(candidate, other, 4 * density) for other in occupied):
                        best, score = candidate, dist
                x += step
            y += step
        return best

    occupied = []
    placed = {}
    for control in order:
        if hidden[control]:
            continue
        cx, cy = anchor(control)
        rect = place(cx, cy, diameter(control), occupied)
        assert rect is not None, control
        occupied.append(rect)
        placed[control] = rect
    return placed


def test_default_camera_misses_subtitle_band_and_other_buttons():
    # Bottom-centre band covering UI 75% and UI 100% subtitle lines.
    screens = [
        (2780, 1264, density) for density in (2.625, 2.75, 3.0, 3.5)
    ] + [
        (1920, 1200, density) for density in (1.5, 2.0)
    ] + [
        (2560, 1600, density) for density in (1.5, 2.0, 2.5)
    ] + [
        (1600, 1000, density) for density in (1.0, 1.5)
    ]
    for width, height, density in screens:
        for scale in (0.75, 1.0):
            for hand in (False, True):
                placed = _rects(width, height, density, scale, hand)
                camera = placed[19]
                band = (width * 0.15, height * 0.76, width * 0.85, height)
                assert camera[2] <= band[0] or camera[0] >= band[2] or camera[3] <= band[1] or camera[1] >= band[3], (
                    width, height, density, scale, hand, camera)
                for control, rect in placed.items():
                    if control == 19:
                        continue
                    assert camera[2] <= rect[0] or camera[0] >= rect[2] or camera[3] <= rect[1] or camera[1] >= rect[3]
