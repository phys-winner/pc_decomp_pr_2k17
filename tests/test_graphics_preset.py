"""Exercise the saved-profile rewrite using the actual Java implementation."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    java = Path(os.environ["JAVA_HOME"]) / "bin"
    with tempfile.TemporaryDirectory(prefix="prey-graphics-preset-") as folder:
        work = Path(folder)
        fixture = work / "GraphicsPresetCheck.java"
        fixture.write_text(r'''package com.prey.staticrecomp;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.Arrays;
public class GraphicsPresetCheck {
    public static void main(String[] args) throws Exception {
        Path cfg = Paths.get(args[0]).resolve("profile/game.cfg");
        // Old Auto/missing/zero choices and every explicit selection survive both toggle directions.
        String[] scales = {null, "", "auto", "0", "invalid", "20", "25", "35", "50", "75", "100"};
        for (String scale : scales) for (int override : new int[]{0, 20, 50, 100}) {
            int expected = override != 0 ? override : (scale != null && scale.matches("20|25|35|50|75|100"))
                ? Integer.parseInt(scale) : 50;
            for (boolean potato : new boolean[]{false, true, false, true}) {
                if (potato) GraphicsPreset.forceLowest(cfg);
                else GraphicsPreset.prepare(cfg, 1, false);
                assert GraphicsPreset.renderScale(scale, override) == expected : scale + "/" + override;
            }
        }
        Files.delete(cfg);
        assert GraphicsPreset.forceLowest(cfg).equals("potato-low");
        assert new String(Files.readAllBytes(cfg), StandardCharsets.ISO_8859_1)
            .contains("sys_spec = 1");
        String original = "; sys_spec = 4\r\nSYS_SPEC = 3 ; quality\r\n"
            + "sys_spec_Shadows = 4\r\nsys_spec_Texture = 2\r\n"
            + "r_Width = 1200\r\nr_Height = 540\r\nplayer_name = caf\u00e9\r\n";
        Files.write(cfg, original.getBytes(StandardCharsets.ISO_8859_1));
        assert GraphicsPreset.forceLowest(cfg).equals("potato-low");
        String expected = original.replace("SYS_SPEC = 3", "SYS_SPEC = 1")
            .replace("sys_spec_Shadows = 4", "sys_spec_Shadows = 1")
            .replace("sys_spec_Texture = 2", "sys_spec_Texture = 1");
        byte[] saved = Files.readAllBytes(cfg);
        assert Arrays.equals(saved, expected.getBytes(StandardCharsets.ISO_8859_1));
        assert GraphicsPreset.forceLowest(cfg).equals("potato-unchanged");
        assert Arrays.equals(saved, Files.readAllBytes(cfg));
        Files.write(cfg, "sys_spec_Shadows = 4\n".getBytes(StandardCharsets.ISO_8859_1));
        GraphicsPreset.forceLowest(cfg);
        String added = new String(Files.readAllBytes(cfg), StandardCharsets.ISO_8859_1);
        assert added.contains("sys_spec_Shadows = 1") && added.contains("sys_spec = 1");
        try (java.util.stream.Stream<Path> files = Files.list(cfg.getParent())) {
            assert files.count() == 1 : "temporary file left behind";
        }
        System.out.println("Graphics preset: create, force Low, preserve settings/encoding, repeat, missing master passed");
    }
}
''', encoding="utf-8")
        subprocess.run([str(java / "javac.exe"), "--release", "8", "-encoding", "UTF-8",
                        "-d", str(work), str(ROOT / "android/app/GraphicsPreset.java"),
                        str(fixture)], check=True)
        subprocess.run([str(java / "java.exe"), "-ea", "-cp", str(work),
                        "com.prey.staticrecomp.GraphicsPresetCheck", str(work)], check=True)


if __name__ == "__main__":
    main()


def test_graphics_preset_and_saved_resolution():
    main()
