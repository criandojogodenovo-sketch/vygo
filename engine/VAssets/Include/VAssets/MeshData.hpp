// VYGO Engine — VAssets/MeshData.hpp
// Recurso de mesh do pipeline de assets (fonte: V3D na disk → RAM).
// Layout flexível: posições obrigatórias; normais/UV/tangentes opcionais
// (mas exigidos por submesh conforme o material). Submeshes referenciam
// materiais por índice no manifesto do modelo.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"

#include <string>
#include <vector>

namespace vygo::va
{

/// Uma primitiva/malha dentro do modelo (um GLTF mesh → 1..N submeshes;
/// cada submesh tem o seu material).
struct SubMeshData
{
    u32 firstIndex = 0;
    u32 indexCount = 0;
    u32 materialIndex = 0; // índice em ModelData::materials
    /// Nome opcional do node de origem (debug/inspector).
    std::string sourceName;
};

/// Modelo completo em RAM (várias submeshes, um conjunto de vértices).
/// Layouts de canal em arrays paralelas (SoA) — carregamento direto de
/// blobs binários sem re-pack (streaming friendly).
struct MeshData
{
    std::vector<f32> positions;    // 3/vértice (obrigatório)
    std::vector<f32> normals;      // 3/vértice (opcional)
    std::vector<f32> uvs;          // 2/vértice (opcional)
    std::vector<f32> tangents;     // 4/vértice (opcional; w sinal)
    std::vector<u32> indices;      // triângulos

    std::vector<SubMeshData> submeshes;

    /// Bounds em espaço local do modelo.
    struct Bounds
    {
        vc::math::Vec3 min{0, 0, 0};
        vc::math::Vec3 max{0, 0, 0};
        [[nodiscard]] bool IsValid() const { return max.x >= min.x; }
    } bounds;

    [[nodiscard]] usize VertexCount() const
    {
        return positions.size() / 3;
    }
    [[nodiscard]] bool HasNormals() const { return !normals.empty(); }
    [[nodiscard]] bool HasUVs() const { return !uvs.empty(); }
    [[nodiscard]] bool HasTangents() const { return !tangents.empty(); }

    /// Validação de consistência (chamada após load/import).
    /// Retorna nullptr ou descrição do problema.
    [[nodiscard]] static const char* Validate(const MeshData& m);
};

/// Textura associada a um material (referência por nome de ficheiro no
/// projeto — nunca caminho absoluto).
struct TextureRef
{
    std::string path;   // ex.: "Assets/Textures/alguma.png"
    /// Canal do GLTF (baseColor/normal/metallicRoughness/emissive/occlusion)
    enum class Slot : u8 { BaseColor, Normal, MetallicRoughness, Emissive, Occlusion } slot{};
    u32 uvSet = 0;
    /// Fatores do GLTF aplicados quando o slot não tem textura.
    f32 scaleFactor = 1.0f; // metallic/roughness usam isto como valor
};

/// Material PBR simplificado (metallic-roughness workflow).
struct MaterialData
{
    std::string name;
    // fatores (usados quando a respetiva textura está ausente)
    vc::math::Vec4 baseColorFactor{1, 1, 1, 1};
    vc::math::Vec3 emissiveFactor{0, 0, 0};
    f32 metallicFactor = 1.0f;
    f32 roughnessFactor = 1.0f;
    bool doubleSided = false;

    std::vector<TextureRef> textures; // 0..N por slot
};

/// Modelo importado completo: mesh + materiais.
struct ModelData
{
    MeshData mesh;
    std::vector<MaterialData> materials;
    std::string name; // ex.: "robo"
};

/// Um node do modelo importado (hierarquia preservada).
struct ModelNode
{
    std::string name;
    usize meshSubmeshStart = 0; // primeira submesh (no ModelData::mesh)
    usize meshSubmeshCount = 0; // 0 = node sem render
    vc::math::Vec3 position{0, 0, 0};
    vc::math::Quat rotation{};
    vc::math::Vec3 scale{1, 1, 1};
    std::vector<usize> children; // índices em ModelScene::nodes
};

/// Cena do modelo: nodes em pré-ordem (pais antes dos filhos).
struct ModelScene
{
    std::vector<ModelNode> nodes;
    std::vector<usize> roots;
};

/// Resultado completo de uma importação (modelo + cena).
struct ImportedModel
{
    ModelData data;
    ModelScene scene;
};

} // namespace vygo::va
