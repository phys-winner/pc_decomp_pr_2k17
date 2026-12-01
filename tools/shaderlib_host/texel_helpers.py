"""Bake format-specific typed-buffer load/store functions with the NDK shader tools.

Each fragment carries an ID relocation mask. The renderer only relocates an offline
function into a module when the actual bound view exceeds the physical device limit.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import struct
import subprocess
import tempfile


def formats():
    # DXGI number, component bit widths in memory, number representation.
    # f = float, u/i = unsigned/signed integer, n/s = UNORM/SNORM, g = sRGB,
    # p = unsigned 11/11/10 float, e = RGB9E5 shared exponent.
    result = {}
    for first, bits, channels, kinds in (
        (2, 32, 4, "fui"), (6, 32, 3, "fui"), (10, 16, 4, "fnusi"),
        (16, 32, 2, "fui"), (28, 8, 4, "ngusi"), (34, 16, 2, "fnusi"),
        (41, 32, 1, "fui"), (49, 8, 2, "nusi"), (56, 16, 1, "nusi"),
        (61, 8, 1, "nusi")):
        for i, k in enumerate(kinds):
            result[first + i] = ([bits] * channels, k, list(range(channels)))
    result.update({24: ([10,10,10,2], "n", [0,1,2,3]), 25: ([10,10,10,2], "u", [0,1,2,3]),
                   26: ([11,11,10], "p", [0,1,2]), 54: ([16], "f", [0]),
                   65: ([8], "n", [3]), 67: ([9,9,9,5], "e", [0,1,2,3]),
                   85: ([5,6,5], "n", [2,1,0]), 86: ([5,5,5,1], "n", [2,1,0,3]),
                   87: ([8]*4, "n", [2,1,0,3]), 88: ([8]*4, "n", [2,1,0,3]),
                   91: ([8]*4, "g", [2,1,0,3]), 93: ([8]*4, "g", [2,1,0,3]),
                   115: ([4]*4, "n", [2,1,0,3])})
    return result


def source(fmt, layout, write):
    bits, kind, order = layout
    stride = sum(bits) // 8
    integer = kind in "ui"
    qualifier = "" if write else "readonly "
    code = ["""#version 450
#extension GL_KHR_memory_scope_semantics : require
layout(local_size_x=1) in;
layout(constant_id=0) const uint bias=0;
layout(constant_id=1) const uint count=1;
layout(set=0,binding=0,std430) """ + qualifier + "buffer Storage { uint words[]; };",
            "void put(uint index, uvec4 value) {" if write else "uvec4 fetch(uint index) {",
            "if(index>=count) return" + (";" if write else " uvec4(0);"),
            f"uint addr=bias+index*{stride}u;"]
    if not write:
        code.append("uvec4 value=uvec4(0u,0u,0u," + ("1u" if integer else "floatBitsToUint(1.0)") + ");")
    for wi in range((stride + 3)//4):
        load = f"words[(addr>>2)+{wi}u]"
        if stride < 4:
            # Neighbouring packed texels may be written by an independent invocation.
            load = f"atomicLoad({load},gl_ScopeQueueFamily,gl_StorageSemanticsBuffer,gl_SemanticsRelaxed)"
        code.append(f"uint w{wi}=" + ("0u;" if write else load+";"))
    if stride < 4:
        code.append("uint shift=(addr&3u)*8u;")
        if not write:
            code.append("w0 >>= shift;")
    if kind == "e":
        if write:
            # Shared-exponent RGB9E5, with carry out of the rounded largest mantissa.
            code += ["vec3 rgb=clamp(uintBitsToFloat(value.xyz),vec3(0),vec3(65408));",
                     "float peak=max(rgb.x,max(rgb.y,rgb.z));",
                     "int exp5=clamp(int(floor(log2(max(peak,exp2(-16.0)))))+16,0,31);",
                     "if(roundEven(peak*exp2(24.0-float(exp5)))>=512.0) exp5=min(exp5+1,31);",
                     "uvec3 m=uvec3(roundEven(rgb*exp2(24.0-float(exp5))));",
                     "w0=m.x|(m.y<<9)|(m.z<<18)|(uint(exp5)<<27);"]
        else:
            code.append("value.xyz=floatBitsToUint(vec3(w0&511u,(w0>>9)&511u,(w0>>18)&511u)*exp2(float(w0>>27)-24.0));")
    else:
        at = 0
        for n, c in zip(bits, order):
            word, shift = divmod(at, 32)
            at += n
            mask = (1 << n) - 1
            signed_max = mask >> 1
            k = "n" if kind == "g" and c == 3 else kind
            if fmt in (88, 93) and c == 3:  # BGRX has implicit alpha one
                if write:
                    code.append(f"w{word}|=255u<<{shift};")
                continue
            if not write:
                raw = f"bitfieldExtract(w{word},{shift},{n})" if n != 32 else f"w{word}"
                si = f"bitfieldExtract(int(w{word}),{shift},{n})"
                if k == "i": raw = f"uint({si})"
                elif k == "s": raw = f"floatBitsToUint(max(-1.0,float({si})/{signed_max}.0))"
                elif k in "ng":
                    x = f"(float({raw})/{mask}.0)"
                    if k == "g": x = f"({x}<=0.04045?{x}/12.92:pow(({x}+0.055)/1.055,2.4))"
                    raw = f"floatBitsToUint({x})"
                elif k == "p" or k == "f" and n == 16:
                    raw = f"floatBitsToUint(unpackHalf2x16({raw}<<{15-n if k=='p' else 0}).x)"
                code.append(f"value[{c}]={raw};")
            else:
                raw = f"value[{c}]"
                x = f"uintBitsToFloat({raw})"
                if k == "u" and n < 32:
                    raw = f"min({raw},{mask}u)"
                elif k == "i" and n < 32:
                    raw = f"uint(clamp(int({raw}),{-signed_max-1},{signed_max}))"
                elif k in "ng":
                    x = f"(isnan({x})?0.0:{x})"
                    if k == "g": x = f"({x}<=0.0031308?12.92*{x}:1.055*pow({x},1.0/2.4)-0.055)"
                    raw = f"uint(roundEven(clamp({x},0.0,1.0)*{mask}.0))"
                elif k == "s": raw = f"uint(int(roundEven(clamp(isnan({x})?0.0:{x},-1.0,1.0)*{signed_max}.0)))"
                elif k == "f" and n == 16: raw = f"packHalf2x16(vec2({x},0))"
                elif k == "p":
                    # Round the original float directly to the mantissa width (including subnormals).
                    mant = n-5
                    code += [f"float x{c}=max({x},0.0);",
                             f"uint e{c}=clamp(floatBitsToUint(x{c})>>23,113u,143u)-112u;",
                             f"uint m{c}=uint(roundEven(ldexp(x{c},15+{mant}-int(e{c}))));"]
                    raw = f"(isnan({x})?{mask}u:e{c}>=31u?{31<<mant}u:((e{c}-1u)<<{mant})+m{c})"
                code.append(f"w{word}=" + (raw if n == 32 else f"bitfieldInsert(w{word},{raw},{shift},{n})") + ";")
    if write and stride < 4:
        code += [f"uint mask={2**(stride*8)-1}u<<shift;",
                 "uint old=atomicLoad(words[addr>>2],gl_ScopeQueueFamily,gl_StorageSemanticsBuffer,gl_SemanticsRelaxed);",
                 "for(;;){uint desired=(old&~mask)|(w0<<shift);",
                 "uint seen=atomicCompSwap(words[addr>>2],old,desired,gl_ScopeQueueFamily,gl_StorageSemanticsBuffer,gl_SemanticsRelaxed,gl_StorageSemanticsBuffer,gl_SemanticsRelaxed);",
                 "if(seen==old) break; old=seen;}"]
    elif write:
        code.extend(f"words[(addr>>2)+{wi}u]=w{wi};" for wi in range((stride+3)//4))
    else:
        code.append("return value;")
    code.append("}")
    # The entry point is discarded. Keep the callable function in unoptimized glslc output.
    code.append("void main(){put(0u,uvec4(1));}" if write else "void main(){uvec4 v=fetch(0u);}")
    return "\n".join(code)


def bake(tool_dir, path, fmt, layout, write):
    stem = path / f"f{fmt}_{int(write)}"
    glsl = stem.with_suffix(".comp")
    glsl.write_text(source(fmt, layout, write), encoding="ascii")
    def tool(name, *args):
        return subprocess.check_output([tool_dir / (name + ".exe"), *args], text=True)
    tool("glslc", "--target-env=vulkan1.3", "-O0", glsl, "-o", stem.with_suffix(".spv"))
    asm = tool("spirv-dis", "--raw-id", stem.with_suffix(".spv"))
    def find(pat):
        return int(re.search(pat, asm, re.M)[1])
    entry = find(r'OpEntryPoint GLCompute %(\d+)')
    func = find(r'OpName %(\d+) "(?:fetch|put)\(')
    storage = find(r'OpDecorate %(\d+) Binding 0\b')
    bias = find(r'OpDecorate %(\d+) SpecId 0\b')
    count = find(r'OpDecorate %(\d+) SpecId 1\b')
    uint = find(r'^\s*%(\d+) = OpTypeInt 32 0$')
    vec4 = find(r'^\s*%(\d+) = OpTypeVector %' + str(uint) + r' 4$')
    local_uint = find(r'^\s*%(\d+) = OpTypePointer Function %' + str(uint) + '$')
    local_vec = find(r'^\s*%(\d+) = OpTypePointer Function %' + str(vec4) + '$')
    skip_main = False
    clean = []
    for line in asm.splitlines():
        words = line.split()
        if not words or words[0] == ";": continue
        op = words[2] if words[0][0] == "%" else words[0]
        if op == "OpFunction": skip_main = int(words[0][1:]) == entry
        if skip_main: continue
        if op in ("OpName","OpMemberName","OpSource","OpEntryPoint","OpExecutionMode","OpExecutionModeId",
                  "OpModuleProcessed","OpSourceExtension","OpMemoryModel","OpCapability","OpExtension"): continue
        if op == "OpDecorate" and words[2] in ("Binding","DescriptorSet","SpecId","BuiltIn"): continue
        clean.append(line)
    a = stem.with_suffix(".asm")
    def assemble(delta):
        # Assembly also works for a relocatable instruction stream without an entry point.
        a.write_text(re.sub(r'%(\d+)', lambda m: "%"+str(int(m[1])+delta), "\n".join(clean)),encoding="ascii")
        dest = stem.with_suffix(".bin")
        tool("spirv-as","--preserve-numeric-ids","--target-env","spv1.6",a,"-o",dest)
        data=dest.read_bytes()
        return struct.unpack(f"<{len(data)//4}I",data)
    base, moved = assemble(0), assemble(8192)
    stream = []
    i = 5
    while i < len(base):
        length = base[i]>>16
        assert length <= 32
        mask = sum((base[i+j] != moved[i+j]) << j for j in range(length))
        stream.extend((mask, *base[i:i+length]))
        i += length
    return [base[3],func,storage,bias,count,uint,vec4,local_uint,local_vec,len(stream),*stream]


def generate(ndk, output):
    tools = ndk / "shader-tools/windows-x86_64"
    jobs = [(fmt, layout, w) for fmt,layout in formats().items() for w in (False,True)]
    with tempfile.TemporaryDirectory(prefix="rdvk-texel-") as folder, ThreadPoolExecutor(4) as pool:
        data = list(pool.map(lambda x: bake(tools,Path(folder),*x),jobs))
    lines = ["// Offline glslc typed buffer accessors. Generated by texel_helpers.py.", "#pragma once",
             "#include <cstdint>", "namespace rdvk::texel {", "inline constexpr uint32_t fragments[] = {"]
    offsets = {}
    offset = 1
    lines.append("0,")
    for (fmt,_,w),words in zip(jobs,data):
        offsets[(fmt,w)] = offset
        offset += len(words)
        for i in range(0,len(words),16):
            lines.append(",".join(map(str,words[i:i+16]))+",")
    lines += ["};","inline constexpr uint32_t offsets[][2] = {"]
    for fmt in range(max(formats())+1):
        lines.append("{%d,%d}," % (offsets.get((fmt,False),0),offsets.get((fmt,True),0)))
    lines += ["};","}",""]
    output.write_text("\n".join(lines),encoding="ascii")
