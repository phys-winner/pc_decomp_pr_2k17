"""Explicit lift editions. Defaults preserve the base pipeline.

pdata catalogs are a dump of the DLL exception directory. They live under
generated/config and are rebuilt by ensure_pdata when missing or older than
the player's PreyDll.dll. Orphan address lists stay in config/: the base list
was taken from an IDA database, and the Whiplash list has audit additions that
discover_prey_orphans does not rediscover.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STEAM = Path(r'C:\Program Files (x86)\Steam\steamapps\common\Prey')
GENERATED_CONFIG = ROOT / 'generated' / 'config'


def edition(name='base'):
    if name not in ('base', 'whiplash'):
        raise ValueError(name)
    whiplash = name == 'whiplash'
    return dict(name=name, dll=STEAM / ('Whiplash' if whiplash else '') /
                'Binaries/Danielle/x64/Release/PreyDll.dll',
                sha256=('f2b778478cb96eb12b691a0afaaea9f0c3f72753c1547ffbb1579308a214c113'
                        if whiplash else '7d6e322f61b28331095a400f0ba5f09bd9a39c57bf993602285dd6acb05311a7'),
                generated=ROOT / 'generated' / ('whiplash' if whiplash else 'preydll'),
                catalog=GENERATED_CONFIG / ('Whiplash.pdata.functions.txt' if whiplash else 'PreyDll.pdata.functions.txt'),
                orphans=ROOT / 'config' / ('Whiplash.orphan_entries.txt' if whiplash else 'PreyDll.orphan_entries.txt'),
                restricted=ROOT / 'build' / ('whiplash-localflags-r' if whiplash else 'localflags-r') / 'src')


def ensure_pdata(name='base'):
    """Regenerate the pdata catalog from the edition DLL when missing or stale.

    A catalog that is already on disk is kept when the DLL is absent. Generating
    a missing catalog requires that DLL and names its path in the error.
    """
    selected = edition(name)
    catalog, dll = selected['catalog'], selected['dll']
    if catalog.is_file() and (not dll.is_file() or catalog.stat().st_mtime >= dll.stat().st_mtime):
        return catalog
    if not dll.is_file():
        raise SystemExit(
            f'PreyDll.dll absent: {dll}. Cannot generate {catalog}. '
            f'Supply the {name} game DLL at that path.')
    from lift_prey import generate64, write_catalog
    data, base, image_size, _entry, sections, *_rest = generate64.read_pe(dll)
    write_catalog(data, base, image_size, sections, catalog)
    return catalog
