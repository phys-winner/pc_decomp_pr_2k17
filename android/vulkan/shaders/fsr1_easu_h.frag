#version 450
/* FP16 variant of fsr1_easu.frag (FSR_EASU_H: packed half math, two taps per instruction; Adreno runs
 * FP16 at twice the FP32 rate).  present.cpp uses it when the device has shaderFloat16, unless
 * debug.prey.fsr_half=0.  ffx_a.h comes first: its #extension lines must precede every other token. */
#extension GL_GOOGLE_include_directive : require

#define A_GPU 1
#define A_GLSL 1
#define A_HALF 1
#include "ffx_a.h"

layout(constant_id = 3) const uint s_output_width = 1;
layout(constant_id = 4) const uint s_output_height = 1;
#include "present_coord.glsl"
layout(constant_id = 5) const bool s_preserve_alpha = false;
layout(set = 0, binding = 0) uniform sampler2D s_image;
layout(location = 0) out vec4 o_color;
layout(push_constant) uniform present_info_t { ivec2 src_offset; uvec2 src_extent; };

#define FSR_EASU_H 1
AH4 FsrEasuRH(AF2 p) { return AH4(textureGather(s_image, p, 0)); }
AH4 FsrEasuGH(AF2 p) { return AH4(textureGather(s_image, p, 1)); }
AH4 FsrEasuBH(AF2 p) { return AH4(textureGather(s_image, p, 2)); }
#include "ffx_fsr1.h"

void main() {
  AU4 c0, c1, c2, c3;
  FsrEasuCon(c0, c1, c2, c3, AF1(src_extent.x), AF1(src_extent.y),
    AF1(src_extent.x), AF1(src_extent.y), AF1(s_output_width), AF1(s_output_height));
  AH3 color;
  FsrEasuH(color, AU2(logicalCenter()), c0, c1, c2, c3);
  o_color = vec4(AF3(color), s_preserve_alpha ? textureLod(s_image, logicalCenter() / vec2(s_output_width, s_output_height), 0.0).a : 1.0);
}
