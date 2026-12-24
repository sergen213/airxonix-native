#version 460
#extension GL_EXT_ray_tracing : require
struct Found { uint instance, triangle; vec2 barycentrics; float t; };
layout(location = 0) rayPayloadInEXT Found payload;
hitAttributeEXT vec2 barycentrics;
void main() { payload = Found(gl_InstanceCustomIndexEXT, gl_PrimitiveID, barycentrics, gl_HitTEXT); }
