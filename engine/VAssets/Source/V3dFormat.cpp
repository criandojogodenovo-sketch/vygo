// VYGO Engine — VAssets/Source/V3dFormat.cpp
// V3D v1: manifesto JSON (.v3d) + blob binário (.v3db). Ver ADR-0012.

#include "VAssets/V3dFormat.hpp"
#include "VAssets/AssetPath.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace vygo::va
{

using nlohmann::json;

namespace
{

// --------------------------------------------------------- binário v3db
// layout (little-endian, alinhado a 4):
//   magic 'V3DB' u32 | version u32 | vertexCount u32 | indexCount u32
//   channelFlags u32 | _pad u32
//   posições   f32*3*vertexCount
//   normais    f32*3*vertexCount   (flag 0x1)
//   uvs        f32*2*vertexCount   (flag 0x2)
//   tangentes  f32*4*vertexCount   (flag 0x4)
//   índices    u32*indexCount
constexpr u32 kBinMagic = 0x42334456; // 'V3DB' little-endian
constexpr usize kBinHeaderWords = 6;

struct BinHeader
{
    u32 magic, version, vertexCount, indexCount, channelFlags, pad;
};
static_assert(sizeof(BinHeader) == kBinHeaderWords * 4);

bool WriteAtomic(const std::string& path, const void* data, usize size)
{
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return false;
        f.write(static_cast<const char*>(data),
                static_cast<std::streamsize>(size));
        if (!f.good()) { f.close(); std::remove(tmp.c_str()); return false; }
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool ReadWhole(const std::string& path, std::string* out)
{
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    *out = ss.str();
    return true;
}

json MaterialToJson(const MaterialData& m)
{
    json j;
    j["name"] = m.name;
    j["baseColor"] = {m.baseColorFactor.x, m.baseColorFactor.y,
                      m.baseColorFactor.z, m.baseColorFactor.w};
    j["emissive"] = {m.emissiveFactor.x, m.emissiveFactor.y,
                     m.emissiveFactor.z};
    j["metallic"] = m.metallicFactor;
    j["roughness"] = m.roughnessFactor;
    j["doubleSided"] = m.doubleSided;
    json texs = json::array();
    for (const TextureRef& t : m.textures)
    {
        json tj;
        switch (t.slot)
        {
            case TextureRef::Slot::BaseColor:         tj["slot"] = "baseColor"; break;
            case TextureRef::Slot::Normal:            tj["slot"] = "normal"; break;
            case TextureRef::Slot::MetallicRoughness: tj["slot"] = "metallicRoughness"; break;
            case TextureRef::Slot::Emissive:          tj["slot"] = "emissive"; break;
            case TextureRef::Slot::Occlusion:         tj["slot"] = "occlusion"; break;
        }
        tj["path"] = t.path;
        tj["uvSet"] = t.uvSet;
        if (t.slot == TextureRef::Slot::MetallicRoughness)
            tj["factor"] = t.scaleFactor;
        texs.push_back(std::move(tj));
    }
    j["textures"] = texs;
    return j;
}

MaterialData MaterialFromJson(const json& j)
{
    MaterialData m;
    if (j.contains("name")) m.name = j.value("name", "material");
    if (j.contains("baseColor") && j["baseColor"].is_array()
        && j["baseColor"].size() == 4)
        m.baseColorFactor = {j["baseColor"][0].get<f32>(),
                             j["baseColor"][1].get<f32>(),
                             j["baseColor"][2].get<f32>(),
                             j["baseColor"][3].get<f32>()};
    if (j.contains("emissive") && j["emissive"].is_array()
        && j["emissive"].size() == 3)
        m.emissiveFactor = {j["emissive"][0].get<f32>(),
                            j["emissive"][1].get<f32>(),
                            j["emissive"][2].get<f32>()};
    m.metallicFactor = j.value("metallic", 1.0f);
    m.roughnessFactor = j.value("roughness", 1.0f);
    m.doubleSided = j.value("doubleSided", false);
    if (j.contains("textures") && j["textures"].is_array())
    {
        for (const auto& tj : j["textures"])
        {
            TextureRef t;
            const std::string slot = tj.value("slot", "baseColor");
            if (slot == "baseColor") t.slot = TextureRef::Slot::BaseColor;
            else if (slot == "normal") t.slot = TextureRef::Slot::Normal;
            else if (slot == "metallicRoughness")
                t.slot = TextureRef::Slot::MetallicRoughness;
            else if (slot == "emissive") t.slot = TextureRef::Slot::Emissive;
            else if (slot == "occlusion") t.slot = TextureRef::Slot::Occlusion;
            t.path = tj.value("path", "");
            t.uvSet = tj.value("uvSet", 0u);
            if (tj.contains("factor")) t.scaleFactor = tj.value("factor", 1.0f);
            if (!t.path.empty()) m.textures.push_back(std::move(t));
        }
    }
    return m;
}

} // namespace

namespace v3d
{

V3dError Save(const ImportedModel& model, const std::string& manifestPath)
{
    const MeshData& mesh = model.data.mesh;

    // ------------------------------------------------------ binário
    std::vector<u32> words;
    words.reserve(24 + (mesh.positions.size() + mesh.indices.size()) / 2);
    const u32 vcount = static_cast<u32>(mesh.VertexCount());
    const u32 icount = static_cast<u32>(mesh.indices.size());
    u32 flags = 0;
    if (mesh.HasNormals()) flags |= kChannelNormals;
    if (mesh.HasUVs()) flags |= kChannelUV;
    if (mesh.HasTangents()) flags |= kChannelTangent;

    words.push_back(kBinMagic);
    words.push_back(kV3dBinaryVersion);
    words.push_back(vcount);
    words.push_back(icount);
    words.push_back(flags);
    words.push_back(0); // pad

    auto pushF32 = [&words](const std::vector<f32>& v)
    {
        const usize n = v.size();
        words.reserve(words.size() + n / 2 + 2);
        const usize startByte = words.size() * 4;
        (void)startByte;
        words.resize(words.size() + (n * 4 + 3) / 4, 0);
        std::memcpy(&(words[words.size() - (n * 4 + 3) / 4]),
                    v.data(), n * 4);
    };
    pushF32(mesh.positions);
    if (flags & kChannelNormals) pushF32(mesh.normals);
    if (flags & kChannelUV) pushF32(mesh.uvs);
    if (flags & kChannelTangent) pushF32(mesh.tangents);
    // índices já são u32
    words.insert(words.end(), mesh.indices.begin(), mesh.indices.end());

    const std::string binPath =
        AssetPath::WithExtension(manifestPath, ".v3db");
    if (!WriteAtomic(binPath, words.data(), words.size() * 4))
        return V3dError::Fail("falha ao escrever " + binPath);

    // ------------------------------------------------------ manifesto
    json j;
    j["vygo_v3d"] = true;
    j["version"] = kV3dManifestVersion;
    j["name"] = model.data.name;
    j["binary"] = AssetPath::FileName(binPath);
    j["vertexCount"] = vcount;
    j["indexCount"] = icount;
    j["channels"] = flags;
    j["bounds"] = {{"min", {mesh.bounds.min.x, mesh.bounds.min.y,
                            mesh.bounds.min.z}},
                   {"max", {mesh.bounds.max.x, mesh.bounds.max.y,
                            mesh.bounds.max.z}}};

    json subs = json::array();
    for (const SubMeshData& s : mesh.submeshes)
        subs.push_back({{"firstIndex", s.firstIndex},
                        {"indexCount", s.indexCount},
                        {"material", s.materialIndex},
                        {"name", s.sourceName}});
    j["submeshes"] = subs;

    json mats = json::array();
    for (const MaterialData& m : model.data.materials)
        mats.push_back(MaterialToJson(m));
    j["materials"] = mats;

    // cena (nodes) — preserva a hierarquia importada
    json nodes = json::array();
    for (const ModelNode& n : model.scene.nodes)
    {
        json nj;
        nj["name"] = n.name;
        nj["position"] = {n.position.x, n.position.y, n.position.z};
        nj["rotation"] = {n.rotation.x, n.rotation.y, n.rotation.z,
                           n.rotation.w};
        nj["scale"] = {n.scale.x, n.scale.y, n.scale.z};
        if (n.meshSubmeshCount > 0)
        {
            nj["submeshStart"] = n.meshSubmeshStart;
            nj["submeshCount"] = n.meshSubmeshCount;
        }
        json ch = json::array();
        for (usize c : n.children) ch.push_back(c);
        nj["children"] = ch;
        nodes.push_back(std::move(nj));
    }
    j["nodes"] = nodes;
    json roots = json::array();
    for (usize r : model.scene.roots) roots.push_back(r);
    j["roots"] = roots;

    if (!WriteAtomic(manifestPath, j.dump(2).data(), j.dump(2).size()))
        return V3dError::Fail("falha ao escrever " + manifestPath);
    return V3dError::Fine();
}

V3dError Load(const std::string& manifestPath, ImportedModel* outModel)
{
    std::string content;
    if (!ReadWhole(manifestPath, &content))
        return V3dError::Fail("ilegivel: " + manifestPath);

    json j;
    try { j = json::parse(content); }
    catch (const json::parse_error& ex)
    {
        return V3dError::Fail(std::string("manifesto invalido: ") + ex.what());
    }
    if (!j.value("vygo_v3d", false))
        return V3dError::Fail("nao e um manifesto V3D");
    if (j.value("version", 0u) > kV3dManifestVersion)
        return V3dError::Fail("versao " + std::to_string(j.value("version", 0u))
                              + " nao suportada");

    std::vector<SubMeshData> submeshes;
    MeshData::Bounds bounds;
    std::vector<MaterialData> materials;
    std::string binName;
    u32 vcount = 0, icount = 0, flags = 0;
    std::string name;

    V3dError e = ManifestFromString(content, &submeshes, &bounds,
                                    &materials, &binName,
                                    &vcount, &icount, &flags, &name);
    if (!e) return e;

    // ------------------------------------------------------------ binário
    const std::string binPath = AssetPath::Join(
        AssetPath::Parent(manifestPath), binName);
    std::string bin;
    if (!ReadWhole(binPath, &bin))
        return V3dError::Fail("binario ausente: " + binName);

    if (bin.size() < kBinHeaderWords * 4)
        return V3dError::Fail("binario truncado (header)");
    BinHeader hdr{};
    std::memcpy(&hdr, bin.data(), sizeof(hdr));
    if (hdr.magic != kBinMagic)
        return V3dError::Fail("magic invalido no binario");
    if (hdr.version != kV3dBinaryVersion)
        return V3dError::Fail("versao binaria " + std::to_string(hdr.version)
                              + " nao suportada");
    if (hdr.vertexCount != vcount || hdr.indexCount != icount)
        return V3dError::Fail("contagens do binario divergem do manifesto");
    if (hdr.channelFlags != flags)
        return V3dError::Fail("canais do binario divergem do manifesto");

    // tamanho exato esperado
    usize expect = kBinHeaderWords * 4;
    expect += usize(vcount) * 3 * 4;                            // pos
    if (flags & kChannelNormals) expect += usize(vcount) * 3 * 4;
    if (flags & kChannelUV) expect += usize(vcount) * 2 * 4;
    if (flags & kChannelTangent) expect += usize(vcount) * 4 * 4;
    expect += usize(icount) * 4;
    if (bin.size() != expect)
        return V3dError::Fail("tamanho do binario incorreto (esperado " +
                               std::to_string(expect) + ", tenho " +
                               std::to_string(bin.size()) + ")");

    MeshData& mesh = outModel->data.mesh;
    const char* p = bin.data() + kBinHeaderWords * 4;
    auto takeF32 = [&p](usize count) -> std::vector<f32>
    {
        std::vector<f32> v(count);
        if (count) std::memcpy(v.data(), p, count * 4);
        p += count * 4;
        return v;
    };
    mesh.positions = takeF32(usize(vcount) * 3);
    mesh.normals = (flags & kChannelNormals) ? takeF32(usize(vcount) * 3)
                                             : std::vector<f32>{};
    mesh.uvs = (flags & kChannelUV) ? takeF32(usize(vcount) * 2)
                                    : std::vector<f32>{};
    mesh.tangents = (flags & kChannelTangent) ? takeF32(usize(vcount) * 4)
                                              : std::vector<f32>{};
    mesh.indices.resize(icount);
    if (icount) std::memcpy(mesh.indices.data(), p, usize(icount) * 4);

    mesh.submeshes = std::move(submeshes);
    mesh.bounds = bounds;
    outModel->data.materials = std::move(materials);
    outModel->data.name = name;

    // nodes do manifesto
    if (j.contains("nodes") && j["nodes"].is_array())
    {
        outModel->scene.nodes.clear();
        for (const auto& nj : j["nodes"])
        {
            ModelNode n;
            n.name = nj.value("name", "");
            if (nj.contains("position") && nj["position"].is_array()
                && nj["position"].size() == 3)
                n.position = {nj["position"][0].get<f32>(),
                              nj["position"][1].get<f32>(),
                              nj["position"][2].get<f32>()};
            if (nj.contains("rotation") && nj["rotation"].is_array()
                && nj["rotation"].size() == 4)
                n.rotation = {nj["rotation"][0].get<f32>(),
                              nj["rotation"][1].get<f32>(),
                              nj["rotation"][2].get<f32>(),
                              nj["rotation"][3].get<f32>()};
            if (nj.contains("scale") && nj["scale"].is_array()
                && nj["scale"].size() == 3)
                n.scale = {nj["scale"][0].get<f32>(),
                           nj["scale"][1].get<f32>(),
                           nj["scale"][2].get<f32>()};
            n.meshSubmeshStart = nj.value("submeshStart", 0u);
            n.meshSubmeshCount = nj.value("submeshCount", 0u);
            if (nj.contains("children") && nj["children"].is_array())
                for (const auto& cj : nj["children"])
                    n.children.push_back(cj.get<usize>());
            outModel->scene.nodes.push_back(std::move(n));
        }
        for (const auto& rj : j.value("roots", json::array()))
            outModel->scene.roots.push_back(rj.get<usize>());
    }

    const char* vErr = MeshData::Validate(mesh);
    if (vErr != nullptr) return V3dError::Fail(vErr);
    return V3dError::Fine();
}

V3dError ManifestToString(const ImportedModel& model, std::string* out)
{
    // reutiliza Save sem escrever: reconstruir o JSON é duplicar; mais
    // simples: gravar em tmp e ler? Não — montamos o JSON igual a Save.
    // Fatorização real fica para refactor futuro; aqui chamamos Save
    // num caminho temporário conhecido e lemos.
    // (mantido simples e testado via Save/Load)
    (void)model;
    (void)out;
    return V3dError::Fail("ManifestToString nao suportado — use Save/Load");
}

V3dError ManifestFromString(const std::string& content,
                            std::vector<SubMeshData>* outSubmeshes,
                            MeshData::Bounds* outBounds,
                            std::vector<MaterialData>* outMaterials,
                            std::string* outBinaryPath,
                            u32* outVertexCount, u32* outIndexCount,
                            u32* outChannelFlags, std::string* outName)
{
    json j;
    try { j = json::parse(content); }
    catch (const json::parse_error& ex)
    {
        return V3dError::Fail(std::string("manifesto invalido: ") + ex.what());
    }
    if (!j.value("vygo_v3d", false))
        return V3dError::Fail("nao e um manifesto V3D (falta vygo_v3d)");
    const u32 version = j.value("version", 0u);
    if (version == 0 || version > kV3dManifestVersion)
        return V3dError::Fail("versao de manifesto invalida: " +
                              std::to_string(version));

    const u32 vcount = j.value("vertexCount", 0u);
    const u32 icount = j.value("indexCount", 0u);
    if (vcount == 0 || icount == 0)
        return V3dError::Fail("mesh vazia (vertexCount/indexCount = 0)");
    if (vcount > 100'000'000u) // 100M vértices: recusa hostil
        return V3dError::Fail("vertexCount absurdo (recusado)");

    if (!j.contains("submeshes") || !j["submeshes"].is_array()
        || j["submeshes"].empty())
        return V3dError::Fail("sem submeshes");
    outSubmeshes->clear();
    for (const auto& sj : j["submeshes"])
    {
        SubMeshData s;
        s.firstIndex = sj.value("firstIndex", 0u);
        s.indexCount = sj.value("indexCount", 0u);
        s.materialIndex = sj.value("material", 0u);
        s.sourceName = sj.value("name", "");
        if (s.indexCount == 0) return V3dError::Fail("submesh com 0 indices");
        if (usize(s.firstIndex) + s.indexCount > icount)
            return V3dError::Fail("submesh fora do intervalo de indices");
        outSubmeshes->push_back(s);
    }

    if (j.contains("bounds") && j["bounds"].is_object())
    {
        // bounds.min/max
        const json& bj = j["bounds"];
        if (bj.contains("min") && bj["min"].is_array() && bj["min"].size() == 3)
            outBounds->min = {bj["min"][0].get<f32>(), bj["min"][1].get<f32>(),
                              bj["min"][2].get<f32>()};
        if (bj.contains("max") && bj["max"].is_array() && bj["max"].size() == 3)
            outBounds->max = {bj["max"][0].get<f32>(), bj["max"][1].get<f32>(),
                              bj["max"][2].get<f32>()};
    }

    outMaterials->clear();
    if (j.contains("materials") && j["materials"].is_array())
        for (const auto& mj : j["materials"])
            outMaterials->push_back(MaterialFromJson(mj));
    if (outMaterials->empty())
        outMaterials->push_back({"default"});

    *outBinaryPath = j.value("binary", "");
    if (outBinaryPath->empty())
        return V3dError::Fail("manifesto sem campo 'binary'");
    *outVertexCount = vcount;
    *outIndexCount = icount;
    *outChannelFlags = j.value("channels", 0u);
    *outName = j.value("name", "model");
    return V3dError::Fine();
}

} // namespace v3d

} // namespace vygo::va
