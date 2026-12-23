// VYGO Engine — VRenderer/Source/Geometry.cpp

#include "VRenderer/Geometry.hpp"

#include "VCore/Math.hpp"

namespace vygo::vr
{

GeneratedMesh MakeCube(f32 r, f32 g, f32 b)
{
    GeneratedMesh m;
    const f32 h = 0.5f;

    // 6 faces explícitas: 4 cantos CCW (vistos de fora) + normal
    struct Face
    {
        vc::math::Vec3 v[4];
        vc::math::Vec3 n;
    };
    const Face faces[6] = {
        // +Z (frente)
        {{{-h,-h, h}, { h,-h, h}, { h, h, h}, {-h, h, h}}, {0,0,1}},
        // -Z (trás)
        {{{ h,-h,-h}, {-h,-h,-h}, {-h, h,-h}, { h, h,-h}}, {0,0,-1}},
        // +Y (topo)
        {{{-h, h, h}, { h, h, h}, { h, h,-h}, {-h, h,-h}}, {0,1,0}},
        // -Y (base)
        {{{-h,-h,-h}, { h,-h,-h}, { h,-h, h}, {-h,-h, h}}, {0,-1,0}},
        // +X (direita)
        {{{ h,-h, h}, { h,-h,-h}, { h, h,-h}, { h, h, h}}, {1,0,0}},
        // -X (esquerda)
        {{{-h,-h,-h}, {-h,-h, h}, {-h, h, h}, {-h, h,-h}}, {-1,0,0}},
    };

    for (const Face& f : faces)
    {
        const u32 base = static_cast<u32>(m.vertices.size());
        for (const auto& v : f.v)
            m.vertices.push_back({v.x, v.y, v.z, f.n.x, f.n.y, f.n.z, r, g, b});
        m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    return m;
}

// T5: cápsula unitária — 2 hemisférios + cinta, eixo Y, normais suaves
// (posição normalizada nas calotas). Malha fechada única serve PNC.
GeneratedMesh MakeCapsule(f32 r, f32 g, f32 b)
{
    GeneratedMesh m;
    const f32 radius = 0.25f;   // raio
    const f32 cylHalf = 0.25f;  // meia-altura da cinta (altura total 1)
    const int segments = 20;    // divisões em volta
    const int rings = 6;        // anéis por hemisfério

    auto pushV = [&](f32 x, f32 y, f32 z)
    {
        const f32 len = std::sqrt(x * x + y * y + z * z);
        const f32 inv = (len > 1e-6f) ? 1.0f / len : 0.0f;
        m.vertices.push_back({x, y, z, x * inv, y * inv, z * inv, r, g, b});
    };

    // perfil de anéis (y, raio): calota superior (phi 0..90°), calota
    // inferior (phi 90..180°) — a cinta é a ligação entre os extremos
    // (y=±cylHalf, raio=radius).
    struct Ring { f32 y; f32 rad; };
    std::vector<Ring> ringsList;
    for (int i = 0; i <= rings; ++i)
    {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(rings);
        const f32 phi = t * 1.5707963f;
        ringsList.push_back({cylHalf + std::cos(phi) * radius,
                             std::sin(phi) * radius});
    }
    for (int i = 1; i <= rings; ++i)
    {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(rings);
        const f32 phi = 1.5707963f + t * 1.5707963f;
        ringsList.push_back({-cylHalf + std::cos(phi) * radius,
                             std::sin(phi) * radius});
    }

    const int R = static_cast<int>(ringsList.size());
    for (int ri = 0; ri < R; ++ri)
        for (int si = 0; si < segments; ++si)
        {
            const f32 a = (static_cast<f32>(si) / static_cast<f32>(segments))
                          * 6.2831853f;
            pushV(std::cos(a) * ringsList[ri].rad, ringsList[ri].y,
                  std::sin(a) * ringsList[ri].rad);
        }

    // índices entre anéis vizinhos (CCW visto de fora)
    for (int ri = 0; ri + 1 < R; ++ri)
        for (int si = 0; si < segments; ++si)
        {
            const int s2 = (si + 1) % segments;
            const u32 a = static_cast<u32>(ri * segments + si);
            const u32 b = static_cast<u32>(ri * segments + s2);
            const u32 c = static_cast<u32>((ri + 1) * segments + s2);
            const u32 d = static_cast<u32>((ri + 1) * segments + si);
            m.indices.push_back(a); m.indices.push_back(b);
            m.indices.push_back(c);
            m.indices.push_back(a); m.indices.push_back(c);
            m.indices.push_back(d);
        }
    return m;
}

GeneratedMesh MakeGrid(i32 halfExtent, f32 r, f32 g, f32 b)
{
    GeneratedMesh m;
    const f32 dim = static_cast<f32>(halfExtent);

    for (i32 i = -halfExtent; i <= halfExtent; ++i)
    {
        const f32 fi = static_cast<f32>(i);
        // linha paralela ao X (varia x, z fixo)
        m.vertices.push_back({-dim, 0.0f, fi, 0, 1, 0, r, g, b});
        m.vertices.push_back({ dim, 0.0f, fi, 0, 1, 0, r, g, b});
        // linha paralela ao Z (x fixo, varia z)
        m.vertices.push_back({fi, 0.0f, -dim, 0, 1, 0, r, g, b});
        m.vertices.push_back({fi, 0.0f,  dim, 0, 1, 0, r, g, b});
    }
    // índices implícitos por pares (usar draw de vértices com topology line list)
    return m;
}

GeneratedMesh MakeAxes(f32 length)
{
    GeneratedMesh m;
    const f32 L = length;
    // X (vermelho), Y (verde), Z (azul) — do bloco escuro para a cor viva
    m.vertices.push_back({0, 0, 0, 0, 1, 0, 0.45f, 0.08f, 0.10f});
    m.vertices.push_back({L, 0, 0, 0, 1, 0, 0.90f, 0.16f, 0.20f});
    m.vertices.push_back({0, 0, 0, 0, 1, 0, 0.08f, 0.45f, 0.10f});
    m.vertices.push_back({0, L, 0, 0, 1, 0, 0.16f, 0.90f, 0.20f});
    m.vertices.push_back({0, 0, 0, 0, 1, 0, 0.08f, 0.10f, 0.45f});
    m.vertices.push_back({0, 0, L, 0, 1, 0, 0.16f, 0.20f, 0.90f});
    return m;
}

} // namespace vygo::vr
