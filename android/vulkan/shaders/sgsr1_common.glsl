// Vulkan adaptation of pinned Qualcomm SGSR 1; see config/dependencies.json and licenses/SGSR1.BSD-3-Clause.txt.
#ifdef SGSR_HALF
#define SFloat float16_t
#define SVec2 f16vec2
#define SVec3 f16vec3
#define SVec4 f16vec4
#else
#define SFloat float
#define SVec2 vec2
#define SVec3 vec3
#define SVec4 vec4
#endif
//============================================================================================================
//
//
//                  Copyright (c) 2025, Qualcomm Innovation Center, Inc. All rights reserved.
//                              SPDX-License-Identifier: BSD-3-Clause
//
//============================================================================================================




////////////////////////
// USER CONFIGURATION //
////////////////////////

/*
* Operation modes:
* RGBA -> 1
* RGBY -> 3
* LERP -> 4
*/
#define OperationMode 1
layout(constant_id = 5) const bool s_preserve_alpha = false;

/*
* If set, will use edge direction to improve visual quality
* Expect a minimal cost increase
*/
#define UseEdgeDirection

#define EdgeThreshold SFloat(8.0)/SFloat(255.0)

#define EdgeSharpness SFloat(2.0)

// #define UseUniformBlock

////////////////////////
////////////////////////
////////////////////////

layout(constant_id = 3) const uint s_output_width = 1;
layout(constant_id = 4) const uint s_output_height = 1;
#include "present_coord.glsl"
layout(set = 0, binding = 0) uniform sampler2D ps0;
layout(push_constant) uniform present_info_t { ivec2 src_offset; uvec2 src_extent; };
layout(location=0) in vec2 source_uv;
layout(location=0) out vec4 out_Target0;
#define ViewportInfo vec4[](vec4(1.0 / vec2(src_extent), vec2(src_extent)))
#define in_TEXCOORD0 vec4(logical_uv, 0.0, 0.0)

SFloat fastLanczos2(SFloat x)
{
	SFloat wA = x-SFloat(4.0);
	SFloat wB = x*wA-wA;
	wA *= wA;
	return wB*wA;
}

#if defined(UseEdgeDirection)
SVec2 weightY(SFloat dx, SFloat dy, SFloat c, SVec3 data)
#else
SVec2 weightY(SFloat dx, SFloat dy, SFloat c, SFloat data)
#endif
{
#if defined(UseEdgeDirection)
	SFloat std = data.x;
	SVec2 dir = data.yz;

	SFloat edgeDis = ((dx*dir.y)+(dy*dir.x));
	SFloat x = (((dx*dx)+(dy*dy))+((edgeDis*edgeDis)*((clamp(((c*std)*(c*std)),SFloat(0.0),SFloat(1.0))*SFloat(0.7))+-SFloat(1.0))));
#else
	SFloat std = data;
	SFloat x = ((dx*dx)+(dy* dy))* SFloat(0.55) + clamp(abs(c)*std, SFloat(0.0), SFloat(1.0));
#endif

	SFloat w = fastLanczos2(x);
	return SVec2(w, w * c);	
}

SVec2 edgeDirection(SVec4 left, SVec4 right)
{
	SVec2 dir;
	SFloat RxLz = (right.x + (-left.z));
	SFloat RwLy = (right.w + (-left.y));
	SVec2 delta;
	delta.x = (RxLz + RwLy);
	delta.y = (RxLz + (-RwLy));
	// Normalize in FP32: the original epsilon is subnormal in FP16/FTZ.
	SFloat lengthInv = SFloat(inversesqrt(dot(vec2(delta), vec2(delta)) + 6.103515625e-5));
	dir.x = (delta.x * lengthInv);
	dir.y = (delta.y * lengthInv);
	return dir;
}

void main()
{
	// Interpolation rounding varies by triangle orientation and can even
	// change floor(imgCoord). Use identical centers for all four transforms.
	vec2 logical_uv = s_transform == 0u ? source_uv :
	    logicalCenter() * (1.0 / vec2(s_output_width, s_output_height));
	vec4 center = textureLod(ps0,in_TEXCOORD0.xy,0.0);
	SVec4 color;
	if(OperationMode == 1)
		color.xyz = SVec3(center.xyz);
	else
		color.xyzw = SVec4(center);

	float xCenter;
	xCenter = abs(in_TEXCOORD0.x+-0.5);
	float yCenter;
	yCenter = abs(in_TEXCOORD0.y+-0.5);

	//todo: config the SR region based on needs
	//if ( OperationMode!=4 && xCenter*xCenter+yCenter*yCenter<=0.4 * 0.4)
	if ( OperationMode!=4)
	{
		vec2 imgCoord = ((in_TEXCOORD0.xy*ViewportInfo[0].zw)+vec2(-0.5,0.5));
		vec2 imgCoordPixel = floor(imgCoord);
		vec2 coord = (imgCoordPixel*ViewportInfo[0].xy);
		SVec2 pl = SVec2(imgCoord+(-imgCoordPixel));
		SVec4  left = SVec4(textureGather(ps0,coord, OperationMode));

		SFloat edgeVote = abs(left.z - left.y) + abs(color[OperationMode] - left.y)  + abs(color[OperationMode] - left.z) ;
		if(edgeVote > EdgeThreshold)
		{
			coord.x += ViewportInfo[0].x;

			SVec4 right = SVec4(textureGather(ps0,coord + vec2(ViewportInfo[0].x, SFloat(0.0)), OperationMode));
			SVec4 upDown;
			upDown.xy = SVec4(textureGather(ps0,coord + vec2(SFloat(0.0), -ViewportInfo[0].y),OperationMode)).wz;
			upDown.zw  = SVec4(textureGather(ps0,coord+ vec2(SFloat(0.0), ViewportInfo[0].y), OperationMode)).yx;

			SFloat mean = (left.y+left.z+right.x+right.w)*SFloat(0.25);
			left = left - SVec4(mean);
			right = right - SVec4(mean);
			upDown = upDown - SVec4(mean);
			color.w =color[OperationMode] - mean;

			SFloat sum = (((((abs(left.x)+abs(left.y))+abs(left.z))+abs(left.w))+(((abs(right.x)+abs(right.y))+abs(right.z))+abs(right.w)))+(((abs(upDown.x)+abs(upDown.y))+abs(upDown.z))+abs(upDown.w)));				
			SFloat sumMean = SFloat(min(10.14185 / max(float(sum), 6.103515625e-5), 65504.0));
			// Store reciprocal deviation rather than its square to avoid FP16 overflow.
			SFloat std = sumMean;	

#if defined(UseEdgeDirection)
			SVec3 data = SVec3(std, edgeDirection(left, right));
#else
			SFloat data = std;
#endif
			SVec2 aWY = weightY(pl.x, pl.y+SFloat(1.0), upDown.x,data);				
			aWY += weightY(pl.x-SFloat(1.0), pl.y+SFloat(1.0), upDown.y,data);
			aWY += weightY(pl.x-SFloat(1.0), pl.y-SFloat(2.0), upDown.z,data);
			aWY += weightY(pl.x, pl.y-SFloat(2.0), upDown.w,data);			
			aWY += weightY(pl.x+SFloat(1.0), pl.y-SFloat(1.0), left.x,data);
			aWY += weightY(pl.x, pl.y-SFloat(1.0), left.y,data);
			aWY += weightY(pl.x, pl.y, left.z,data);
			aWY += weightY(pl.x+SFloat(1.0), pl.y, left.w,data);
			aWY += weightY(pl.x-SFloat(1.0), pl.y-SFloat(1.0), right.x,data);
			aWY += weightY(pl.x-SFloat(2.0), pl.y-SFloat(1.0), right.y,data);
			aWY += weightY(pl.x-SFloat(2.0), pl.y, right.z,data);
			aWY += weightY(pl.x-SFloat(1.0), pl.y, right.w,data);

			SFloat finalY = abs(float(aWY.x)) >= 6.103515625e-5 ? aWY.y/aWY.x : SFloat(0.0);
			SFloat maxY = max(max(left.y,left.z),max(right.x,right.w));
			SFloat minY = min(min(left.y,left.z),min(right.x,right.w));
			SFloat deltaY = clamp(EdgeSharpness*finalY, minY, maxY) -color.w;			
			
			//smooth high contrast input
			deltaY = clamp(deltaY, -SFloat(23.0) / SFloat(255.0), SFloat(23.0) / SFloat(255.0));

			color.x = clamp((color.x+deltaY),SFloat(0.0),SFloat(1.0));
			color.y = clamp((color.y+deltaY),SFloat(0.0),SFloat(1.0));
			color.z = clamp((color.z+deltaY),SFloat(0.0),SFloat(1.0));
		}
	}

	color.w = s_preserve_alpha ? SFloat(center.a) : SFloat(1.0);
	out_Target0 = vec4(color);
}
