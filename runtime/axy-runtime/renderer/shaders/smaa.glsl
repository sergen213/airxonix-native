#include "common.glsl"
// SMAA 1x (Jimenez et al.), MIT licence, see third_party/smaa. This file only adapts it to separate textures.
PUSH { vec4 metrics; } push;
#define SMAA_RT_METRICS push.metrics
#define SMAA_PRESET_ULTRA
#define SMAA_CUSTOM_SL
#define SMAATexture2D(tex) TEXTURE2D tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) textureLod(SMOOTH(tex), coord, 0.0)
#define SMAASampleLevelZeroPoint(tex, coord) nearest(tex, coord)
#define SMAASampleLevelZeroOffset(tex, coord, offset) textureLodOffset(SMOOTH(tex), coord, 0.0, offset)
#define SMAASample(tex, coord) textureLod(SMOOTH(tex), coord, 0.0)
#define SMAASamplePoint(tex, coord) nearest(tex, coord)
#define SMAASampleOffset(tex, coord, offset) textureLodOffset(SMOOTH(tex), coord, 0.0, offset)
#define SMAAGather(tex, coord) textureGather(SMOOTH(tex), coord)
#define SMAA_FLATTEN
#define SMAA_BRANCH
#define lerp(a, b, t) mix(a, b, t)
#define saturate(a) clamp(a, 0.0, 1.0)
#define mad(a, b, c) fma(a, b, c)
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define int2 ivec2
#define int3 ivec3
#define int4 ivec4
#define bool2 bvec2
#define bool3 bvec3
#define bool4 bvec4
