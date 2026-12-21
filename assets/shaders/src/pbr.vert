#version 450
// VYGO — shader PBR (assets importados): VertexPNU + material via UBO.
// Cook-Torrance simplificado (metallic-roughness, GGX), uma luz direcional.

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inTangent; // w = sinal (bitangent)

layout(push_constant) uniform Push {
    mat4 model;
    mat4 viewProj;
} push;

layout(location = 0) out vec3 fragNormal;
layout(location = 1) out vec2 fragUV;
layout(location = 2) out vec3 fragWorldPos;
layout(location = 3) out mat3 fragTBN; // TBN real (tangente|bitangente|normal)

void main()
{
    vec4 world = push.model * vec4(inPosition, 1.0);
    gl_Position = push.viewProj * world;

    vec3 N = normalize(mat3(push.model) * inNormal);
    fragNormal = N;
    fragUV = inUV;
    fragWorldPos = world.xyz;

    // TBN: tangente importada quando presente (w>=0); senão derivada de UV
    vec3 T = mat3(push.model) * inTangent.xyz;
    if (dot(T, T) < 1e-8) // sem tangente: base ortonormal de N
    {
        vec3 up = abs(N.y) < 0.999 ? vec3(0, 1, 0) : vec3(1, 0, 0);
        T = normalize(cross(up, N));
    }
    else
    {
        T = normalize(T - N * dot(T, N)); // re-ortonormalizar ao plano
    }
    float w = (inTangent.w < 0.0) ? -1.0 : 1.0;
    vec3 B = w * cross(N, T);
    fragTBN = mat3(T, B, N);
}
