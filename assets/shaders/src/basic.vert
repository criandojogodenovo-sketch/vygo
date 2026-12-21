#version 450
// VYGO — shader básico: MVP + cor por vértice + iluminação lambert simples

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;

layout(push_constant) uniform Push {
    mat4 model;
    mat4 viewProj;
} push;

layout(location = 0) out vec3 fragColor;
layout(location = 1) out vec3 fragNormal;
layout(location = 2) out vec3 fragWorldPos;

void main()
{
    vec4 world = push.model * vec4(inPosition, 1.0);
    gl_Position = push.viewProj * world;
    fragColor   = inColor;
    fragNormal  = normalize(mat3(push.model) * inNormal);
    fragWorldPos = world.xyz;
}
