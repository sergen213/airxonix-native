#version 460
#extension GL_GOOGLE_include_directive : enable
#include "smaa.glsl"
#define SMAA_INCLUDE_PS 0
#include "../third_party/smaa/SMAA.hlsl"
layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_offset[3];
layout(location = 4) out vec2 out_pixel;
void main() {
    out_uv = vec2(VERTEX_INDEX & 1, VERTEX_INDEX >> 1) * 2;
    gl_Position = vec4(out_uv * 2 - 1, 0, 1);
    out_pixel = vec2(0);
    out_offset[0] = out_offset[1] = out_offset[2] = vec4(0);
#if PASS == 0
    SMAAEdgeDetectionVS(out_uv, out_offset);
#elif PASS == 1
    SMAABlendingWeightCalculationVS(out_uv, out_pixel, out_offset);
#else
    SMAANeighborhoodBlendingVS(out_uv, out_offset[0]);
#endif
}
