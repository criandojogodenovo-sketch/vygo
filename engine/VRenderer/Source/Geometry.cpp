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

// ============================================== ETAPA 3: primitivas PBR
// Malhas unitárias MeshPNU (pos+normal+uv) para o menu "+ Objeto".
// Convenções: cabem num cubo de lado 1 (picking/foco com AABB real
// ±0.5); winding CCW visto de fora (mesma convenção do MakeCube —
// ver regressões de winding da cápsula em test_fase1).

MeshPNU MakeSpherePNU(int segments, int rings)
{
    MeshPNU m;
    const f32 radius = 0.5f;
    // polos ÚNICOS (anéis degenerados no polo criavam triângulos
    // degenerados e quebravam o fechamento da malha) + anéis 1..rings-1
    const u32 poleTop = static_cast<u32>(m.vertices.size());
    m.vertices.push_back({0, radius, 0, 0, 1, 0, 0.5f, 0});
    std::vector<std::vector<u32>> ringIds(static_cast<usize>(rings - 1),
                                          std::vector<u32>(segments + 1));
    for (int ri = 1; ri < rings; ++ri)
    {
        const f32 v = static_cast<f32>(ri) / rings;
        const f32 theta = v * 3.14159265f;
        const f32 y = std::cos(theta);
        const f32 ringR = std::sin(theta);
        for (int si = 0; si <= segments; ++si)
        {
            const f32 u = static_cast<f32>(si) / segments;
            const f32 phi = u * 6.28318531f;
            const f32 nx = std::cos(phi) * ringR;
            const f32 nz = std::sin(phi) * ringR;
            ringIds[ri - 1][si] = static_cast<u32>(m.vertices.size());
            m.vertices.push_back({nx * radius, y * radius, nz * radius,
                                  nx, y, nz, u, v});
        }
    }
    const u32 poleBot = static_cast<u32>(m.vertices.size());
    m.vertices.push_back({0, -radius, 0, 0, -1, 0, 0.5f, 1});

    // leque do polo superior (CCW visto de fora)
    for (int si = 0; si < segments; ++si)
        m.indices.insert(m.indices.end(),
                         {poleTop, ringIds[0][si + 1], ringIds[0][si]});
    // bandas entre anéis
    for (int ri = 0; ri + 1 < rings - 1; ++ri)
        for (int si = 0; si < segments; ++si)
        {
            const u32 a = ringIds[ri][si];
            const u32 b = ringIds[ri][si + 1];
            const u32 c = ringIds[ri + 1][si + 1];
            const u32 d = ringIds[ri + 1][si];
            m.indices.insert(m.indices.end(), {a, b, c, a, c, d});
        }
    // leque do polo inferior
    for (int si = 0; si < segments; ++si)
        m.indices.insert(m.indices.end(),
                         {poleBot, ringIds[rings - 2][si],
                          ringIds[rings - 2][si + 1]});
    return m;
}

MeshPNU MakePlanePNU()
{
    MeshPNU m;
    const f32 h = 0.5f;
    // 4 cantos, normal +Y, UV 0..1. Winding CCW visto de +Y.
    m.vertices = {
        {-h, 0,  h, 0, 1, 0, 0, 0},
        { h, 0,  h, 0, 1, 0, 1, 0},
        { h, 0, -h, 0, 1, 0, 1, 1},
        {-h, 0, -h, 0, 1, 0, 0, 1},
    };
    m.indices = {0, 1, 2, 0, 2, 3};
    return m;
}

MeshPNU MakeCylinderPNU(int segments)
{
    MeshPNU m;
    const f32 radius = 0.5f;
    const f32 halfH = 0.5f;

    // lateral: anéis topo/base (seam UV em u=0/1)
    for (int ring = 0; ring < 2; ++ring)
    {
        const f32 y = (ring == 0) ? halfH : -halfH;
        for (int si = 0; si <= segments; ++si)
        {
            const f32 u = static_cast<f32>(si) / segments;
            const f32 phi = u * 6.28318531f;
            const f32 nx = std::cos(phi);
            const f32 nz = std::sin(phi);
            // v do seam: 0 (topo) / 1 (base) — cast explícito (CI MSVC/NDK
            // tratam narrowing int→f32 em initializer-list como erro)
            const f32 v = static_cast<f32>(ring);
            m.vertices.push_back({nx * radius, y, nz * radius,
                                  nx, 0, nz, u, v});
        }
    }
    for (int si = 0; si < segments; ++si)
    {
        // mesmo padrão da cápsula/esfera: (topSi, topSi+1, botSi+1),
        // (topSi, botSi+1, botSi) — CCW visto de fora (regressões T5)
        const u32 a = static_cast<u32>(si);            // topo si
        const u32 b = a + 1;                            // topo si+1
        const u32 c = static_cast<u32>(segments + 1) + a + 1; // fundo si+1
        const u32 d = c - 1;                            // fundo si
        m.indices.insert(m.indices.end(), {a, b, c, a, c, d});
    }

    // tampas: leque com normal ±Y (UV planar do círculo; a tampa de
    // baixo espelha v para se manter em [0,1])
    const auto addCap = [&](f32 y, f32 ny)
    {
        const u32 center = static_cast<u32>(m.vertices.size());
        m.vertices.push_back({0, y, 0, 0, ny, 0, 0.5f, 0.5f});
        for (int si = 0; si <= segments; ++si)
        {
            const f32 u = static_cast<f32>(si) / segments;
            const f32 phi = u * 6.28318531f;
            const f32 nx = std::cos(phi);
            const f32 nz = std::sin(phi);
            const f32 v = (ny > 0.0f) ? (nz * 0.5f + 0.5f)
                                      : (1.0f - (nz * 0.5f + 0.5f));
            m.vertices.push_back({nx * radius, y, nz * radius,
                                  0, ny, 0, nx * 0.5f + 0.5f, v});
        }
        for (int si = 0; si < segments; ++si)
        {
            const u32 a = center + 1 + static_cast<u32>(si);
            const u32 b = center + 1 + static_cast<u32>(si) + 1;
            if (ny > 0) m.indices.insert(m.indices.end(), {center, b, a});
            else        m.indices.insert(m.indices.end(), {center, a, b});
        }
    };
    addCap(halfH, 1.0f);    // topo
    addCap(-halfH, -1.0f);  // base
    return m;
}

MeshPNU MakeConePNU(int segments)
{
    MeshPNU m;
    const f32 radius = 0.5f;
    const f32 halfH = 0.5f;

    // lateral: ápice + anel da base. Normal da superfície lateral do
    // cone: inclinação slant = radius/altura => normal (cos, r/h, sin)
    // normalizada por componente do gerador.
    const f32 slope = radius / (2.0f * halfH);
    const f32 invLen = 1.0f / std::sqrt(1.0f + slope * slope);
    {
        const u32 apex = static_cast<u32>(m.vertices.size());
        // normal do ápice: cone simétrico => +Y (unitária)
        m.vertices.push_back({0, halfH, 0, 0, 1, 0, 0.5f, 1.0f});
        for (int si = 0; si <= segments; ++si)
        {
            const f32 u = static_cast<f32>(si) / segments;
            const f32 phi = u * 6.28318531f;
            const f32 nx = std::cos(phi) * invLen;
            const f32 nz = std::sin(phi) * invLen;
            m.vertices.push_back({std::cos(phi) * radius, -halfH,
                                  std::sin(phi) * radius,
                                  nx, slope * invLen, nz, u, 0});
        }
        for (int si = 0; si < segments; ++si)
        {
            const u32 a = apex + 1 + static_cast<u32>(si);
            const u32 b = apex + 1 + static_cast<u32>(si) + 1;
            // CCW visto de fora (volume assinado positivo; testado)
            m.indices.insert(m.indices.end(), {apex, b, a});
        }
    }

    // base: leque com normal -Y (visível de baixo; arestas casam com a
    // lateral: lateral tem b->a, base tem a->b)
    {
        const u32 center = static_cast<u32>(m.vertices.size());
        m.vertices.push_back({0, -halfH, 0, 0, -1, 0, 0.5f, 0.5f});
        for (int si = 0; si <= segments; ++si)
        {
            const f32 u = static_cast<f32>(si) / segments;
            const f32 phi = u * 6.28318531f;
            m.vertices.push_back({std::cos(phi) * radius, -halfH,
                                  std::sin(phi) * radius, 0, -1, 0,
                                  std::cos(phi) * 0.5f + 0.5f,
                                  std::sin(phi) * 0.5f + 0.5f});
        }
        for (int si = 0; si < segments; ++si)
        {
            const u32 a = center + 1 + static_cast<u32>(si);
            const u32 b = center + 1 + static_cast<u32>(si) + 1;
            m.indices.insert(m.indices.end(), {center, a, b});
        }
    }
    return m;
}

MeshPNU MakeTorusPNU(int segments, int rings)
{
    MeshPNU m;
    const f32 ringR = 0.35f;  // raio do anel (centro do tubo)
    const f32 tubeR = 0.15f;  // raio do tubo

    // grelha (rings+1) x (segments+1): UV fechado em ambos os eixos
    for (int ri = 0; ri <= rings; ++ri)
    {
        const f32 u = static_cast<f32>(ri) / rings;
        const f32 theta = u * 6.28318531f; // em torno do eixo Y
        const f32 cx = std::cos(theta) * ringR;
        const f32 cz = std::sin(theta) * ringR;
        for (int si = 0; si <= segments; ++si)
        {
            const f32 v = static_cast<f32>(si) / segments;
            const f32 phi = v * 6.28318531f; // em torno do tubo
            const f32 nx = std::cos(theta) * std::cos(phi);
            const f32 ny = std::sin(phi);
            const f32 nz = std::sin(theta) * std::cos(phi);
            m.vertices.push_back({cx + nx * tubeR, ny * tubeR,
                                  cz + nz * tubeR, nx, ny, nz, u, v});
        }
    }
    for (int ri = 0; ri < rings; ++ri)
        for (int si = 0; si < segments; ++si)
        {
            const u32 a = static_cast<u32>(ri * (segments + 1) + si);
            const u32 b = a + 1;
            const u32 c = a + static_cast<u32>(segments + 1) + 1;
            const u32 d = c - 1;
            // mesmo padrão CCW das bandas da esfera/cápsula (volume +)
            m.indices.insert(m.indices.end(), {a, b, c, a, c, d});
        }
    return m;
}

MeshPNU MakeCapsulePNU(int segments, int ringsPerCap)
{
    // Mesma topologia da MakeCapsule (T5) mas em MeshPNU: polos de 1
    // vértice, anéis com seam UV, bandas consecutivas, winding CCW.
    MeshPNU m;
    const f32 radius = 0.25f;
    const f32 cylHalf = 0.25f;

    auto pushV = [&](f32 x, f32 y, f32 z, f32 u, f32 v) -> u32
    {
        // NORMAL EXPLÍCITA: o anel pertence a um hemisfério centrado em
        // (0, ±cylHalf, 0) — a posição normalizada NÃO é a normal (o
        // centro da cápsula não é o centro da esfera).
        vc::math::Vec3 n{0, (y >= 0.0f) ? 1.0f : -1.0f, 0};
        const f32 dy = y - ((y >= 0.0f) ? cylHalf : -cylHalf);
        const vc::math::Vec3 rel{x, dy, z};
        if (rel.LengthSq() > 1e-10f) n = rel.Normalized();
        m.vertices.push_back({x, y, z, n.x, n.y, n.z, u, v});
        return static_cast<u32>(m.vertices.size() - 1);
    };

    // perfil de anéis (exclui polos) — igual à MakeCapsule
    struct Ring { f32 y; f32 rad; f32 v; };
    std::vector<Ring> prof;
    for (int i = 1; i <= ringsPerCap; ++i)
    {
        const f32 phi = (static_cast<f32>(i) / ringsPerCap) * 1.5707963f;
        prof.push_back({cylHalf + std::cos(phi) * radius,
                        std::sin(phi) * radius,
                        0.25f * (1.0f - std::sin(phi))}); // v: polo=0
    }
    for (int i = 1; i <= ringsPerCap; ++i)
    {
        const f32 phi = 1.5707963f +
            (static_cast<f32>(i) / ringsPerCap) * 1.5707963f;
        if (std::sin(phi) < 1e-4f) break; // anel degenerado no polo
        prof.push_back({-cylHalf + std::cos(phi) * radius,
                        std::sin(phi) * radius,
                        0.75f + 0.25f * std::sin(phi)});
    }
    const int R = static_cast<int>(prof.size());

    const u32 poleTop = pushV(0, cylHalf + radius, 0, 0.5f, 0.0f);
    std::vector<std::vector<u32>> ringIds(R, std::vector<u32>(segments + 1));
    for (int ri = 0; ri < R; ++ri)
        for (int si = 0; si <= segments; ++si)
        {
            const f32 u = static_cast<f32>(si) / segments;
            const f32 a = u * 6.28318531f;
            ringIds[ri][si] = pushV(std::cos(a) * prof[ri].rad,
                                     prof[ri].y, std::sin(a) * prof[ri].rad,
                                     u, prof[ri].v);
        }
    const u32 poleBot = pushV(0, -cylHalf - radius, 0, 0.5f, 1.0f);

    // leque do polo superior
    for (int si = 0; si < segments; ++si)
        m.indices.insert(m.indices.end(),
                         {poleTop, ringIds[0][si + 1], ringIds[0][si]});
    // bandas
    for (int ri = 0; ri + 1 < R; ++ri)
        for (int si = 0; si < segments; ++si)
        {
            const u32 a = ringIds[ri][si];
            const u32 b = ringIds[ri][si + 1];
            const u32 c = ringIds[ri + 1][si + 1];
            const u32 d = ringIds[ri + 1][si];
            m.indices.insert(m.indices.end(), {a, b, c, a, c, d});
        }
    // leque do polo inferior (ordem inversa)
    for (int si = 0; si < segments; ++si)
        m.indices.insert(m.indices.end(),
                         {poleBot, ringIds[R - 1][si], ringIds[R - 1][si + 1]});
    return m;
}

MeshPNU MakeCubePNU()
{
    MeshPNU m;
    const f32 h = 0.5f;
    // 6 faces (mesma ordem do MakeCube), UV 0..1 por face
    struct Face { vc::math::Vec3 v[4]; vc::math::Vec3 n; };
    const Face faces[6] = {
        {{{-h,-h, h}, { h,-h, h}, { h, h, h}, {-h, h, h}}, {0,0,1}},
        {{{ h,-h,-h}, {-h,-h,-h}, {-h, h,-h}, { h, h,-h}}, {0,0,-1}},
        {{{-h, h, h}, { h, h, h}, { h, h,-h}, {-h, h,-h}}, {0,1,0}},
        {{{-h,-h,-h}, { h,-h,-h}, { h,-h, h}, {-h,-h, h}}, {0,-1,0}},
        {{{ h,-h, h}, { h,-h,-h}, { h, h,-h}, { h, h, h}}, {1,0,0}},
        {{{-h,-h,-h}, {-h,-h, h}, {-h, h, h}, {-h, h,-h}}, {-1,0,0}},
    };
    const f32 uv[4][2] = {{0,0}, {1,0}, {1,1}, {0,1}};
    for (const Face& f : faces)
    {
        const u32 base = static_cast<u32>(m.vertices.size());
        for (int i = 0; i < 4; ++i)
            m.vertices.push_back({f.v[i].x, f.v[i].y, f.v[i].z,
                                  f.n.x, f.n.y, f.n.z, uv[i][0], uv[i][1]});
        m.indices.insert(m.indices.end(),
                         {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    return m;
}

GeneratedMesh MakeGrid(i32 halfExtent, f32 r, f32 g, f32 b){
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

GeneratedMesh MakeGridInfinite(f32 cx, f32 cz, f32 radius, f32 r, f32 g,
                               f32 b)
{
    // B9: snap do centro a células de 1 unidade (a grelha nunca
    // "escorrega" sob a câmara) + fade da cor de linha até à cor de
    // fundo do editor (#12131D ~ 0.071/0.075/0.086 — ver clears do
    // RenderSystem). O fade usa a distância MÉDIA das duas pontas ao
    // centro: as linhas desvanecem ao longe em ambos os eixos.
    GeneratedMesh m;
    const i32 c0 = static_cast<i32>(std::floor(cx));
    const i32 c1 = static_cast<i32>(std::floor(cz));
    const i32 half = std::max<i32>(4, static_cast<i32>(radius));
    constexpr f32 kBg[3] = {0.071f, 0.075f, 0.086f};

    const auto fade = [&](f32 d)
    {
        const f32 t = std::min(1.0f, std::abs(d) / static_cast<f32>(half));
        return (1.0f - t) * (1.0f - t); // quadrático: sem corte visível
    };
    const auto line = [&](f32 x0, f32 z0, f32 x1, f32 z1, bool major)
    {
        const f32 f = 0.5f * (fade(z0 - static_cast<f32>(c1)) +
                              fade(z1 - static_cast<f32>(c1)));
        const f32 w = major ? 1.55f : 0.85f; // principais mais vivas
        const f32 cr = kBg[0] + (r * w - kBg[0]) * f;
        const f32 cg = kBg[1] + (g * w - kBg[1]) * f;
        const f32 cb = kBg[2] + (b * w - kBg[2]) * f;
        m.vertices.push_back({x0, 0.0f, z0, 0, 1, 0, cr, cg, cb});
        m.vertices.push_back({x1, 0.0f, z1, 0, 1, 0, cr, cg, cb});
    };
    // linhas paralelas a Z (x fixo): fade pela distância do x ao centro
    for (i32 i = -half; i <= half; ++i)
    {
        const f32 x = static_cast<f32>(c0 + i);
        const f32 f = fade(static_cast<f32>(i));
        if (f <= 0.02f) continue;
        const f32 w = ((c0 + i) % 10 == 0) ? 1.55f : 0.85f;
        const f32 cr = kBg[0] + (r * w - kBg[0]) * f;
        const f32 cg = kBg[1] + (g * w - kBg[1]) * f;
        const f32 cb = kBg[2] + (b * w - kBg[2]) * f;
        m.vertices.push_back({x, 0.0f, static_cast<f32>(c1 - half), 0, 1, 0,
                              cr, cg, cb});
        m.vertices.push_back({x, 0.0f, static_cast<f32>(c1 + half), 0, 1, 0,
                              cr, cg, cb});
    }
    // linhas paralelas a X (z fixo): fade pela distância do z ao centro
    for (i32 j = -half; j <= half; ++j)
    {
        const f32 z = static_cast<f32>(c1 + j);
        const f32 f = fade(static_cast<f32>(j));
        if (f <= 0.02f) continue;
        const f32 w = ((c1 + j) % 10 == 0) ? 1.55f : 0.85f;
        const f32 cr = kBg[0] + (r * w - kBg[0]) * f;
        const f32 cg = kBg[1] + (g * w - kBg[1]) * f;
        const f32 cb = kBg[2] + (b * w - kBg[2]) * f;
        m.vertices.push_back({static_cast<f32>(c0 - half), 0.0f, z, 0, 1, 0,
                              cr, cg, cb});
        m.vertices.push_back({static_cast<f32>(c0 + half), 0.0f, z, 0, 1, 0,
                              cr, cg, cb});
    }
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
