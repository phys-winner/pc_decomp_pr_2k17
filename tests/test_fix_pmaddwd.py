"""PMADDWD unsigned-sum rewrite. Synthetic text only; no production trees."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import fix_pmaddwd
from lift_prey import PreyLifter


OLD = (
    " c->xmm[2].i32[1] = (int32_t)_d.i16[2] * _s.i16[2]"
    " + (int32_t)_d.i16[3] * _s.i16[3];"
)
NEW = (
    " c->xmm[2].u32[1] = (uint32_t)((int32_t)_d.i16[2] * _s.i16[2])"
    " + (uint32_t)((int32_t)_d.i16[3] * _s.i16[3]);"
)


def test_rewrite_and_idempotence_leave_other_lines():
    text = "keep();\n" + OLD + "\n" + "also((int32_t)_d.i16[0] * _s.i16[0]);\n"
    out, n = fix_pmaddwd.transform(text)
    assert n == 1
    assert NEW in out
    assert "also((int32_t)_d.i16[0] * _s.i16[0]);" in out
    assert "keep();" in out
    assert ".i32[" not in out
    again, n2 = fix_pmaddwd.transform(out)
    assert n2 == 0 and again == out


def test_lifter_emits_unsigned_sum():
    lifter = PreyLifter(image_size=0x10000, image_base=0x180000000)
    body = lifter.lift_function(bytes.fromhex("660ff5c1c3"), 0x180001000)
    assert "c->xmm[0].u32[3] = (uint32_t)((int32_t)_d.i16[6] * _s.i16[6])" in body
    assert ".i32[" not in body
    assert fix_pmaddwd.transform(body) == (body, 0)
