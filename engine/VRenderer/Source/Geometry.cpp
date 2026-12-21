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
