"""Generate conservative Whiplash descriptor from the edition address audit."""
import json
import re
from pathlib import Path
from prey_editions import edition
ROOT=Path(__file__).resolve().parents[1]
# Reviewed context record: leading pointer is the mapped Steam filler, remaining
# 0x78 bytes zero; matching callers access identical +0x30/+0x38 interface slots.
REVIEWED={0x18224D050: 'Steam context record and aligned caller verified in review.md:4105',
    0x181ECAA80: '18-slot sink vtable: borrowed slots 3/4/5/6/8/9/12/16/17 verified as identical bodies or exact matched ranges; object offsets +8/+0x18/+0x2a match',
    0x182C36948: 'uint16 voice limit; same movzx/cmp/jbe access sequence',
    0x181D992E8: 'identical AddJob_%s string and mapped formatter caller',
    0x181C9C820: 'identical 16-byte raster start vector and addps reference',
    0x181C9C830: 'identical 16-byte raster step vector and movaps reference',
    0x181C9C7D0: 'identical 16-byte mask and aligned movaps reference',
    0x181C9C7F0: 'identical 16-byte mask and aligned movaps reference',
    0x181C9C890: 'identical 16-byte mask and aligned movaps reference',
    0x181C9C860: 'identical 16-byte mask and aligned movaps reference',
    0x181C9C7E0: 'identical 16-byte mask and aligned movaps/psrad reference',
    0x181C9C7B0: 'identical 16-byte mask and aligned movaps/psrad reference',
    0x181C9C880: 'identical 16-byte mask and aligned movaps/psrad reference',
    0x181EEA8F8: 'identical scalar coefficient and mapped movss reference',
    0x181EEA920: 'identical scalar coefficient and mapped movss reference; following pointers are unrelated',
    0x181C8B730: 'identical 16-byte double sign mask and mapped references',
    0x181C9C810: 'identical 16-byte increment vector and mapped cmpleps reference',
    0x181C9C7C0: 'identical 16-byte test mask and mapped movaps reference',
    0x182C36788: 'same audio bank global pointer access and call argument roles; enclosing object layout is not accepted',
    0x182C36828: 'same LEA to critical section followed by imported EnterCriticalSection',
    0x182C36A80: 'same audio IO thread pointer load, null test and branch',
    0x182C36D28: 'same device-list pointer load and node +0x18 test',
    0x182293AC4: 'identical initial uint16 frame count and mapped movzx reference',
    0x182293AB8: 'identical 48000 sample rate and mapped uint32 conversion/division sequence',
    0x182C36A54: 'same uint16 refill count access and compare',
    0x182C36AE0: 'same HANDLE store and null test in audio initialization',
    0x182293D24: 'same uint32 remembered API store of 8; following vtable addresses differ as expected',
    0x182B1C7BC: 'same scalar CVar registration argument role',
    0x182B1C79C: 'same scalar CVar registration argument role, default 2',
    0x182B1C798: 'same scalar CVar registration argument role, default 1',
    0x180DF42D0: 'complete small body stores bytes at +0x9e2/+0x9e1 and returns identically',
    0x181EC78E8: 'masked-equal constructor 181A1E6D0 -> 181B4D8B0 stores mapped vtable at object+0',
    0x181EC7930: 'masked-equal constructor 181A20BE0 -> 181B4FCA0 stores mapped vtable and initializes +1318/+1370; thread 181B4FE20 reads same wake field',
    0x181DB64D8: 'movie-vtable-disassembly.txt: File object +10/+18 unchanged; ICryPak methods shift uniformly -8, represented by cry_pak_slot_bias',
    0x18224DA28: 'live-disassembly.md GetInstance active actor ID 7777; framework slot is descriptor data (70 -> 68)',
    0x18224DA40: 'same ExecuteString receiver global in masked-equal 18039FC9E -> 1803B972E',
    0x18224DA60: 'same ISystem receiver in masked-equal g_godMode lookup; constructor and IsDevMode vtable slot verified',
    0x182C16840: 'giveitem-full.txt: same ArkGame receiver; service +440 -> +460, readiness +148 -> +E8',
    0x18224DA38: 'giveitem-full.txt: same item-class lookup service receiver; only pointer presence used by host',
    0x182C16830: 'renderer global: only non-null presence used by live settings (no renderer object fields)',
    0x18224DAA0: 'masked-equal goto command 1817160F0 -> 181840790, identical view slot and matrix offsets',
    0x180DF2BE0: 'same complete IsDevMode body apart from 338 -> 330 virtual call; own vtable slot 348 -> 340',
    0x181395FF0: 'dropdown-disassembly: attribute page +108 -> +450; +10/+18 range and 58 stride unchanged',
}

def generate():
    audit=json.loads((ROOT/'build/edition/whiplash_map.json').read_text())
    assert audit['base_sha256']==edition('base')['sha256']
    assert audit['whiplash_sha256']==edition('whiplash')['sha256']
    sites={int(x['base_va'],16):x for x in audit['sites']}
    # Proven by tools/whiplash_feature_audit.py: equal masked instruction
    # sequences, same scalar operand role and identical four-byte payload.
    for base,target in ((0x181C7EB24,0x181DBDA94), (0x181C7EB28,0x181DBDA98), (0x181C7EB40,0x181DBDAB0),
                        (0x181C80790,0x181DBF660)):
        sites[base] = dict(whiplash_va=hex(target), confidence='reviewed-scalar')
        REVIEWED[base] = 'kernel-disassembly.md and constants.json: same instruction operand role and float bytes'
    for base,target in ((0x180D36FF0,0x180D55780), (0x180D36CC3,0x180D55453),
                        (0x180D36D20,0x180D554B0)):
        sites[base] = dict(whiplash_va=hex(target), confidence='reviewed-lua')
        REVIEWED[base] = 'lua-sites.json: instruction boundary in complete masked-equal .pdata body; stack/object offsets unchanged'
    sites[0x1819E2FC0] = dict(whiplash_va='0x181B12030', confidence='reviewed-voice')
    REVIEWED[0x1819E2FC0] = 'review1: setter writes uint16 voice_limit 0x182DBC6C8; rcx count and rdx priority match'
    sites[0x181A20D60] = dict(whiplash_va='0x181B4FE20', confidence='masked-equal')
    sites[0x181871A20] = dict(whiplash_va='0x1819A0E80', confidence='exact-bytes')
    sites[0x18224DA60] = dict(whiplash_va='0x1823C4A68', confidence='reviewed-live')
    for base,target in ((0x180D826B0,0x180DA0CC0),(0x180E29DD0,0x180E47B50),
                        (0x18243A698,0x1825B3E18),(0x182B3E8E0,0x182CB7EC0),
                        (0x181A5A880,0x180C55090),(0x181A22ECB,0x181B51F6B),
                        (0x181A22E50,0x181B51EF0),(0x181A1AA88,0x181B49C58),
                        (0x18245AF00,0x1825D4680),(0x18243AE00,0x1825B4580),
                        (0x18023B510,0x180254A20),(0x18023C080,0x180255590),
                        (0x18023BF20,0x180255430),(0x18023C9F0,0x180255F00),(0x18023CD90,0x1802562A0),
                        (0x1813831C0,0x18146B560),(0x182C16838,0x182D9ACE0),
                        (0x180C4FEE0,0x180C6E210),(0x182889728,0x182A02CB8),
                        (0x181B67E80,0x181C97030),(0x180E68F10,0x180E86CD0),
                        (0x180E6A570,0x180E88330),(0x181DB1440,0x181EF16A0),
                        (0x181DB1460,0x181EF16C0),(0x181DB1478,0x181EF16D8),
                        (0x180FEF2BE,0x1810127CE),(0x18009C70A,0x1800B57BA)):
        sites[base]=dict(whiplash_va=hex(target),confidence='reviewed-final')
        REVIEWED[base]='final-audit.json: complete instruction/field comparison, relocated identical tables/error strings; native self-test uses this edition lifted dependencies'
    sites[0x18036FA20] = dict(whiplash_va='0x1803894D0', confidence='exact-bytes')
    REVIEWED[0x18036FA20] = 'native-extra-audit.json: complete 182-byte function through RET is byte-identical; no callees/globals'
    for base,target in ((0x1802413A0,0x18025A8B0),(0x180241360,0x18025A870),
                        (0x18024144D,0x18025A95D),(0x18245AEC0,0x1825D4640)):
        sites[base] = dict(whiplash_va=hex(target), confidence='reviewed-region')
        REVIEWED[base] = 'native-extra-audit.json: 192-byte merge region masked-equal, same +60/+70/+80 layout; mapped RIP-relative context load'
    for base,target in ((0x180FE975E,0x18100CBEE),(0x180FEF6F3,0x181012C03)):
        sites[base] = dict(whiplash_va=hex(target), confidence='reviewed-wait')
        REVIEWED[base] = 'native-extra-proof.json: identical poll registers rdi/rbx and +50 flush/+40 quit offsets; wake patches replayed separately'
    for va,target in ((0x1810826D0,0x1810A5E00),(0x181A52010,0x181B81520),(0x181A22F50,0x181B51FF0)):
        assert sites[va]['confidence'] in ('exact-bytes','masked-equal')
        assert int(sites[va]['whiplash_va'],16)==target
    report=[]
    def mapped(field,va):
        x=sites.get(va,{})
        accepted=x.get('confidence') in ('exact-bytes','masked-equal') or va in REVIEWED
        target=x.get('whiplash_va') if accepted else None
        if field == 'guest_code_end':
            import pefile
            binary=pefile.PE(str(edition('whiplash')['dll']),fast_load=True)
            section=next(s for s in binary.sections if s.Name.rstrip(b'\0')==b'.text')
            target=hex(binary.OPTIONAL_HEADER.ImageBase+section.VirtualAddress+section.Misc_VirtualSize)
        if field == 'native_merge_rip':
            # Old norip shapes preserve the owner entry; a fresh lift may
            # retain block stores now that this unit has a TLS paint guard.
            target = '0x18025A870'
            shaped=ROOT/'build/whiplash-localflags-r/src/recomp_funcs_0043.c'
            if shaped.exists():
                body=re.search(r'void R_00018025A8B0\(CPU \*(?:restrict )?c\)\s*\{(.*?)\n\}',shaped.read_text(),re.S)
                stores=re.findall(r'c->rip = (0x[0-9A-Fa-f]+)ull;',body[1]) if body else []
                if stores:target=stores[-1]
        status='accepted' if target else 'missing' if not x.get('whiplash_va') else 'rejected'
        report.append(dict(field=field,base_va=hex(va),whiplash_va=target or '0x0',candidate=x.get('whiplash_va'),status=status,confidence=x.get('confidence','missing'),reason=REVIEWED.get(va,'whole-range byte identity' if accepted else 'guest ABI/data layout not established; use lifted body')))
        return int(target,16) if target else 0
    base=(ROOT/'android/editions/base.c').read_text()
    addresses=[]
    for field,va in re.findall(r'\.(\w+)=UINT64_C\((0x[0-9A-Fa-f]+)\)',(ROOT/'android/editions/base_addresses.inc').read_text()):
        addresses.append(f'        .{field}=UINT64_C(0x{mapped(field,int(va,16)):X}),')
    originals=[]
    for field,va in re.findall(r'desc.originals\.(\w+) = original\(UINT64_C\((0x[0-9A-Fa-f]+)\)\);',base):
        target=mapped('originals.'+field,int(va,16))
        originals.append(f'    desc.originals.{field} = original(UINT64_C(0x{target:X}));')
    selected=edition('whiplash')
    import pefile
    pe=pefile.PE(str(selected['dll']),fast_load=True)
    prologue=pe.get_data(0xC1E40,9)
    text='''/* Generated by tools/whiplash_descriptor.py; see build/whiplash-native/descriptor.json. */
#include "prey_edition.h"
#include "recomp_dispatch.h"
#include "recomp_hosted.h"
#include "native_hot_bindings.inc"
extern PreyGuestFn prey_native_block(uint64_t);
extern void __real_L_000181B12030(CPU *);
extern void prey_native_voice_limit(CPU *);
void __wrap_L_000181B12030(CPU *c) { prey_native_voice_limit(c); }
extern void __real_L_0001810A5E00(CPU *);
extern void __real_L_000180E86800(CPU *);
extern void prey_native_inflate_fast(CPU *);
void __wrap_L_000180E86800(CPU *c) { prey_native_inflate_fast(c); }
extern void R_00018025A8B0(CPU *) __attribute__((weak));
extern void prey_native_call_1810826D0(CPU *);
void __wrap_L_0001810A5E00(CPU *c) { prey_native_call_1810826D0(c); }
extern int prey_aasink_create(CPU *);
extern void __real_L_000181B81520(CPU *);
extern void __real_L_000181B51FF0(CPU *);
void __wrap_L_000181B81520(CPU *c) {
    if (prey_aasink_create(c)) c->rsp+=8;
    else __real_L_000181B81520(c);
}
void __wrap_L_000181B51FF0(CPU *c) {
    extern void prey_audio_keep_alive(CPU *, PreyGuestFn);
    prey_audio_keep_alive(c, __real_L_000181B51FF0);
}
static PreyGuestFn none(uint64_t va) { (void)va; return NULL; }
static void self_test(void) {}
extern void __real_L_0001819DAD10(CPU *);
extern void L_0001819D7850(CPU *);
extern void prey_ui_display(CPU *);
extern void __real_L_000180EAA7F0(CPU *);
extern void prey_ui_playback(CPU *);
extern void prey_ui_command_playback(CPU *);
extern void __real_L_000180DDC550(CPU *);
void __wrap_L_000180DDC550(CPU *c) { prey_ui_command_playback(c); }
void __wrap_L_000180EAA7F0(CPU *c) { prey_ui_playback(c); }
void __wrap_L_0001819DAD10(CPU *c) { prey_ui_display(c); }
extern void __real_L_000181A28B80(CPU *);
extern void prey_ui_glyph_select(CPU *);
void __wrap_L_000181A28B80(CPU *c) { prey_ui_glyph_select(c); }
extern void __real_L_0001819775A0(CPU *);
extern void prey_ui_glyph_batch(CPU *);
void __wrap_L_0001819775A0(CPU *c) { prey_ui_glyph_batch(c); }
extern void __real_L_000181977400(CPU *);
extern void prey_ui_glyph_validate(CPU *);
void __wrap_L_000181977400(CPU *c) { prey_ui_glyph_validate(c); }
static PreyGuestFn original(uint64_t va) {
    if (va == UINT64_C(0x181A28B80)) return __real_L_000181A28B80;
    if (va == UINT64_C(0x1819775A0)) return __real_L_0001819775A0;
    if (va == UINT64_C(0x181977400)) return __real_L_000181977400;
    if (va == UINT64_C(0x180DDC550)) return __real_L_000180DDC550;
    if (va == UINT64_C(0x180EAA7F0)) return __real_L_000180EAA7F0;
    if (va == UINT64_C(0x1819DAD10)) return __real_L_0001819DAD10;
    PreyGuestFn hot = prey_hot_original(va);
    if (hot) return hot;
    if (va==UINT64_C(0x181B12030)) return __real_L_000181B12030;
    if (va==UINT64_C(0x180E86800)) return __real_L_000180E86800;
    if (va==UINT64_C(0x18025A8B0)) return R_00018025A8B0;
    if (va==UINT64_C(0x1810A5E00)) return __real_L_0001810A5E00;
    if (va==UINT64_C(0x181B81520)) return __real_L_000181B81520;
    if (va==UINT64_C(0x181B51FF0)) return __real_L_000181B51FF0;
    uint32_t lo=0, hi=recomp_dispatch_count;
    while (lo<hi) { uint32_t mid=lo+(hi-lo)/2;
        if (recomp_dispatch_table[mid].va<va) lo=mid+1; else hi=mid; }
    return lo<recomp_dispatch_count && recomp_dispatch_table[lo].va==va ? recomp_dispatch_table[lo].fn : NULL;
}
'''
    text+='static const char *const absent[] = {"mooncrash_menu_command", "network", "movie_read", "movie_destroy", "originals.movie_read", "originals.movie_destroy", NULL};\n'
    text+='static const unsigned char prologue[] = {'+','.join(hex(x) for x in prologue)+'};\n'
    text+='''__attribute__((visibility("default"))) const PreyEditionDesc *prey_edition_get(void) {
    static PreyEditionDesc desc;
    desc=(PreyEditionDesc){ .abi=PREY_EDITION_ABI, .struct_bytes=sizeof(desc), .id="whiplash",
'''
    text+=f'    .dll_sha256="{selected["sha256"]}",\n'
    text+=f'    .image_base=UINT64_C(0x180000000), .entry_main=UINT64_C(0x1800C1E40), .image_bytes=0x{pe.OPTIONAL_HEADER.SizeOfImage:X}, .dll_entry_rva=0x{pe.OPTIONAL_HEADER.AddressOfEntryPoint:X},\n'
    text+='''    .entry_prologue=prologue, .entry_prologue_bytes=sizeof(prologue),
    .dispatch_table=(const PreyDispatchEntry *)recomp_dispatch_table, .dispatch_count=recomp_dispatch_count,
    .imports=(const PreyImport *)recomp_imports, .import_count=HLE_COUNT,
    .hosted=recomp_hosted, .hosted_count=RECOMP_HOSTED_COUNT,
    .native_block=prey_native_block,
    .lookup_original=original, .switch_block=none, .extra_block=none, .switch_self_test=self_test,
    .relaunch_command="RelaunchPrey", .relaunch_dialog="onPreyUnavailable",
    .intentionally_absent=absent,
    .features=PREY_FEATURE_FOCUS, /* Base scanner availability field is absent. */
    .offsets={
#include "whiplash_offsets.inc"
    },
    .addresses={
'''+ '\n'.join(addresses)+'\n    }};\n'+'\n'.join(originals)+'''
    desc.ui.vtable = UINT64_C(0x18200FBD0);
    desc.ui.set_viewport = UINT64_C(0x1819D7850);
    desc.ui.get_viewport = UINT64_C(0x1819D7AB0);
    desc.ui.display = UINT64_C(0x1819DAD10);
    desc.ui.original_display = __real_L_0001819DAD10;
    desc.ui.original_set_viewport = L_0001819D7850;
    desc.ui.command_playback = UINT64_C(0x180DDC550);
    desc.ui.interpreter = UINT64_C(0x180DD44B0);
    desc.ui.original_command_playback = __real_L_000180DDC550;
    desc.ui.flash_render_slot = UINT64_C(0x181EF5B10);
    desc.ui.playback = UINT64_C(0x180EAA7F0);
    desc.ui.original_playback = __real_L_000180EAA7F0;
    desc.glyph.select_return = UINT64_C(0x181978FA3);
    desc.glyph.address[0] = UINT64_C(0x181A28B80);
    desc.glyph.bytes[0] = 0x1EA;
    desc.glyph.signature[0] = UINT64_C(0x69587063FF3469A2);
    desc.glyph.original[0] = __real_L_000181A28B80;
    desc.glyph.address[1] = UINT64_C(0x1819775A0);
    desc.glyph.bytes[1] = 0x21F;
    desc.glyph.signature[1] = UINT64_C(0x6D2055305155EC78);
    desc.glyph.original[1] = __real_L_0001819775A0;
    desc.glyph.address[2] = UINT64_C(0x181977400);
    desc.glyph.bytes[2] = 0x192;
    desc.glyph.signature[2] = UINT64_C(0x1671002AD76915BB);
    desc.glyph.original[2] = __real_L_000181977400;
    return &desc;
}
'''
    (ROOT/'android/editions/whiplash.c').write_text(text)
    out=ROOT/'build/whiplash-native';out.mkdir(exist_ok=True)
    (out/'descriptor.json').write_text(json.dumps(report,indent=2))
    # Used by loader to log every unavailable optional field once at startup.
    fields=[r['field'] for r in report if not r['field'].startswith('originals.')]
    (ROOT/'android/editions/address_fields.inc').write_text(''.join(f'PREY_ADDRESS_FIELD({f})\n' for f in fields))
    (ROOT/'android/editions/original_fields.inc').write_text(''.join(f'PREY_ORIGINAL_FIELD({r["field"].split(".")[1]})\n' for r in report if r['field'].startswith('originals.')))
    print('WHIPLASH_DESCRIPTOR fields='+str(len(report)))
if __name__=='__main__':generate()
