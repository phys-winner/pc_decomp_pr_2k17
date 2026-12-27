"""One system Back is one key for the game: Android 16 reports it to GameActivity.gameBack() and to the native queue."""
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
CHECK = r'''
#include <assert.h>
enum { AKEYCODE_BACK=4, AKEYCODE_DEL=67, AKEYCODE_ESCAPE=111, AINPUT_SOURCE_KEYBOARD=0x101, AINPUT_SOURCE_GAMEPAD=0x401 };
@FUNCTION@
int main(void) {
    assert(system_back(AKEYCODE_BACK, AINPUT_SOURCE_KEYBOARD, 36) && system_back(AKEYCODE_BACK, 0, 37));
    /* Before Android 16 only this queue gets the key. */
    assert(!system_back(AKEYCODE_BACK, AINPUT_SOURCE_KEYBOARD, 35) && !system_back(AKEYCODE_BACK, AINPUT_SOURCE_KEYBOARD, 30));
    /* A controller's Back button and all other keys go on as before. */
    assert(!system_back(AKEYCODE_BACK, AINPUT_SOURCE_GAMEPAD, 36) && !system_back(AKEYCODE_BACK, 0x501, 36));
    assert(!system_back(AKEYCODE_ESCAPE, AINPUT_SOURCE_KEYBOARD, 36) && !system_back(AKEYCODE_DEL, AINPUT_SOURCE_KEYBOARD, 36));
    return 0;
}
'''


def test_which_back_is_left_to_the_activity(tmp_path):
    zig = shutil.which('zig')
    assert zig, 'zig cc required'
    function = re.search(r'static int system_back\(.*?\n\}\n', APP, re.S).group(0)
    source, program = tmp_path / 'back.c', tmp_path / 'back.exe'
    source.write_text(CHECK.replace('@FUNCTION@', function), encoding='utf-8')
    subprocess.run([zig, 'cc', '-std=c11', '-Wall', '-Wextra', '-Werror', str(source), '-o', str(program)], check=True)
    subprocess.run([str(program)], check=True)


def test_the_key_is_dropped_before_the_queue_and_the_callback_stays():
    handler = APP[APP.index('static int32_t input(struct android_app *app, AInputEvent *native) {'):]
    keys = handler[handler.index('int keycode = AKeyEvent_getKeyCode(native);\n        if (keycode == AKEYCODE_F12'):]
    drop = keys.index('if (system_back(keycode, AInputEvent_getSource(native), android_get_device_api_level())) return 0;')
    assert drop < keys.index('push(c, (FrostpunkAndroidEvent){')
    activity = (ROOT / 'android/app/GameActivity.java').read_text(encoding='utf-8')
    assert 'PRIORITY_DEFAULT, this::gameBack);' in activity
    # A system that does not use the callback hands the key, which is left unhandled here, to onBackPressed().
    assert re.search(r'public void onBackPressed\(\) \{[^}]*\bgameBack\(\);', activity)
    assert 'press(play ? KeyEvent.KEYCODE_ESCAPE : KeyEvent.KEYCODE_DEL);' in activity
