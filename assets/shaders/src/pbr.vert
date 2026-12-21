#version 450
// VYGO — shader PBR (assets importados): VertexPNU + material via UBO.
// Cook-Torrance simplificado (metallic-roughness, GGX), uma luz direcional.

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;

layout(push_constant) uniform Push {
    mat4 model;
    mat4 viewProj;
} push;

layout(location = 0) out vec3 fragNormal;
layout(location = 1) out vec2 fragUV;
layout(location = 2) out vec3 fragWorldPos;

void main()
{
    vec4 world = push.model * vec4(inPosition, 1.0);
    gl_Position = push.viewProj * world;
    fragNormal  = normalize(mat3(push.model) * inNormal);
    fragUV      = inUV;
    fragWorldPos = world.xyz;
}
