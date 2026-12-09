"""Compile the pure live-console parser with the project's host compiler."""
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_qa_live_parser():
    source = r'''
#include "android/host/prey_qa_live.h"
#include <assert.h>
static QaLiveQueue q;
static unsigned rejects;
static void reject(const char *reason) { assert(reason); ++rejects; }
int main(void) {
    const char input[] = "\r\n//comment\r\n\n#System.LogAlways(\"QA\");\tfoo\r\nlast";
    prey_qa_live_parse(&q, input, sizeof input - 1, 0, reject);
    assert(q.count == 2 && rejects == 0);
    assert(!strcmp(q.text + q.offsets[0], "#System.LogAlways(\"QA\");\tfoo"));
    assert(!strcmp(q.text + q.offsets[1], "last"));
    char longline[1002];
    memset(longline, 'x', sizeof longline);
    prey_qa_live_parse(&q, longline, 1000, 0, reject);
    assert(q.count == 1 && strlen(q.text) == 1000);
    prey_qa_live_parse(&q, longline, 1001, 0, reject);
    assert(q.count == 0 && rejects == 1);
    const char controls[] = "a\001b\nzero\0byte\nok\n";
    prey_qa_live_parse(&q, controls, sizeof controls - 1, 0, reject);
    assert(q.count == 1 && rejects == 3 && !strcmp(q.text, "ok"));
    char cap[QA_LIVE_CAP + 20];
    for (unsigned i = 0; i < sizeof cap; ++i) cap[i] = i % 2 ? '\n' : 'x';
    prey_qa_live_parse(&q, cap, sizeof cap, 0, reject);
    assert(q.count == QA_LIVE_LINES && rejects == 4);
    cap[QA_LIVE_CAP - 1] = 'x';
    prey_qa_live_parse(&q, cap, sizeof cap, 0, reject);
    assert(q.count == QA_LIVE_LINES - 1 && rejects == 5);
    return 0;
}
'''
    zig = shutil.which("zig")
    if not zig:
        raise RuntimeError("zig cc is required")
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / "qa_live.c"
        path.write_text(source, encoding="utf-8")
        binary = Path(folder) / "qa_live.exe"
        subprocess.run([zig, "cc", "-Werror", "-I", str(ROOT), str(path), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
