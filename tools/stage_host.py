"""Copy the generic Win64 host and retarget Frostpunk path strings to Prey."""
import shutil
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FROST = Path(os.environ.get("FROSTPUNK_ROOT", ROOT.parent / "frostpunk"))
HOST = ROOT / "android" / "host"
DXVK = ROOT / "android" / "dxvk"
SRC = FROST / "android" / "host"

HOST.mkdir(parents=True, exist_ok=True)
DXVK.mkdir(parents=True, exist_ok=True)

for path in SRC.iterdir():
    if path.suffix not in {".c", ".h", ".inc"}:
        continue
    if path.name in {"bootstrap.c", "win64_openal.c", "aot_cpu.c", "aot_cpu_float.c", "extra_aot.c",
                     "payload.c", "port_settings.c", "android_runtime.c", "zip_files.c"}:
        continue
    if path.name.startswith(("aot_", "extra_aot", "mobile_", "switch_", "texture_", "string_resize",
                             "shader_lookup", "vorbis", "temperature", "bounds_", "frustum", "crc_",
                             "guid_", "inflate_", "matrix_", "command_ring", "ui_paint", "visibility",
                             "render_scale", "text_input", "thread_placement", "perf_counters.c")):
        continue
    if path.name in {"dependencies.c", "dependencies.h", "bootstrap_threads.inc", "perf_counters.h",
                     "zip_files.h"} or path.name.startswith("win64"):
        shutil.copyfile(path, HOST / path.name)

shutil.copyfile(FROST / "generated" / "win64" / "exports.h", HOST / "exports.h")
shutil.copyfile(SRC / "texture_formats.h", HOST / "texture_formats.h")
shutil.copyfile(FROST / "android" / "app" / "host_api.h", ROOT / "android" / "app" / "host_api.h")

for name in ("bridge.cpp", "bridge.h", "buffer_map_count.h", "mobile_geometry.inc"):
    shutil.copyfile(FROST / "android" / "dxvk" / name, DXVK / name)
for name in ("bridge_metadata.h", "bridge_dispatch.inc"):
    shutil.copyfile(FROST / "build" / "dxvk-bridge" / name, DXVK / name)

msvcp = FROST / "generated" / "dependencies" / "msvcp140"
dest = ROOT / "generated" / "dependencies" / "msvcp140"
(dest / "recomp").mkdir(parents=True, exist_ok=True)
for path in (msvcp / "recomp").glob("*"):
    if path.suffix in {".c", ".h"}:
        shutil.copyfile(path, dest / "recomp" / path.name)
shutil.copyfile(msvcp / "dependency_image.h", dest / "dependency_image.h")


def patch(path, old, new):
    file = HOST / path if not str(path).startswith("android") else ROOT / path
    # path is relative to HOST for host files, or dxvk via DXVK name
    target = HOST / path if (HOST / path).exists() else DXVK / path
    text = target.read_text(encoding="utf-8")
    if old not in text:
        raise SystemExit(f"pattern missing in {target.name}: {old[:80]!r}")
    target.write_text(text.replace(old, new, 1), encoding="utf-8")


patch("win64.c",
      'static char command_line[192]="-gfxconfig -novideo -ultralow";\n'
      'static char executable_name[]="C:\\\\Program Files (x86)\\\\Steam\\\\steamapps\\\\common\\\\Frostpunk\\\\Frostpunk.exe";\n'
      'static char full_command_line[288]="\\"C:\\\\Program Files (x86)\\\\Steam\\\\steamapps\\\\common\\\\Frostpunk\\\\Frostpunk.exe\\" -gfxconfig -novideo -ultralow";',
      'static char command_line[192]="";\n'
      'static char executable_name[]="C:\\\\Prey\\\\Binaries\\\\Danielle\\\\x64\\\\Release\\\\Prey.exe";\n'
      'static char full_command_line[288]="\\"C:\\\\Prey\\\\Binaries\\\\Danielle\\\\x64\\\\Release\\\\Prey.exe\\"";'
      )
patch("win64.c",
      'if (!strcmp(module_key,"frostpunk.exe")) { c->rax=image_base; return 1; }',
      'if (!strcmp(module_key,"prey.exe") || !strcmp(module_key,"preydll.dll")) { c->rax=image_base; return 1; }')
patch("win64.c",
      'else { fprintf(stderr,"STOP unimplemented module load %s\\n",normalized); fflush(stderr); _Exit(70); }',
      'else { fprintf(stderr,"HLE LoadLibrary miss %s\\n",normalized); c->rax=0; win64_set_error(126); errno=host_errno; return 1; }')
patch("win64.c",
      '    for (unsigned i=0;i<HLE_COUNT;++i)\n'
      '        if (!strcasecmp(m->name,recomp_imports[i].dll) && !strcmp(name,recomp_imports[i].name)) return 1;\n'
      '    return 0;',
      '    for (unsigned i=0;i<HLE_COUNT;++i)\n'
      '        if (!strcasecmp(m->name,recomp_imports[i].dll) && !strcmp(name,recomp_imports[i].name)) return 1;\n'
      '    if (prey_export_extra(m->name, name)) return 1;\n'
      '    return 0;')
patch("win64.c",
      'static int import_chain(CPU *c, const char *dll, const char *name, unsigned flags, unsigned start, unsigned *handled) {\n'
      '    const int crt=(flags&IMPORT_CRT)!=0, kernel=(flags&IMPORT_KERNEL)!=0, user=(flags&IMPORT_USER)!=0;',
      'static int import_chain(CPU *c, const char *dll, const char *name, unsigned flags, unsigned start, unsigned *handled) {\n'
      '    if (prey_platform_import(c, dll, name)) { *handled = 0; c->rsp += 8; return 1; }\n'
      '    const int crt=(flags&IMPORT_CRT)!=0, kernel=(flags&IMPORT_KERNEL)!=0, user=(flags&IMPORT_USER)!=0;')

# Declare the Prey hooks near the top of win64.c after the includes.
patch("win64.c", '#include "exports.h"\n',
      '#include "exports.h"\n'
      'int prey_platform_import(CPU *c, const char *dll, const char *name);\n'
      'int prey_export_extra(const char *module, const char *name);\n')

patch("win64_kernel.c",
      'static const char guest_game[]="C:/Program Files (x86)/Steam/steamapps/common/Frostpunk";\n'
      'static const char guest_profile[]="C:/Users/Android/AppData/Roaming/11bitstudios/Frostpunk";\n'
      'static const char guest_profile_root[]="C:/FrostpunkProfile";\n'
      'static const char guest_documents[]="C:/Users/Android/Documents/My Games/Frostpunk";',
      'static const char guest_game[]="C:/Prey";\n'
      'static const char guest_profile[]="C:/Users/Android";\n'
      'static const char guest_profile_root[]="C:/PreyProfile";\n'
      'static const char guest_documents[]="C:/Users/Android/Documents";')
patch("win64_kernel.c",
      'translate_path("c:/FROSTPUNKPROFILE/AppData",&path,1) && path.profile && !strcmp(path.relative,"AppData") &&\n'
      '            !translate_path("C:/FrostpunkProfileEvil",&path,1) &&\n'
      '            !translate_path("C:/FrostpunkProfile/../escape",&path,1)',
      'translate_path("c:/PREYPROFILE/AppData",&path,1) && path.profile && !strcmp(path.relative,"AppData") &&\n'
      '            !translate_path("C:/PreyProfileEvil",&path,1) &&\n'
      '            !translate_path("C:/PreyProfile/../escape",&path,1)')
patch("win64_kernel.c",
      'object *o=new_object(OBJ_FILE,NULL);if(!o){fp_data_close(&archived);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);}',
      'object *o=new_object(OBJ_FILE,path.relative);if(!o){fp_data_close(&archived);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);}')
patch("win64_kernel.c",
      'object *o=new_object(OBJ_FILE,NULL);if(!o){close(fd);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);}',
      'object *o=new_object(OBJ_FILE,path.relative);if(!o){close(fd);return error_value(ERROR_NOT_ENOUGH_MEMORY,INVALID_HANDLE);}\n'
      '    if(path.relative[0] && (strstr(path.relative,"save.meta") || strstr(path.relative,".level"))) prey_note_opened_file(fd, path.relative);')
patch("win64_kernel.c",
      'if(bytes<0)RETURN(error_value(posix_error(saved),0));if(c->r9)store32(c->r9,(uint32_t)bytes);RETURN(1);',
      'if(bytes<0)RETURN(error_value(posix_error(saved),0));if(!writing && o->name && buffer && bytes>0) prey_note_file_bytes(o->name, buffer, (size_t)bytes);if(c->r9)store32(c->r9,(uint32_t)bytes);RETURN(1);')

kernel = (HOST / "win64_kernel.c").read_text(encoding="utf-8")
if "prey_note_opened_file" not in kernel.split("prey_note_opened_file", 1)[0]:
    kernel = kernel.replace('#include "win64_kernel.h"\n',
                            '#include "win64_kernel.h"\n'
                            'void prey_note_opened_file(int fd, const char *relative);\n'
                            'void prey_note_file_bytes(const char *relative, const void *data, size_t bytes);\n', 1)
    (HOST / "win64_kernel.c").write_text(kernel, encoding="utf-8")

patch("win64_shell.c",
      'static const char *const paths[]={"C:\\\\FrostpunkProfile","C:\\\\FrostpunkProfile\\\\AppData","C:\\\\FrostpunkProfile\\\\Pictures"};',
      'static const char *const paths[]={"C:\\\\PreyProfile","C:\\\\PreyProfile\\\\AppData","C:\\\\PreyProfile\\\\Pictures"};')
patch("win64_system.c",
      'static const char temp_path[]="C:\\\\Users\\\\Android\\\\AppData\\\\Roaming\\\\11bitstudios\\\\Frostpunk\\\\";',
      'static const char temp_path[]="C:\\\\PreyProfile\\\\Temp\\\\";')

bridge = (DXVK / "bridge.cpp").read_text(encoding="utf-8")
bridge = bridge.replace('#include "meshoptimizer.h"\n', '#include "../host/meshopt_stub.h"\n', 1)
old_present = '''    VkResult result = raw_present(queue, info);
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) frostpunk_render_present_result((int32_t)result);
    return result;'''
new_present = '''    VkResult result = raw_present(queue, info);
    if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) prey_present_ok(info);
    else frostpunk_render_present_result((int32_t)result);
    return result;'''
if old_present not in bridge:
    raise SystemExit("present hook missing")
bridge = bridge.replace(old_present, new_present, 1)
bridge = bridge.replace('extern "C" void frostpunk_render_present_result(int32_t result);\n',
                        'extern "C" void frostpunk_render_present_result(int32_t result);\n'
                        'extern "C" void prey_present_ok(const VkPresentInfoKHR *info);\n', 1)
(DXVK / "bridge.cpp").write_text(bridge, encoding="utf-8")
print("STAGE_HOST ok")
