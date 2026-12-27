"""Run RDVK's actual present pipelines offscreen (Windows, SwiftShader or system Vulkan)."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
LIB = ROOT / 'android/vulkan/lib'
sys.path.insert(0, str(ROOT / 'tools'))
import build_rdvk


def test_present_rotation(tmp_path, monkeypatch):
    zig = shutil.which('zig')
    headers = ROOT / 'third_party/dxvk/include/vulkan/include'
    if not zig or sys.platform != 'win32' or not (headers / 'vulkan/vulkan.h').exists():
        pytest.skip('requires Zig, Windows and Vulkan headers')
    try:
        tools = build_rdvk.ndk() / 'shader-tools/windows-x86_64'
    except (FileNotFoundError, SystemExit):
        pytest.skip('requires Android NDK')
    if not (tools / 'glslc.exe').exists():
        pytest.skip('requires NDK glslc')
    monkeypatch.setattr(build_rdvk, 'GEN', tmp_path)
    build_rdvk.shaders()
    source = (LIB / 'present.cpp').read_text()
    capture = (LIB / 'screenshot.inc').read_text()
    # Use the shipping pipeline specialization, viewport, draw and readback indexing.
    parts = [source[source.index('struct FsrPass'):source.index('void destroy_swapchain(')],
             source[source.index('VkSurfaceTransformFlagBitsKHR requested_transform('):source.index('bool create_swapchain(')],
             capture[capture.index('static size_t screenshot_index'):capture.index('struct ScreenshotFrame')]]
    (tmp_path / 'present_test.inc').write_text('\n'.join(parts))
    exe = tmp_path / 'present.exe'
    subprocess.run([zig, 'c++', '-std=c++17', '-O0', '-I', str(tmp_path), '-I', str(LIB.parent), '-I', str(headers),
                    str(ROOT / 'tests/present_rotation.cpp'), '-o', str(exe)], check=True)
    drivers = sorted(Path(os.environ['LOCALAPPDATA']).glob('Chromium/Application/*/vk_swiftshader.dll'))
    ran = False
    for driver in [*drivers[-1:], 'vulkan-1.dll']:
        result = subprocess.run([exe, driver], timeout=20)
        if result.returncode == 77:
            continue
        result.check_returncode()
        ran = True
    if not ran:
        pytest.skip('no Vulkan 1.3 device')
