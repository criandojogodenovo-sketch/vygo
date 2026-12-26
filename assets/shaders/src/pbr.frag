#version 450
// VYGO — PBR metallic-roughness (Cook-Torrance GGX) com iluminação dinâmica.
// Material: UBO set=0 binding=0; texturas binding=1..5 (flags por bits).
// Luzes: UBO global set=1 binding=0 (directional/point/spot + ambient).

layout(set = 0, binding = 0) uniform Material {
    vec4 baseColor;    // factor (a = opacity)
    vec4 emissiveMR;   // xyz: emissive
    vec4 params;       // x: metallic, y: roughness, z: flags, w: _
} mat;

layout(set = 0, binding = 1) uniform sampler2D texBaseColor;
layout(set = 0, binding = 2) uniform sampler2D texNormal;
layout(set = 0, binding = 3) uniform sampler2D texMetalRough;
layout(set = 0, binding = 4) uniform sampler2D texEmissive;
layout(set = 0, binding = 5) uniform sampler2D texOcclusion;

struct LightData {
    vec4 posDirType;   // xyz: pos (point/spot) ou dir (directional); w: tipo
    vec4 colorRange;   // rgb: cor*intensidade; a: alcance (point/spot)
    vec4 dirCutoff;    // xyz: direção (spot); w: cos(cutoff externo)
    vec4 coneInner;    // w: cos(cutoff INTERNO do spot (inspector)
};

layout(set = 1, binding = 0) uniform Lights {
    vec4 ambient;         // rgb: cor ambiente; a: nº de luzes ativas
    LightData lights[8];
    vec4 extra;           // A4: xyz = posição MUNDIAL da câmara (V)
} lt;

layout(location = 0) in vec3 fragNormal;
layout(location = 1) in vec2 fragUV;
layout(location = 2) in vec3 fragWorldPos;
layout(location = 3) in mat3 fragTBN;

layout(location = 0) out vec4 outColor;

const float HAS_BASE  = 1.0;
const float HAS_NORM  = 2.0;
const float HAS_MR    = 4.0;
const float HAS_EMIS  = 8.0;
const float HAS_OCCL  = 16.0;

// tipos em posDirType.w
const float TYPE_DIR = 0.0;
const float TYPE_POINT = 1.0;
const float TYPE_SPOT = 2.0;

vec3 ShadeLight(vec3 N, vec3 V, vec3 base, float metallic, float roughness,
                vec3 F0, LightData L)
{
    vec3 lightDir;    // aponta para a fonte
    float atten = 1.0;
    float cone = 1.0; // fator de cone para spot

    if (L.posDirType.w == TYPE_DIR)
    {
        lightDir = normalize(-L.posDirType.xyz);
    }
    else
    {
        vec3 toL = L.posDirType.xyz - fragWorldPos;
        float d = length(toL);
        lightDir = toL / max(d, 1e-4);
        float r = max(L.colorRange.a, 1e-4);
        if (d > r) return vec3(0.0);
        // atenuação: (1 - d/r)^2
        atten = clamp(1.0 - d / r, 0.0, 1.0);
        atten *= atten;

        if (L.posDirType.w == TYPE_SPOT)
        {
            // bloco 7: o cone INTERNO vem do INSPECTOR (UBO coneInner.w) —
            // antes era inventado no shader (cOuter+0.08 fixo)
            float cOuter = L.dirCutoff.w;
            float cInner = clamp(L.coneInner.w, cOuter + 0.001, 0.9995);
            float cd = dot(-lightDir, normalize(L.dirCutoff.xyz));
            cone = clamp((cd - cOuter) / max(cInner - cOuter, 1e-4), 0.0, 1.0);
            cone *= cone;
        }
    }

    vec3 H = normalize(V + lightDir);
    float NdotL = max(dot(N, lightDir), 0.0) * cone;
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    float a = roughness * roughness;
    float a2 = a * a;
    float dDen = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159265 * dDen * dDen);

    float k = a * 0.5;
    float gV = NdotV / (NdotV * (1.0 - k) + k);
    float gL = NdotL / (max(NdotL, 0.001) * (1.0 - k) + k);
    float G = gV * gL;

    float f5 = 1.0 - VdotH;
    vec3 F = F0 + (1.0 - F0) * (f5 * f5 * f5 * f5 * f5);

    vec3 spec = (D * G) / (4.0 * NdotV * max(NdotL, 0.001) + 0.001) * F * NdotL;
    vec3 kd = (1.0 - F) * (1.0 - metallic);
    vec3 diffuse = kd * base / 3.14159265 * NdotL;

    return (diffuse + spec) * L.colorRange.rgb * atten;
}

void main()
{
    float flags = mat.params.z;
    vec3 N = normalize(fragNormal);

    // ---- material efetivo (textura * fator)
    // bloco 7: as texturas de COR chegam em sRGB (amostradas como UNORM);
    // a saída aplica gama no fim, logo o pipeline ESPERA linear — sem
    // esta conversão o material era codificado DUAS VEZES ("lavado").
    // Normal/metal-rough NÃO passam por aqui (são dados lineares).
    vec4 base = mat.baseColor;
    if (flags >= HAS_BASE)
    {
        flags -= HAS_BASE;
        vec4 tex = texture(texBaseColor, fragUV);
        tex.rgb = pow(tex.rgb, vec3(2.2)); // sRGB -> linear
        base = tex * mat.baseColor;
    }

    float metallic  = mat.params.x;
    float roughness = clamp(mat.params.y, 0.04, 1.0);
    if (flags >= HAS_MR)
    {
        flags -= HAS_MR;
        vec3 mr = texture(texMetalRough, fragUV).rgb; // GLTF: G=metal, B=rough
        metallic  *= mr.g;
        roughness  = clamp(roughness * mr.b, 0.04, 1.0);
    }

    // normal map com TBN REAL (tangente importada ou derivada no vértice)
    if (flags >= HAS_NORM)
    {
        flags -= HAS_NORM;
        vec3 nTex = texture(texNormal, fragUV).rgb * 2.0 - 1.0;
        N = normalize(fragTBN * nTex);
    }

    // occlusion (5A.3): modula luz ambiente/indireta
    float occl = 1.0;
    if (flags >= HAS_OCCL)
    {
        flags -= HAS_OCCL;
        occl = mix(1.0, texture(texOcclusion, fragUV).r, 0.8);
    }

    vec3 emissive = mat.emissiveMR.xyz;
    if (flags >= HAS_EMIS)
    {
        flags -= HAS_EMIS;
        vec3 em = texture(texEmissive, fragUV).rgb;
        em = pow(em, vec3(2.2)); // sRGB -> linear (igual ao baseColor)
        emissive += em * mat.emissiveMR.xyz;
    }

    // ---- iluminação dinâmica (UBO global set=1)
    // A4: V aponta da superfície para a CÂMARA (antes era
    // normalize(-fragWorldPos), que só é correto com a câmara na
    // origem — o brilho especular mudava de sítio ao orbitar).
    vec3 V = normalize(lt.extra.xyz - fragWorldPos);
    vec3 F0 = mix(vec3(0.04), base.rgb, metallic);

    vec3 color = vec3(0.0);
    int nLights = int(lt.ambient.a + 0.5);
    for (int i = 0; i < 8; ++i)
    {
        if (i >= nLights) break;
        color += ShadeLight(N, V, base.rgb, metallic, roughness, F0,
                            lt.lights[i]);
    }
    // ambiente * occlusion
    color += lt.ambient.rgb * base.rgb * 0.45 * occl;
    color += emissive;

    // tonemap simples (sem HDR pipeline): Reinhard suave
    color = color / (color + vec3(1.0)) * 1.35;

    // A4: GAMA na saída linear. A swapchain é B8G8R8A8_UNORM com
    // colorSpace SRGB_NONLINEAR (Swapchain.cpp): o compositor espera
    // valores GAMMA-CODIFICADOS; escrever linear deixava tudo escuro
    // e lavado. pow(1/2.2) só quando o alvo é UNORM (um dia, com
    // formato _SRGB8, o hardware faz a codificação e isto sai).
    color = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));

    outColor = vec4(color, base.a);
}
