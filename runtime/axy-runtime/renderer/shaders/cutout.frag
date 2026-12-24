#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "cutout.glsl"
layout(location = 2) in vec2 in_uv;
layout(location = 4) flat in uint in_draw;
void main() { cut_out(draws[in_draw], in_uv); }
