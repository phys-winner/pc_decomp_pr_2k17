"""Run the production ADPF option expression against all launcher/debug combinations on the host."""
from pathlib import Path
import os,subprocess,re
ROOT=Path(__file__).resolve().parents[1]
NDK=Path(os.environ.get('ANDROID_NDK',Path.home()/'AppData/Local/Android/Sdk/ndk/27.2.12479018'))
CLANG=NDK/'toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe'
def host_environment():
    vswhere = Path(os.environ.get('ProgramFiles(x86)', 'C:/Program Files (x86)')) / 'Microsoft Visual Studio/Installer/vswhere.exe'
    vs = Path(subprocess.check_output([str(vswhere), '-latest', '-products', '*', '-property', 'installationPath'], text=True).strip())
    msvc = sorted((vs / 'VC/Tools/MSVC').iterdir())[-1]
    sdk = Path('C:/Program Files (x86)/Windows Kits/10')
    version = sorted((sdk / 'Lib').iterdir())[-1].name
    env = os.environ.copy()
    env['PATH'] = str(msvc / 'bin/Hostx64/x64') + os.pathsep + env['PATH']
    env['INCLUDE'] = ';'.join(str(p) for p in (msvc/'include',sdk/f'Include/{version}/ucrt',sdk/f'Include/{version}/shared',sdk/f'Include/{version}/um'))
    env['LIB'] = ';'.join(str(p) for p in (msvc/'lib/x64',sdk/f'Lib/{version}/ucrt/x64',sdk/f'Lib/{version}/um/x64'))
    return env

source=(ROOT/'android/host/prey_sched.c').read_text(encoding='utf-8')
line=re.search(r'^    adpf_wanted = .*;$',source,re.M).group()
out=ROOT/'build/tests/adpf-option';out.mkdir(parents=True,exist_ok=True);env=host_environment()
code=r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#define strcasecmp _stricmp
static int override=-1,calls;
static int prop_int(const char *name,int fallback) {assert(!strcmp(name,"debug.prey.adpf"));++calls;return override<0?fallback:override;}
static int gate(const char *option) {int adpf_wanted;LINE return adpf_wanted;}
int main(void) {
    const char *off[]={NULL,"0","false","invalid"};
    const char *on[]={"1","true","TRUE"};
    for(override=-1;override<=1;++override){
        for(int i=0;i<4;++i){calls=0;assert(!gate(off[i]));assert(!calls);}
        for(int i=0;i<3;++i){calls=0;assert(gate(on[i])==(override!=0));assert(calls==1);}
    }
    return 0;
}
'''.replace('LINE',line)
c=out/'prey_gate.c';obj=out/'prey_gate.obj';exe=out/'prey_gate.exe';c.write_text(code)
subprocess.run([str(CLANG.with_name('clang-cl.exe')),'/nologo','/std:c11','/c',str(c),'/Fo'+str(obj)],env=env,check=True)
linker=Path(env['PATH'].split(';')[0])/'link.exe'
subprocess.run([str(linker),'/nologo',str(obj),'/out:'+str(exe)],env=env,check=True)
subprocess.run([str(exe)],check=True)
print('PASS: 21 Prey option/debug combinations; saved off always wins before property lookup')
