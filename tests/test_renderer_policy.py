"""Check the actual Java policy and native driver selection without starting Prey."""
import json
import os
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[1]


def run(*args):
    subprocess.run(list(map(str, args)), check=True)


def check_java(work):
    suffix = ".exe" if os.name == "nt" else ""
    java_bin = Path(os.environ.get("JAVA_HOME", "")) / "bin"
    javac = shutil.which(str(java_bin / ("javac" + suffix))) or shutil.which("javac")
    java = shutil.which(str(java_bin / ("java" + suffix))) or shutil.which("java")
    if not javac or not java:
        pytest.skip("JDK unavailable: javac and java are required")
    package = "com.prey.staticrecomp.launcher"
    sources = {
        "Context.java": "package android.content; public class Context { public <T> T getSystemService(Class<T> service){return null;} }",
        "DisplayManager.java": "package android.hardware.display; public class DisplayManager { public android.view.Display getDisplay(int id){return null;} }",
        "Display.java": "package android.view; public class Display { public static final int DEFAULT_DISPLAY=0; public Mode getMode(){return new Mode();} public Mode[] getSupportedModes(){return new Mode[]{getMode()};} public static class Mode { public int getPhysicalWidth(){return 1920;} public int getPhysicalHeight(){return 1080;} public float getRefreshRate(){return 60f;} } }",
        "Activity.java": "package android.app; public class Activity extends android.content.Context { public boolean isFinishing(){return false;} public boolean isDestroyed(){return false;} }",
        "LinearLayout.java": "package android.widget; public class LinearLayout { public void post(Runnable action){} }",
        "Storage.java": f"package {package}; class Storage {{ static boolean allFiles(android.content.Context c){{return true;}} static void requestAllFiles(android.app.Activity a,int code){{}} }}",
        "State.java": f'package {package}; class State {{ static final String CHOICES="choices"; static String get(android.content.Context c,String file,String key,String fallback){{return fallback;}} static void put(android.content.Context c,String file,String key,String value){{}} }}',

        "PortHooks.java": f"package {package}; interface PortHooks {{ String optionProblem(android.content.Context c,String key,String value); void migrate(android.content.Context c); void addLauncherActions(android.app.Activity activity, android.widget.LinearLayout parent); String rendererProblem(android.content.Context c,String mode,String gpu,String driver); }}",
        # The launcher build relocates its Android-independent sources to the app package.
        "FrameRates.java": (ROOT / "android/launcher/android/src/port/launcher/FrameRates.java").read_text(encoding="utf-8").replace("package port.launcher;", f"package {package};"),
        "PreyStorage.java": f"package {package}; class PreyStorage {{ static void migrateWithProgress(android.content.Context c){{}} }}",
        "Launch.java": f'package {package}; class Launch {{ static String language(android.content.Context c) {{return "en";}} }}',
        "Probe.java": f'package {package}; class Probe {{ static java.util.Map<String,String> report(android.content.Context c) {{return java.util.Collections.singletonMap("stock.device","Adreno 735");}} }}',
        "PolicyCheck.java": f'''package {package};
public class PolicyCheck {{
    public static void main(String[] args) {{
        for(String gpu:new String[]{{"Adreno (TM) 735","Adreno (TM) 650","QUALCOMM Adreno 610"}})
            for(String language:new String[]{{"en","ru","de","pl"}})
                for(String system:new String[]{{"vulkan","native_vulkan","dxvk"}}) {{
                    String why=PreyLauncherHooks.problem(system,gpu,language);
                    assert why!=null&&why.contains("Turnip")&&why.contains("Qualcomm");
                    for(String turnip:new String[]{{"vulkan-turnip","native_turnip","turnip"}})
                        assert PreyLauncherHooks.problem(turnip,gpu,language)==null;
                    assert PreyLauncherHooks.problem("vulkan-panvk",gpu,language)==null;
                    assert PreyLauncherHooks.hardwareProblem("vulkan-panvk",gpu,language)!=null;
                    assert PreyLauncherHooks.hardwareProblem("vulkan-turnip",gpu,language)==null;
                }}
        for(String gpu:new String[]{{"Mali-G715","Mali-G615 MC6","PowerVR DXT-48","",null}})
            assert PreyLauncherHooks.problem("vulkan",gpu,"en")==null&&PreyLauncherHooks.problem("native_vulkan",gpu,"en")==null;
        assert PreyLauncherHooks.hardwareProblem("vulkan-panvk","Mali-G615 MC6","en")==null;
        assert PreyLauncherHooks.hardwareProblem("panvk","PowerVR DXT-48","en")!=null;
        assert PreyLauncherHooks.hardwareProblem("vulkan-turnip","Mali-G615 MC6","ru")!=null;
        assert PreyLauncherHooks.hardwareProblem("vulkan-panvk","","en")==null;
        assert PreyLauncherHooks.problem("","Adreno 735","en")==null;
        assert PreyLauncherHooks.rendererProblem(null,"vulkan")!=null;
        assert PreyLauncherHooks.rendererProblem(null,"native_vulkan")!=null;
        assert PreyLauncherHooks.rendererProblem(null,"vulkan-turnip")==null;
        assert PreyLauncherHooks.rendererProblem(null,"vulkan-panvk")!=null;
        assert new PreyLauncherHooks().rendererProblem(null,"vulkan-turnip","Adreno 735","")==null;
        assert new PreyLauncherHooks().rendererProblem(null,"vulkan-panvk","Adreno 735","")==null;
        System.out.println("Prey Java policy: Qualcomm refusal (new and old ids), separate Turnip, PanVK only on Mali, four languages passed");
    }}
}}''',
    }
    paths = []
    for name, text in sources.items():
        path = work / name
        path.write_text(text, encoding="utf-8")
        paths.append(path)
    paths.append(ROOT / "android/app/PreyLauncherHooks.java")
    run(javac, "--release", "8", "-Xlint:-options", "-encoding", "UTF-8", "-d", work, *paths)
    run(java, "-ea", "-cp", work, package + ".PolicyCheck")


def check_native(work):
    zig = shutil.which("zig")
    if not zig:
        pytest.skip("zig unavailable")
    source = (ROOT / "android/host/bootstrap.c").read_text(encoding="utf-8")
    start = source.index('    int adreno = prey_qualcomm_vulkan();')
    end = source.index('    win64_display_configure(', start)
    body = source[start:end]
    start = source.index("static const char *prey_renderer(")
    renderer = source[start:source.index("\n}", start) + 2]
    program = r'''
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PROP_VALUE_MAX 92
#define RTLD_NOW 2
#define F_OK 0
static int access(const char *path,int mode){(void)path;(void)mode;return -1;}
static int setenv(const char *key,const char *value,int overwrite){(void)key;(void)value;(void)overwrite;return 0;}
static int unsetenv(const char *key){(void)key;return 0;}
typedef void *PFN_vkGetInstanceProcAddr;
static jmp_buf failure;
static int turnip,panvk,qualcomm,force,custom_ok,custom_loads,panvk_loads,system_loads;
static void prey_renderer_failure_init(void){}
static const char *mock_env(const char *key){(void)key;return turnip==2?NULL:turnip?"vulkan-turnip":panvk?"vulkan-panvk":"vulkan";}
#define getenv mock_env
static int prey_qualcomm_vulkan(void){return qualcomm;}
static int __system_property_get(const char *key,char *out){if(strcmp(key,"debug.prey.qcom_vulkan")){out[0]=0;return 0;}strcpy(out,force?"1":"0");return 1;}
static void *prey_open_turnip(void){++custom_loads;return custom_ok?(void*)1:NULL;}
static void *prey_open_panvk(void){++panvk_loads;return custom_ok?(void*)3:NULL;}
static void *dlopen(const char *name,int flags){(void)name;(void)flags;++system_loads;return (void*)2;}
static void *dlsym(void *handle,const char *name){(void)name;return handle;}
static void *port_open_system_vulkan(void){++system_loads;return (void*)2;}
static void configure_memory_budget(void *get,int adreno){(void)get;(void)adreno;}
static void prey_renderer_failed(const char *reason,int lost){assert(reason&&!lost);longjmp(failure,1);}
#define stop(...) longjmp(failure,1)
/* RENDERER */
static void select_driver(void){
    void *get=NULL,*vulkan=NULL;
    /* PRODUCTION */
}
static void scenario(int t,int p,int q,int f,int ok,int refused,int custom,int pan,int stock){
    turnip=t;panvk=p;qualcomm=q;force=f;custom_ok=ok;custom_loads=panvk_loads=system_loads=0;
    int rejected=setjmp(failure);
    if(!rejected)select_driver();
    assert((rejected!=0)==refused&&custom_loads==custom&&panvk_loads==pan&&system_loads==stock);
}
int main(void){
    scenario(2,0,1,0,1,0,1,0,0);
    scenario(2,0,0,0,1,0,0,0,1);
    scenario(0,0,1,0,1,1,0,0,0); /* protected Qualcomm system mode */
    scenario(0,0,1,1,1,0,0,0,1); /* explicit development override */
    scenario(0,0,0,0,1,0,0,0,1); /* other vendors keep the system driver */
    scenario(1,0,1,0,1,0,1,0,0); /* selected Turnip */
    scenario(1,0,1,0,0,1,1,0,0); /* never fall back on a failed custom load */
    scenario(1,0,0,0,1,1,0,0,0); /* incompatible before loading */
    scenario(0,1,0,0,1,0,0,1,0); /* selected PanVK on Mali */
    scenario(0,1,0,0,0,1,0,1,0); /* a failed PanVK load stops, no system driver */
    scenario(0,1,1,0,1,0,0,1,0); /* PanVK is not the protected system mode */
    puts("Prey native selection: requested driver (system, Turnip, PanVK), refusal and no fallback passed");
}
'''.replace("/* PRODUCTION */", body).replace("/* RENDERER */", renderer)
    path = work / "driver_check.c"
    path.write_text(program, encoding="utf-8")
    binary = work / "driver_check.exe"
    run(zig, "cc", "-std=c11", "-Wall", "-Wextra", "-Werror", path, "-o", binary)
    run(binary)


def test_renderer_spec():
    spec = json.loads((ROOT / "android/port.json").read_text(encoding="utf-8"))
    assert spec["app"]["hooks"] == "com.prey.staticrecomp.launcher.PreyLauncherHooks"
    modes = {m["id"]: m for m in spec["renderers"]["modes"]}
    assert set(modes) == {"vulkan", "vulkan-turnip", "vulkan-panvk"}, modes.keys()
    assert {"native_vulkan", "dxvk"} <= set(modes["vulkan"]["aliases"])
    assert {"native_turnip", "turnip"} <= set(modes["vulkan-turnip"]["aliases"])
    assert modes["vulkan-panvk"]["kind"] == "panvk" and modes["vulkan-panvk"]["driver"] == "libvulkan_panfrost.so"
    assert spec["renderers"]["default"] == "vulkan-turnip"
    source = (ROOT / "android/host/bootstrap.c").read_text(encoding="utf-8")
    for old in ("native_vulkan", "dxvk", "native_turnip", "turnip", "panvk"):
        assert '!strcmp(mode, "%s")' % old in source, old
    assert next(o for o in spec["options"] if o["key"] == "fps_counter")["default"] == "0"
    stale = {"gpu_sync_safe", "map_wait_safe", "clear_fold_off", "fsr_full_precision",
             "turnip_nolrz", "turnip_noubwc", "turnip_nocb", "turnip_sysmem", "turnip_flushall", "gpu_diagnostics"}
    assert stale.isdisjoint(o["key"] for o in spec["options"])
    assert not any(o.get("section") == "a8xx_fixes" for o in spec["options"])


def test_java_policy(tmp_path):
    check_java(tmp_path)


def test_native_policy(tmp_path):
    check_native(tmp_path)


if __name__ == "__main__":
    raise SystemExit(pytest.main(["-q", "-p", "no:cacheprovider", str(Path(__file__).resolve())]))
