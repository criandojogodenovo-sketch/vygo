// VYGO Engine — VAssets/Source/AssetManager.cpp

#include "VAssets/AssetManager.hpp"
#include "VAssets/AssetPath.hpp"
#include "VAssets/GltfImporter.hpp"

#include <VDiagnostics/Diagnostics.hpp>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PSD
#include <stb/stb_image.h>

#include <sys/stat.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace vygo::va
{

using vd::Severity;

namespace
{

u64 MtimeOf(const std::string& abs)
{
    struct stat st{};
    if (::stat(abs.c_str(), &st) != 0) return 0;
    return static_cast<u64>(st.st_mtime);
}

bool ReadBinary(const std::string& abs, std::string* out)
{
    std::ifstream f(abs, std::ios::binary);
    if (!f.is_open()) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    *out = ss.str();
    return true;
}

} // namespace

AssetManager::~AssetManager()
{
    ReleaseAll();
}

void AssetManager::BindProject(const std::string& projectRoot,
                               vd::DiagnosticsHub* diag)
{
    m_root = AssetPath::Normalize(projectRoot);
    m_diag = diag;
}

std::string AssetManager::Resolve(const std::string& relPath) const
{
    if (m_root.empty()) return AssetPath::Normalize(relPath);
    return AssetPath::Join(m_root, relPath);
}

u32 AssetManager::AllocEntry(const std::string& path)
{
    m_entries.push_back({});
    AssetEntry& e = m_entries.back();
    e.path = path;
    m_byPath[path] = static_cast<u32>(m_entries.size());
    return static_cast<u32>(m_entries.size() - 1); // índice
}

bool AssetManager::NeedsReimport(const AssetEntry& e) const
{
    if (e.sourcePath.empty()) return false;
    const u64 now = MtimeOf(Resolve(e.sourcePath));
    if (now == 0) return false; // fonte sumiu: manter cache
    return now != e.sourceMtime;
}

// --------------------------------------------------------------- import

AssetResult AssetManager::ImportModel(const std::string& sourcePath)
{
    const std::string rel = AssetPath::Normalize(sourcePath);
    const std::string abs = Resolve(rel);
    const std::string ext = AssetPath::Extension(rel);
    if (ext != ".gltf" && ext != ".glb")
        return AssetResult::Fail(
            "so .gltf/.glb sao importaveis (recebido '" + ext + "')");
    if (abs.empty() || MtimeOf(abs) == 0)
        return AssetResult::Fail("ficheiro nao existe: " + rel);

    // destino: Assets/Models/Imported/<stem>.v3d (a importação em RAM é a
    // fonte da verdade neste marco; o V3D em disco serve loads futuros —
    // ver ADR-0012. Aqui: cache em RAM, path do asset = path do fonte.
    const std::string assetPath = rel;

    // já em cache e inalterado?
    auto it = m_byPath.find(assetPath);
    if (it != m_byPath.end())
    {
        AssetEntry& e = m_entries[it->second - 1];
        if (e.state == AssetState::Ready && !NeedsReimport(e))
            return AssetResult::Fine(AssetHandle{it->second - 1, it->second});
        // reimport: mesma entrada, conteúdo novo
    }

    std::string src;
    if (!ReadBinary(abs, &src))
        return AssetResult::Fail("ilegivel: " + rel);

    std::string err;
    auto model = ImportGltf(src.data(), src.size(), abs, &err);
    if (model == nullptr)
    {
        // regista a falha (evita re-tentar por frame)
        u32 idx;
        if (it != m_byPath.end()) idx = it->second - 1;
        else { AllocEntry(assetPath); idx = static_cast<u32>(m_entries.size() - 1); }
        AssetEntry& e = m_entries[idx];
        e.kind = AssetKind::Model;
        e.state = AssetState::Failed;
        e.error = err;
        e.model = nullptr;
        e.sourcePath = rel;
        e.sourceMtime = MtimeOf(abs);
        if (m_diag)
            m_diag->Report(Severity::Error, VYGO_DIAG_CODE(Assets, 2),
                           "import falhou", {}, rel + " — " + err);
        return AssetResult::Fail(err);
    }

    u32 idx;
    if (it != m_byPath.end()) idx = it->second - 1;
    else { AllocEntry(assetPath); idx = static_cast<u32>(m_entries.size() - 1); }

    AssetEntry& e = m_entries[idx];
    e.kind = AssetKind::Model;
    e.state = AssetState::Ready;
    e.model = std::move(model);
    e.error.clear();
    e.sourcePath = rel;
    e.sourceMtime = MtimeOf(abs);

    if (m_diag)
        m_diag->Report(Severity::Info, VYGO_DIAG_CODE(Assets, 1), "asset importado",
                       {},
                       rel + " — " +
                           std::to_string(e.model->data.mesh.VertexCount()) +
                           " verts, " +
                           std::to_string(e.model->data.mesh.submeshes.size()) +
                           " submeshes");

    return AssetResult::Fine(AssetHandle{idx, idx + 1});
}

AssetResult AssetManager::LoadModel(const std::string& v3dPath)
{
    // Neste marco o cache vive em RAM pela importação; um .v3d em disco
    // (escrito no futuro por SaveV3d) recarrega pelo ImportModel do fonte
    // ou falha com mensagem clara se não existir fonte.
    const std::string rel = AssetPath::Normalize(v3dPath);
    auto it = m_byPath.find(rel);
    if (it != m_byPath.end())
    {
        const AssetEntry& e = m_entries[it->second - 1];
        if (e.state == AssetState::Ready)
            return AssetResult::Fine(AssetHandle{it->second - 1, it->second});
    }
    return AssetResult::Fail(
        "LoadModel direto de .v3d chega no ADR-0012/save; use ImportModel do fonte .glb");
}

// ---------------------------------------------------------------- query

std::shared_ptr<ImportedModel> AssetManager::Get(AssetHandle h) const
{
    if (h.index >= m_entries.size()) return nullptr;
    const AssetEntry& e = m_entries[h.index];
    if (e.state != AssetState::Ready) return nullptr;
    return e.model;
}

AssetHandle AssetManager::Find(const std::string& path) const
{
    auto it = m_byPath.find(AssetPath::Normalize(path));
    if (it == m_byPath.end()) return kInvalidAsset;
    return AssetHandle{it->second - 1, it->second};
}

// ------------------------------------------------------------- release

u32 AssetManager::ReleaseUnused()
{
    u32 released = 0;
    for (AssetEntry& e : m_entries)
    {
        if (e.state == AssetState::Ready && e.useCount == 0 && e.model)
        {
            e.model.reset();
            e.state = AssetState::Failed; // mantém registo + erro "libertado"
            e.error = "libertado (ReleaseUnused)";
            ++released;
        }
    }
    return released;
}

void AssetManager::ReleaseAll()
{
    for (AssetEntry& e : m_entries) e.model.reset();
    m_entries.clear();
    m_byPath.clear();
}

usize AssetManager::ApproxMemoryBytes() const
{
    usize total = 0;
    for (const AssetEntry& e : m_entries)
    {
        if (e.state != AssetState::Ready || !e.model) continue;
        const MeshData& m = e.model->data.mesh;
        total += m.positions.size() * sizeof(f32);
        total += m.normals.size() * sizeof(f32);
        total += m.uvs.size() * sizeof(f32);
        total += m.tangents.size() * sizeof(f32);
        total += m.indices.size() * sizeof(u32);
    }
    return total;
}

// ------------------------------------------------------------ estáticos

std::shared_ptr<ImportedModel> AssetManager::ImportModelFromBuffer(
    const char* data, usize size, const std::string& debugName,
    std::string* outError)
{
    return ImportGltf(data, size, debugName, outError);
}

std::vector<u8> AssetManager::DecodeTexture(const u8* data, usize size,
                                            u32* w, u32* h,
                                            std::string* outError)
{
    int iw = 0, ih = 0, ch = 0;
    // força RGBA (pipeline de materiais espera 4 canais)
    stbi_uc* px = stbi_load_from_memory(data, static_cast<int>(size),
                                        &iw, &ih, &ch, 4);
    if (px == nullptr)
    {
        if (outError)
            *outError = std::string("descodificacao falhou: ") +
                        (stbi_failure_reason() ? stbi_failure_reason()
                                               : "razao desconhecida");
        return {};
    }
    std::vector<u8> out(static_cast<usize>(iw) * ih * 4);
    std::memcpy(out.data(), px, out.size());
    stbi_image_free(px);
    if (w) *w = static_cast<u32>(iw);
    if (h) *h = static_cast<u32>(ih);
    return out;
}

} // namespace vygo::va
