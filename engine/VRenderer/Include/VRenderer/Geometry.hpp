// VYGO Engine — VRenderer/Geometry.hpp
// Geometria de referência gerada em código: cubo (com normais), grelha 3D
// e eixos XYZ. Vértices: pos(3) normal(3) cor(3) = 36 bytes.

#pragma once

#include "VCore/Fundamental.hpp"

#include <vector>

namespace vygo::vr
{

/// Layout do vértice padrão VYGO (ver shaders/basic.vert).
struct VertexPNC
{
    f32 x, y, z;    // posição
    f32 nx, ny, nz; // normal
    f32 r, g, b;    // cor

    VertexPNC(f32 px, f32 py, f32 pz, f32 nx_, f32 ny_, f32 nz_, f32 r_, f32 g_, f32 b_)
        : x(px), y(py), z(pz), nx(nx_), ny(ny_), nz(nz_), r(r_), g(g_), b(b_) {}
};

/// Mesh gerada em código (vertex + index buffers).
struct GeneratedMesh
{
    std::vector<VertexPNC> vertices;
    std::vector<u32>       indices;
};

/// Vértice do pipeline PBR (assets importados): pos+normal+uv. 32 bytes.
/// Cor por material (fatores/texturas) — não por vértice.
struct VertexPNU
{
    f32 x, y, z;    // posição
    f32 nx, ny, nz; // normal
    f32 u, v;       // uv (set 0)

    VertexPNU() = default;
    VertexPNU(f32 px, f32 py, f32 pz, f32 nx_, f32 ny_, f32 nz_, f32 u_, f32 v_)
        : x(px), y(py), z(pz), nx(nx_), ny(ny_), nz(nz_), u(u_), v(v_) {}
};
static_assert(sizeof(VertexPNU) == 32);

/// Mesh PBR gerada/importada (arrays prontos para upload).
struct MeshPNU
{
    std::vector<VertexPNU> vertices;
    std::vector<u32>       indices;
};

/// Vértice PBR com tangente (5A.3): pos+normal+uv+tangent. 48 bytes.
/// w da tangente = sinal do bitangent (padrão GLTF/MikkTSpace).
struct VertexPNUT
{
    f32 x, y, z;
    f32 nx, ny, nz;
    f32 u, v;
    f32 tx, ty, tz, tw;

    VertexPNUT() = default;
    VertexPNUT(f32 px, f32 py, f32 pz, f32 nx_, f32 ny_, f32 nz_,
               f32 u_, f32 v_, f32 txx, f32 tyy, f32 tzz, f32 tw_)
        : x(px), y(py), z(pz), nx(nx_), ny(ny_), nz(nz_), u(u_), v(v_),
          tx(txx), ty(tyy), tz(tzz), tw(tw_) {}
};
static_assert(sizeof(VertexPNUT) == 48);

/// Mesh PBR com tangentes (upload preferido quando o modelo as tem).
struct MeshPNUT
{
    std::vector<VertexPNUT> vertices;
    std::vector<u32>       indices;
};

/// Cubo unitário centrado na origem (lado 1), com normais e cor base.
[[nodiscard]] GeneratedMesh MakeCube(f32 r = 0.85f, f32 g = 0.20f, f32 f32b = 0.24f);

// ---------------------------- ETAPA 3: primitivas PBR (normais + UV) ------
// Malhas unitárias (cabem num cubo de lado 1) no formato MeshPNU — o
// pipeline PBR desenha-as com a iluminação dinâmica da cena (dir/
// point/spot; auditoria ETAPA 3: os 3 tipos já existiam no shader).
// UVs coerentes por superfície para texturas futuras.

/// Esfera unitária (raio 0.5), eixo Y, UV esféricas (seam em u=0/1).
[[nodiscard]] MeshPNU MakeSpherePNU(int segments = 32, int rings = 16);

/// Plano unitário no XZ (1x1, normal +Y, UV 0..1).
[[nodiscard]] MeshPNU MakePlanePNU();

/// Cilindro unitário (raio 0.5, altura 1, eixo Y) com tampas.
[[nodiscard]] MeshPNU MakeCylinderPNU(int segments = 32);

/// Cone unitário (raio da base 0.5, altura 1, eixo Y, ápice em +Y).
[[nodiscard]] MeshPNU MakeConePNU(int segments = 32);

/// Torus unitário (raio do tubo 0.15, raio do anel 0.35, eixo Y).
[[nodiscard]] MeshPNU MakeTorusPNU(int segments = 32, int rings = 16);

/// Cápsula PBR (raio 0.25, cinta 0.5 — mesma proporção da MakeCapsule).
[[nodiscard]] MeshPNU MakeCapsulePNU(int segments = 20, int ringsPerCap = 6);

/// Cubo PBR (lado 1) — 6 faces com UV 0..1 por face.
[[nodiscard]] MeshPNU MakeCubePNU();

/// T5: cápsula unitária (raio 0.25, cilindro 0.5 => altura total 1),
/// eixo Y, normais suaves por vértice (hemisférios + cinta). Usada no
/// "+ Objeto" do editor; picking via AABB real (±0.25 xz, ±0.5 y).
[[nodiscard]] GeneratedMesh MakeCapsule(f32 r = 0.85f, f32 g = 0.20f,
                                        f32 b = 0.24f);

/// Grelha 3D no plano XZ (linhas), halfExtent em células, espaçamento 1.
/// Linhas principais (eixos) com cor própria; secundárias esbatidas.
[[nodiscard]] GeneratedMesh MakeGrid(i32 halfExtent = 10,
                                     f32 r = 0.28f, f32 g = 0.28f, f32 b = 0.32f);

/// BLOCO 9: grelha "infinita" — construída CADA FRAME centrada na câmara
/// (cx,cz = alvo com snap a 1 unidade). Linhas de 1 em 1; principais a
/// cada 10 (mais vivas); desvanecimento para a COR DE FUNDO do editor
/// nas bordas (o pipeline de linhas não tem blending) — parece infinita
/// sem linhas a "terminar". radius: half-extent em unidades.
[[nodiscard]] GeneratedMesh MakeGridInfinite(f32 cx, f32 cz, f32 radius,
                                             f32 r = 0.28f, f32 g = 0.28f,
                                             f32 b = 0.32f);

/// Eixos XYZ: X vermelho, Y verde, Z azul (comprimento configurável).
[[nodiscard]] GeneratedMesh MakeAxes(f32 length = 1.0f);

/// DescribeBinding do vertex input (usado pelo pipeline).
/// (função auxiliar para montar VkVertexInputBindingDescription)
struct VertexInputDesc
{
    u32  binding = 0;
    u32  stride = sizeof(VertexPNC);
    u32  attribCount = 3;
};

} // namespace vygo::vr
