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

// T5/FASE1-P1.6: cápsula unitária — 2 hemisférios + cinta, eixo Y,
// normais suaves. Malha FECHADA: pólos de 1 vértice (as calotas antigas
// geravam um anel de raio ~0 => 20 vértices coincidentes + arestas
// degeneradas cnt=1 — "triângulos soltos") e TODOS os anéis ligados por
// bandas consecutivas. Winding: MESMA convenção do MakeCube (CCW visto
// de fora; regressões f1_winding_capsula_igual_cubo e
// f1_capsula_malha_fechada).
GeneratedMesh MakeCapsule(f32 r, f32 g, f32 b)
{
    GeneratedMesh m;
    const f32 radius = 0.25f;   // raio
    const f32 cylHalf = 0.25f;  // meia-altura da cinta (altura total 1)
    const int segments = 20;    // divisões em volta
    const int ringsPerCap = 5;  // anéis por hemisfério (polos à parte)

    auto pushV = [&](f32 x, f32 y, f32 z) -> u32
    {
        const f32 len = std::sqrt(x * x + y * y + z * z);
        const f32 inv = (len > 1e-6f) ? 1.0f / len : 0.0f;
        m.vertices.push_back({x, y, z, x * inv, y * inv, z * inv, r, g, b});
        return static_cast<u32>(m.vertices.size() - 1);
    };

    // perfil ÚNICO de anéis do topo para o fundo (exclui os polos):
    //  - topo: phi de 90/rings .. 90° (perto do polo -> equador)
    //  - fundo: phi de 90+90/rings .. <180° (equator -> perto do polo)
    struct Ring { f32 y; f32 rad; };
    std::vector<Ring> prof;
    for (int i = 1; i <= ringsPerCap; ++i)
    {
        const f32 phi = (static_cast<f32>(i) / ringsPerCap) * 1.5707963f;
        prof.push_back({cylHalf + std::cos(phi) * radius,
                        std::sin(phi) * radius});
    }
    for (int i = 1; i <= ringsPerCap; ++i)
    {
        // i=ringsPerCap daria phi=180° => raio 0 (anel degenerado no
        // polo — o mesmo bug corrigido no topo). Parar UM anel antes:
        // o leque do polo inferior fecha a calota.
        const f32 phi = 1.5707963f +
            (static_cast<f32>(i) / ringsPerCap) * 1.5707963f;
        if (std::sin(phi) < 1e-4f) break; // raio ~0: não gerar anel
        prof.push_back({-cylHalf + std::cos(phi) * radius,
                        std::sin(phi) * radius});
    }
    const int R = static_cast<int>(prof.size()); // 2*ringsPerCap

    // vértices: polo topo + anéis R[0..R-1] + polo fundo
    const u32 poleTop = pushV(0.0f, cylHalf + radius, 0.0f);
    std::vector<std::vector<u32>> ringIds(R, std::vector<u32>(segments));
    for (int ri = 0; ri < R; ++ri)
        for (int si = 0; si < segments; ++si)
        {
            const f32 a = (static_cast<f32>(si) / segments) * 6.2831853f;
            ringIds[ri][si] = pushV(std::cos(a) * prof[ri].rad, prof[ri].y,
                                     std::sin(a) * prof[ri].rad);
        }
    const u32 poleBot = pushV(0.0f, -cylHalf - radius, 0.0f);

    // ---- leque do polo superior (winding = convenção do cubo)
    for (int si = 0; si < segments; ++si)
    {
        const int s2 = (si + 1) % segments;
        m.indices.push_back(poleTop);
        m.indices.push_back(ringIds[0][s2]);
        m.indices.push_back(ringIds[0][si]);
    }
    // ---- bandas entre anéis consecutivos (topo -> fundo)
    for (int ri = 0; ri + 1 < R; ++ri)
        for (int si = 0; si < segments; ++si)
        {
            const int s2 = (si + 1) % segments;
            const u32 a = ringIds[ri][si];
            const u32 b = ringIds[ri][s2];
            const u32 c = ringIds[ri + 1][s2];
            const u32 d = ringIds[ri + 1][si];
            m.indices.push_back(a); m.indices.push_back(b);
            m.indices.push_back(c);
            m.indices.push_back(a); m.indices.push_back(c);
            m.indices.push_back(d);
        }
    // ---- leque do polo inferior (ordem INVERSA à do topo: visto de
    // -Y os anéis percorrem no sentido oposto — winding verificado)
    for (int si = 0; si < segments; ++si)
    {
        const int s2 = (si + 1) % segments;
        m.indices.push_back(poleBot);
        m.indices.push_back(ringIds[R - 1][si]);
        m.indices.push_back(ringIds[R - 1][s2]);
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
