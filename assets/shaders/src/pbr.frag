#version 450
// VYGO — PBR metallic-roughness (Cook-Torrance GGX simplificado).
// Material: UBO set=0 binding=0; texturas binding=1..4 (flags por bits).

layout(set = 0, binding = 0) uniform Material {
    vec4 baseColor;    // factor (a = opacity)
    vec4 emissiveMR;   // xyz: emissive
    vec4 params;       // x: metallic, y: roughness, z: flags, w: _
} mat;

layout(set = 0, binding = 1) uniform sampler2D texBaseColor;
layout(set = 0, binding = 2) uniform sampler2D texNormal;
layout(set = 0, binding = 3) uniform sampler2D texMetalRough;
layout(set = 0, binding = 4) uniform sampler2D texEmissive;

layout(location = 0) in vec3 fragNormal;
layout(location = 1) in vec2 fragUV;
layout(location = 2) in vec3 fragWorldPos;

layout(location = 0) out vec4 outColor;

const float HAS_BASE  = 1.0;
const float HAS_NORM  = 2.0;
const float HAS_MR    = 4.0;
const float HAS_EMIS  = 8.0;

const vec3  LIGHT_DIR   = normalize(vec3(0.4, 0.8, 0.45));
const vec3  LIGHT_COLOR = vec3(1.0);
const float AMBIENT     = 0.06;

void main()
{
    float flags = mat.params.z;
    vec3 N = normalize(fragNormal);

    // ---- material efetivo (textura * fator)
    vec4 base = mat.baseColor;
    if (flags >= HAS_BASE) { flags -= HAS_BASE; base = texture(texBaseColor, fragUV) * mat.baseColor; }

    float metallic  = mat.params.x;
    float roughness = clamp(mat.params.y, 0.04, 1.0);
    if (flags >= HAS_MR)
    {
        flags -= HAS_MR;
        vec3 mr = texture(texMetalRough, fragUV).rgb; // GLTF: G=metal, B=rough
        metallic  *= mr.g;
        roughness  = clamp(roughness * mr.b, 0.04, 1.0);
    }

    if (flags >= HAS_NORM)
    {
        flags -= HAS_NORM;
        vec3 nTex = texture(texNormal, fragUV).rgb * 2.0 - 1.0;
        vec3 up = abs(N.y) < 0.999 ? vec3(0, 1, 0) : vec3(1, 0, 0);
        vec3 T = normalize(cross(up, N));
        vec3 B = cross(N, T);
        N = normalize(T * nTex.x + B * nTex.y + N * nTex.z);
    }

    vec3 emissive = mat.emissiveMR.xyz;
    if (flags >= HAS_EMIS)
        emissive += texture(texEmissive, fragUV).rgb * mat.emissiveMR.xyz;

    // ---- Cook-Torrance GGX
    vec3 V = normalize(-fragWorldPos);
    vec3 L = LIGHT_DIR;
    vec3 H = normalize(V + L);

    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    float a  = roughness * roughness;
    float a2 = a * a;
    float dDen = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159265 * dDen * dDen);

    float k = a * 0.5;
    float gV = NdotV / (NdotV * (1.0 - k) + k);
    float gL = NdotL / (NdotL * (1.0 - k) + k);
    float G = gV * gL;

    vec3 F0 = mix(vec3(0.04), base.rgb, metallic);
    float f5 = 1.0 - VdotH;
    vec3 F = F0 + (1.0 - F0) * (f5 * f5 * f5 * f5 * f5);

    vec3 spec = (D * G) / (4.0 * NdotV * max(NdotL, 0.001) + 0.001) * F * NdotL;
    vec3 kd = (1.0 - F) * (1.0 - metallic);
    vec3 diffuse = kd * base.rgb / 3.14159265 * NdotL;

    vec3 color = (diffuse + spec) * LIGHT_COLOR + base.rgb * AMBIENT + emissive;

    // tonemap simples (sem HDR pipeline): Reinhard suave
    color = color / (color + vec3(1.0)) * 1.35;

    outColor = vec4(color, base.a);
}
