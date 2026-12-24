#version 460
#extension GL_GOOGLE_include_directive : enable
#include "smaa.glsl"
#define SMAA_INCLUDE_VS 0
#include "../third_party/smaa/SMAA.hlsl"
layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_offset[3];
layout(location = 4) in vec2 in_pixel;
TEXTURE(0) input0;
TEXTURE(1) input1;
TEXTURE(2) input2;
layout(location = 0) out vec4 out_color;
void main() {
#if PASS == 0
    out_color = vec4(SMAAColorEdgeDetectionPS(in_uv, in_offset, input0), 0, 0);
#elif PASS == 1
    out_color = SMAABlendingWeightCalculationPS(in_uv, in_pixel, in_offset, input0, input1, input2, vec4(0));
#else
    out_color = SMAANeighborhoodBlendingPS(in_uv, in_offset[0], input0, input1);
#endif
}
