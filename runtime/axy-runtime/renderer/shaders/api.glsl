// The differences between Vulkan GLSL and OpenGL 4.5 GLSL (OPENGL is defined by opengl/shaders.cpp). OpenGL has no separate
// textures and samplers and no table of pictures: opengl/device.cpp binds the filter with each texture and the picture of
// each draw.
#ifdef OPENGL
layout(location = 0) uniform int first_instance;
#define VERTEX_INDEX gl_VertexID
#define INSTANCE_INDEX (gl_InstanceID + first_instance)
#define UNIFORMS(n) layout(std140, binding = n) uniform
#define BUFFER(n) layout(std430, binding = n) readonly buffer
#define PUSH layout(std140, binding = 1) uniform Push
#define TEXTURE2D sampler2D
#define TEXTURE(n) layout(binding = n) uniform sampler2D
#define TEXTURE_MS(n) layout(binding = n) uniform sampler2DMS
#define TARGET(n) layout(binding = n) uniform writeonly image2D
layout(binding = 10) uniform sampler2D picture_plain;
layout(binding = 11) uniform sampler2D picture_light;
layout(binding = 12) uniform sampler2DShadow shadow_compare;
#define SMOOTH(t) t
#define TILED(t) t
#define PICTURE(t, s) picture_plain
#define PICTURE_LIGHT(t, s) picture_light
#define PICTURE_SIZE(t) textureSize(picture_plain, 0)
#define SHADOW_MAP(t) shadow_compare
vec4 nearest(sampler2D t, vec2 uv) { ivec2 size = textureSize(t, 0); return texelFetch(t, clamp(ivec2(floor(uv * vec2(size))), ivec2(0), size - 1), 0); }
#else
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_shader_image_load_formatted : enable
#define VERTEX_INDEX gl_VertexIndex
#define INSTANCE_INDEX gl_InstanceIndex
#define UNIFORMS(n) layout(set = 0, binding = n, scalar) uniform
#define BUFFER(n) layout(set = 0, binding = n, scalar) readonly buffer
#define PUSH layout(push_constant) uniform Push
#define TEXTURE2D texture2D
#define TEXTURE(n) layout(set = 1, binding = n) uniform texture2D
#define TEXTURE_MS(n) layout(set = 1, binding = n) uniform texture2DMS
#define TARGET(n) layout(set = 1, binding = 10 + n) uniform writeonly image2D
layout(set = 0, binding = 6) uniform sampler samplers[6]; // linear wrap, nearest wrap, trilinear anisotropic wrap, linear clamp, nearest clamp, trilinear wrap
layout(set = 0, binding = 7) uniform texture2D textures[256];
layout(set = 0, binding = 9) uniform samplerShadow shadow_sampler;
#define SMOOTH(t) sampler2D(t, samplers[3])
#define TILED(t) sampler2D(t, samplers[2])
// Picture `t` as stored display values or as linear light, with sampler `s`.
#define PICTURE(t, s) sampler2D(textures[nonuniformEXT((t) * 2)], samplers[s])
#define PICTURE_LIGHT(t, s) sampler2D(textures[nonuniformEXT((t) * 2 + 1)], samplers[s])
#define PICTURE_SIZE(t) textureSize(textures[nonuniformEXT((t) * 2)], 0)
#define SHADOW_MAP(t) sampler2DShadow(t, shadow_sampler)
vec4 nearest(texture2D t, vec2 uv) { return textureLod(sampler2D(t, samplers[4]), uv, 0); }
#endif
