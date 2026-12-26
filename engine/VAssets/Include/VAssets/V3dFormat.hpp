// VYGO Engine — VAssets/V3dFormat.hpp
// Formato V3D v1 (ADR-0012): manifesto textual (.v3d) + blobs binários
// separados (.v3db). O manifesto é JSON legível/editável; os dados de
// vértices/índices são binários compactos com header validado.
//
// <model>.v3d  — manifesto: layouts, bounds, submeshes, materiais, refs
// <model>.v3db — binário: [V3DB header u32 magic|version|flags|counts...]
//                seguido de blocos alinhados (pos/norm/uv/tan/idx).

#pragma once

#include "VAssets/MeshData.hpp"

#include <string>
#include <vector>

namespace vygo::va
{

/// Versão atual dos formatos.
inline constexpr u32 kV3dManifestVersion = 1;
inline constexpr u32 kV3dBinaryVersion = 1;

/// Erro com etapa (como SerializeError do editor).
struct V3dError
{
    bool ok = true;
    std::string message;
    [[nodiscard]] operator bool() const { return ok; }
    [[nodiscard]] static V3dError Fine() { return {}; }
    [[nodiscard]] static V3dError Fail(std::string m)
    {
        return {false, std::move(m)};
    }
};

namespace v3d
{

/// Grava o manifesto .v3d + binário .v3db ao lado (mesma stem).
/// Escrita atómica por ficheiro (tmp+rename).
[[nodiscard]] V3dError Save(const ImportedModel& model,
                            const std::string& manifestPath);

/// Carrega .v3d + .v3db (valida magic/versão/offsets/contagens).
[[nodiscard]] V3dError Load(const std::string& manifestPath,
                            ImportedModel* outModel);

/// Serializa só o manifesto para string (testes).
[[nodiscard]] V3dError ManifestToString(const ImportedModel& model,
                                        std::string* out);

/// Parse+valida só o manifesto (testes; sem binário).
[[nodiscard]] V3dError ManifestFromString(const std::string& content,
                                          std::vector<SubMeshData>* outSubmeshes,
                                          MeshData::Bounds* outBounds,
                                          std::vector<MaterialData>* outMaterials,
                                          std::string* outBinaryPath,
                                          u32* outVertexCount,
                                          u32* outIndexCount,
                                          u32* outChannelFlags,
                                          std::string* outName);

/// Flags de canais presentes no binário (manifesto campo "channels").
inline constexpr u32 kChannelNormals = 0x1;
inline constexpr u32 kChannelUV = 0x2;
inline constexpr u32 kChannelTangent = 0x4;

} // namespace v3d

} // namespace vygo::va
