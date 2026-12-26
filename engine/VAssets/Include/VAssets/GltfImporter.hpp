// VYGO Engine — VAssets/GltfImporter.hpp
// Importação GLTF 2.0/GLB (cgltf) → ImportedModel.
// Seguro contra ficheiros malformados: toda a leitura validada, erros
// descritivos com etapa e causa.

#pragma once

#include "VAssets/MeshData.hpp"

#include <memory>
#include <string>

namespace vygo::va
{

/// Importa um GLTF/GLB de memória. Devolve nullptr + outError em falha.
/// debugName entra nas mensagens de erro (ficheiro de origem).
[[nodiscard]] std::shared_ptr<ImportedModel> ImportGltf(
    const char* data, usize size, const std::string& debugName,
    std::string* outError);

/// Utilidades expostas para testes.
namespace gltf_detail
{
/// Descodifica um accessor cgltf para floats (VEC2/VEC3/VEC4) ou
/// escalares. ComponentTypeValid implícito na cgltf.
[[nodiscard]] bool DecodeFloatAccessor(const void* cgltfAccessor,
                                        std::vector<f32>& out);
}

} // namespace vygo::va
