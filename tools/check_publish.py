"""Reject private information in tracked and untracked, non-ignored project files.

Run before preparing a source archive: python -X utf8 tools/check_publish.py
Pinned submodules and mandatory upstream copyright/contact notices are preserved.
This checks privacy, not ownership or permission to redistribute game translations.
"""
import argparse
import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATTERNS = {
    'absolute path': re.compile(r'(?i)(?<![\w%])[A-Z]:[\\/](?:[^\s"\x00<>`]|\\ )*|/(?:home|Users)/[\w.-]+'),
    'LAN address': re.compile(r'\b(?:10\.\d{1,3}|192\.168|172\.(?:1[6-9]|2\d|3[01]))\.\d{1,3}\.\d{1,3}(?::\d+)?\b'),
    'email': re.compile(r'\b[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}\b'),
    'device serial': re.compile(r'(?i)\badb\s+-s\s+(?![<$"\{\[]|SERIAL\b|DEVICE\b)([\w.-]{5,})|\b(?:DEV|DEVICE_SERIAL|ADB_SERIAL|serial)\s*=\s*[\x27\x22](?!SERIAL|DEVICE|<)[a-z0-9]{6,}[\x27\x22]|\bserial\s*:\s*[\x27\x22`]?(?!SERIAL|DEVICE)[a-z0-9]{6,}'),
    'private key': re.compile(r'-----BEGIN (?:[A-Z0-9]+ )?PRIVATE KEY-----|\b(?:AKIA|ASIA)[A-Z0-9]{16}\b|\bgh[pousr]_[A-Za-z0-9]{30,}\b|\bgithub_pat_[A-Za-z0-9_]{40,}\b'),
}
# Detect the current developer's account name without storing that name in source.
# CI may supply additional private names as a comma-separated environment value.
PRIVATE_NAMES = {Path.home().name, os.environ.get('USERNAME', '')}
PRIVATE_NAMES.update(os.environ.get('PUBLISH_PRIVATE_NAMES', '').split(','))
PRIVATE_NAMES -= {'', 'root', 'user', 'runner', 'Android', 'Public', 'Default'}
if PRIVATE_NAMES:
    PATTERNS['personal account'] = re.compile(r'(?i)\b(?:' + '|'.join(re.escape(n) for n in sorted(PRIVATE_NAMES)) + r')\b')
# Guest Windows paths are observable program behavior, not developer host paths.
GUEST_FILES = re.compile(r'^(?:android/host/(?:win64[^/]*\.c|bootstrap\.c|prey_bink\.c|prey_platform\.c)|tools/stage_host\.py|(?:android/launcher/)?tests/[^/]+)$')
GUEST_PATH = re.compile(r'(?i)^[A-Z]:[\\/]+(?:Prey(?:Profile(?:Evil)?)?|FrostpunkProfile(?:Evil)?|Windows|vendor|Users[\\/]+(?:user|Public|Default|Player|steamuser|Android)|Temp|tmp|games|outside|escape)(?:[\\/]|\b)|^[A-Z]:[\\/]+[\x27,;]?$')
# Conventional shared software locations contain no personal account information.
STANDARD_TOOLS = re.compile(r'(?i)^C:[\\/]+(?:Program(?: Files)?|Portable[\\/]+jdk-[\d.]+)(?:[\\/]|\b)')
# Upstream licence/copyright contact addresses must retain attribution.
CONTACT_PATHS = ('licenses/', 'native/runtime64/LICENSE', 'android/launcher/drivers/panvk/NOTICE.txt')
CONTACT_LINE = re.compile(r'(?i)^\s*(?:/\*|\*|#|//)?\s*(?:copyright\b|authors?\s*:|written by\b|spdx-filecopyrighttext:)')
# Outputs of the player's game DLL. generated/ is already outside the allowlist.
# These published paths must stay empty even if a later change stops ignoring them.
FORBIDDEN_DERIVED = (
    'android/host/prey_extra_lifted.c',
    'config/PreyDll.pdata.functions.txt',
    'config/Whiplash.pdata.functions.txt',
)


def publishable(root=ROOT):
    data = subprocess.check_output(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard'], cwd=root)
    return sorted(set(p.decode('utf-8') for p in data.split(b'\0') if p))


def scan(path, data):
    if path.startswith('third_party/'):
        return []  # Pinned upstream trees, not project-owned files.
    findings = []
    for number, line in enumerate(data.decode('utf-8', errors='replace').splitlines(), 1):
        for kind, pattern in PATTERNS.items():
            for match in pattern.finditer(line):
                value = match.group(0)
                if kind == 'absolute path' and GUEST_FILES.match(path) and GUEST_PATH.match(value):
                    continue
                if kind == 'absolute path' and STANDARD_TOOLS.match(value):
                    continue
                if kind == 'email' and (path.startswith(CONTACT_PATHS) or CONTACT_LINE.search(line)):
                    continue
                findings.append((path, number, kind))
    return findings


def derived_findings(root=ROOT):
    found = []
    for name in FORBIDDEN_DERIVED:
        if (root / name).is_file():
            found.append((name, 1, 'game-derived output'))
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, default=ROOT)
    args = parser.parse_args()
    findings = derived_findings(args.root)
    paths = publishable(args.root)
    for name in paths:
        path = args.root / name
        if path.is_file():
            if path.suffix.lower() in {'.key', '.pem', '.keystore', '.jks', '.p12', '.pfx'}:
                findings.append((name, 1, 'key material file'))
            findings.extend(scan(name, path.read_bytes()))
    for path, number, kind in findings:
        print(f'{path}:{number}: {kind}')  # Never echo secret values.
    print(f'PUBLISH_CHECK files={len(paths)} findings={len(findings)}')
    return bool(findings)


if __name__ == '__main__':
    raise SystemExit(main())
