// VYGO Engine — VAssets/Source/MeshData.cpp (validação)

#include "VAssets/MeshData.hpp"

namespace vygo::va
{

const char* MeshData::Validate(const MeshData& m)
{
    const usize vcount = m.VertexCount();
    if (vcount == 0) return "mesh sem vertices";
    if (m.indices.size() % 3 != 0) return "indices nao sao triangulos";
    if (!m.submeshes.empty() && m.indices.empty())
        return "submeshes sem indices";

    if (!m.normals.empty() && m.normals.size() != vcount * 3)
        return "normais com tamanho diferente de posicoes";
    if (!m.uvs.empty() && m.uvs.size() != vcount * 2)
        return "uvs com tamanho diferente de posicoes";
    if (!m.tangents.empty() && m.tangents.size() != vcount * 4)
        return "tangentes com tamanho diferente de posicoes";

    for (u32 idx : m.indices)
        if (idx >= vcount) return "indice fora do intervalo de vertices";

    for (const SubMeshData& s : m.submeshes)
    {
        if (s.indexCount == 0) return "submesh com 0 indices";
        if (s.firstIndex + s.indexCount > m.indices.size())
            return "submesh fora do intervalo de indices";
        if (s.indexCount % 3 != 0) return "submesh com indices nao triangulares";
    }

    if (!m.bounds.IsValid()) return "bounds invalidos (min>max)";
    return nullptr;
}

} // namespace vygo::va
