"""Compile an evenly spaced 20-unit sample plus every diagnostic-bearing unit.

Uses compile_lifted's NDK and standard flags, replacing only the edition include
directory. Base PGO and base address-specific Z-buffer instrumentation do not
apply. Objects and reports stay under build/whiplash-objects-test.
"""
import collections
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import re
import time

import compile_lifted as compiler
from prey_editions import ROOT, edition


def inventory(folder):
    result = dict(units=0, c_bytes=0, error_sites=0, warning_sites=0,
                  todo_sites=0, unknown_register_sites=0, unknown_condition_sites=0)
    result['all_c_bytes'] = sum(p.stat().st_size for p in folder.glob('*.c'))
    messages = collections.Counter()
    diagnostic_units = []
    for path in sorted(folder.glob('recomp_funcs_*.c')):
        text = path.read_text(encoding='utf-8')
        result['units'] += 1
        result['c_bytes'] += path.stat().st_size
        errors = text.count('/* ERROR')
        warnings = len(re.findall(r'/\*\s*(?:WARNING|WARN)\b', text))
        todos = re.findall(r'RECOMP_TODO\([^\n]*?"([^"]+)"', text)
        result['error_sites'] += errors
        result['warning_sites'] += warnings
        result['todo_sites'] += len(todos)
        result['unknown_register_sites'] += text.count('/* unknown reg ')
        result['unknown_condition_sites'] += text.count('/* unknown condition:')
        messages.update(todos)
        if errors or warnings or todos or '/* unknown reg ' in text or '/* unknown condition:' in text:
            diagnostic_units.append(path.name)
    result['todo_messages'] = dict(messages.most_common())
    result['guarded_division_todo_sites'] = sum(n for message, n in messages.items()
                                               if message.startswith(('div:', 'idiv:')))
    result['division_exception_guard_sites'] = sum(n for message, n in messages.items() if message.endswith(': #DE'))
    result['unknown_instruction_sites'] = result['todo_sites'] - result['guarded_division_todo_sites'] - messages.get('lift error', 0)
    result['explicit_unresolved_jump_table_diagnostics'] = sum(n for message, n in messages.items()
                                                            if 'jump table' in message.lower() or 'jumptable' in message.lower())
    result['diagnostic_units'] = diagnostic_units
    return result


def main():
    selected = edition('whiplash')
    sources = sorted(selected['restricted'].glob('recomp_funcs_*.c'))
    if len(sources) < 601:
        raise SystemExit('Whiplash restricted lift is incomplete')
    compiler.OUT = ROOT / 'build' / 'whiplash-objects-test'
    compiler.OUT.mkdir(parents=True, exist_ok=True)
    compiler.FLAGS = [flag for flag in compiler.FLAGS if flag != '-I' + str(compiler.GENERATED)]
    compiler.GENERATED = selected['generated']
    compiler.FLAGS += ['-I' + str(compiler.GENERATED)]
    compiler.EXTRA_FLAGS = []
    compiler.OPT_FLAGS = []
    compiler.ZBUF_GUARD_RIPS = ()
    report = dict(canonical=inventory(selected['generated']), restricted=inventory(selected['restricted']),
                  base_canonical=inventory(edition('base')['generated']),
                  base_restricted=inventory(edition('base')['restricted']))
    sample = {sources[round(i * (len(sources) - 1) / 19)].name for i in range(20)}
    names = sample | set(report['restricted']['diagnostic_units'])
    chosen = [p for p in sources if p.name in names]
    report['compile'] = dict(sample=sorted(sample), units=[p.name for p in chosen], jobs=2,
                             flags=compiler.FLAGS, ndk=str(compiler.NDK), results=[])
    output = compiler.OUT / 'verification.json'
    output.write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(f'COMPILE_START sample={len(sample)} diagnostics={len(report["restricted"]["diagnostic_units"])} total={len(chosen)} jobs=2', flush=True)
    started = time.monotonic()
    failed = 0
    with ThreadPoolExecutor(max_workers=2) as pool:
        futures = [pool.submit(compiler.compile_one, src) for src in chosen]
        for done, future in enumerate(as_completed(futures), 1):
            name, status, diagnostic = future.result()
            failed += status == 'failed'
            report['compile']['results'].append(dict(unit=name, status=status, diagnostic=diagnostic))
            output.write_text(json.dumps(report, indent=2), encoding='utf-8')
            print(f'COMPILE_PROGRESS {done}/{len(chosen)} {name} {status} seconds={time.monotonic()-started:.0f}', flush=True)
            if diagnostic:
                print(diagnostic, flush=True)
    report['compile'].update(failed=failed, seconds=time.monotonic()-started)
    output.write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(f'COMPILE_DONE failed={failed} units={len(chosen)}', flush=True)
    raise SystemExit(1 if failed else 0)


if __name__ == '__main__':
    main()
