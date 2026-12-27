#version 450
/* Present-time AMD FSR 1 EASU of the native Vulkan device (android/vulkan/lib/present.cpp): the
 * shader of android/dxvk/fsr1_present.frag (D3D11/DXVK path) without the gamma ramp, which the
 * native presenter never uses.  Output size in specialization constants 3 and 4, source size
 * in the push constants; plain presentation also takes the corner of the picture from them. */
#extension GL_GOOGLE_include_directive : require

layout(constant_id = 3) const uint s_output_width = 1;
layout(constant_id = 4) const uint s_output_height = 1;
#include "present_coord.glsl"
layout(constant_id = 5) const bool s_preserve_alpha = false;
layout(set = 0, binding = 0) uniform sampler2D s_image;
layout(location = 0) out vec4 o_color;
layout(push_constant) uniform present_info_t { ivec2 dst_offset; uvec2 src_extent; };

#define A_GPU 1
#define A_GLSL 1
#include "ffx_a.h"
#define FSR_EASU_F 1
AF4 FsrEasuRF(AF2 p) { return textureGather(s_image, p, 0); }
AF4 FsrEasuGF(AF2 p) { return textureGather(s_image, p, 1); }
AF4 FsrEasuBF(AF2 p) { return textureGather(s_image, p, 2); }
#include "ffx_fsr1.h"

// Specialize out EASU for plain presentation. Both paths use the same
// descriptor and push constants, including when the UI is the source.
layout(constant_id = 7) const bool s_plain = false;
void main() {
  if (s_plain) {
    vec2 p = logicalCenter(gl_FragCoord.xy - vec2(dst_offset));   /* black bars around it */
    uvec2 size = uvec2(s_output_width, s_output_height);
    o_color = src_extent == size ? texelFetch(s_image, ivec2(p), 0)
                                 : textureLod(s_image, p / vec2(size), 0.0);
    return;
  }
  AU4 c0, c1, c2, c3;
  FsrEasuCon(c0, c1, c2, c3, AF1(src_extent.x), AF1(src_extent.y),
    AF1(src_extent.x), AF1(src_extent.y), AF1(s_output_width), AF1(s_output_height));
  AF3 color;
  FsrEasuF(color, AU2(logicalCenter()), c0, c1, c2, c3);
  o_color = vec4(color, s_preserve_alpha ? textureLod(s_image, logicalCenter() / vec2(s_output_width, s_output_height), 0.0).a : 1.0);
}
