"""A command list plays its frequent methods straight to the immediate context (deferred.cpp, replay_direct).  They have to make
the same calls as the COM entry of that context (com.cpp, context_call_inner), with the same arguments in the same places."""
import re
from pathlib import Path

LIB = Path(__file__).resolve().parents[1] / 'android/vulkan/lib'
STAGES = {'VS': {7, 11, 25, 26}, 'PS': {8, 9, 10, 16}, 'GS': {22, 23, 31}, 'HS': {59, 60, 62}, 'DS': {63, 64, 66}}


def body(source, start):
    text = source[source.index(start):]
    depth = 0
    for i, c in enumerate(text):
        depth += (c == '{') - (c == '}')
        if c == '}' and not depth: return text[:i + 1]


def cases(text):
    """{slot: source of its case}"""
    found, slots = {}, []
    marks = list(re.finditer(r'\bcase (\d+):', text))
    for mark, after in zip(marks, marks[1:] + [None]):
        slots.append(int(mark[1]))
        code = text[mark.end():after.start() if after else len(text)]
        if code.strip():
            for s in slots: found[s] = code
            slots = []
    return found


def calls(code):
    """The context methods a case calls, with arguments in one notation: a1, a2, .. for the arguments of the COM call."""
    code = re.sub(r'reinterpret_cast<const uint(?:64|32)_t\*>', '', code)
    out = []
    for m in re.finditer(r'g_ctx\.(\w+)\(', code):
        at, depth = m.end(), 1
        while depth: depth += (code[at] == '(') - (code[at] == ')'); at += 1
        args = code[m.end():at - 1]
        args = re.sub(r'arg\(c, (\d+)\)', r'a\1', args)
        args = re.sub(r'\ba\[(\d+)\]', r'a\1', args)
        args = re.sub(r'\bx\b', 'uint32_t(a1)', re.sub(r'\by\b', 'uint32_t(a2)', args)).replace('d3d::', '')
        out.append((m[1], re.sub(r'\s+', ' ', args)))
    return out


def test_direct_replay_makes_the_calls_of_the_com_entry():
    direct = cases(body((LIB / 'deferred.cpp').read_text(encoding='utf-8'), 'bool replay_direct('))
    com = cases(body((LIB / 'com.cpp').read_text(encoding='utf-8'), 'bool context_call_inner('))
    assert len(direct) == 30
    stage_of = {s: name for name, slots in STAGES.items() for s in slots}
    for slot, code in direct.items():
        ours, theirs = calls(code), calls(com[slot])
        assert ours and [n for n, _ in ours] == [n for n, _ in theirs][:1], slot
        if slot == 18: continue                       # a loop over three arrays: compared by eye and by the PC harness
        mine, other = ours[0][1], theirs[0][1]
        if slot in stage_of:
            assert mine.split(',')[0] == stage_of[slot], slot
            mine, other = mine.split(',', 1)[1], other.split(',', 1)[1]
        assert mine == other, slot


def test_the_hunt_and_the_measuring_arm_take_the_com_way():
    source = (LIB / 'context.cpp').read_text(encoding='utf-8')
    assert re.search(r'bool Context::direct_lists\(\) const \{ return !hunt_mode && ', source)
    assert 'if (direct && replay_direct(cmd)) continue;' in (LIB / 'deferred.cpp').read_text(encoding='utf-8')
