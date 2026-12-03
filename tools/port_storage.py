"""Read the writable directory selected by PreyStorage for the current APK."""
import shlex


def port_command(adb, package, command, name, legacy_name=None):
    try:
        base = adb('shell', 'run-as', package, 'cat', 'files/port-storage.path').decode().strip()
    except RuntimeError:
        base = ''  # Older build or before first start.
    if not base.startswith('/'):
        return adb('shell', 'run-as', package, *command, shlex.quote(legacy_name or 'files/' + name))
    if base.startswith('/data/'):
        return adb('shell', 'run-as', package, *command, shlex.quote(base + '/' + name))
    return adb('shell', *command, shlex.quote(base + '/' + name))


def read_port_file(adb, package, name, legacy_name=None):
    try:
        return port_command(adb, package, ['cat'], name, legacy_name)
    except RuntimeError:
        return b''
