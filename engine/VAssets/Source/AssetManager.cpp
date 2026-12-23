// VYGO Engine — VAssets/Source/AssetManager.cpp

#include "VAssets/AssetManager.hpp"
#include "VAssets/AssetPath.hpp"
#include "VAssets/GltfImporter.hpp"
#include "VAssets/V3dFormat.hpp"

#include <VDiagnostics/Diagnostics.hpp>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PSD
#include <stb/stb_image.h>
#include <cgltf.h>

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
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

    const std::string assetPath = rel; // chave do cache

    // ---------------------------------------------------- reimport/cache
    auto it = m_byPath.find(assetPath);
    const bool cached = (it != m_byPath.end());
    if (cached)
    {
        AssetEntry& e = m_entries[it->second - 1];
        if (e.state == AssetState::Ready && !NeedsReimport(e))
            return AssetResult::Fine(AssetHandle{it->second - 1, it->second});
    }

    std::string src;
    if (!ReadBinary(abs, &src))
        return AssetResult::Fail("ilegivel: " + rel);

    std::string err;
    auto model = ImportGltf(src.data(), src.size(), abs, &err);
    if (model == nullptr)
    {
        u32 idx = cached ? it->second - 1
                         : (AllocEntry(assetPath),
                            static_cast<u32>(m_entries.size() - 1));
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

    // ---------------------------------------- extração de imagens embedded
    // (5A.2) GLB traz buffers com imagem; o importador marca-as
    // "embedded://<nome>". Extraímos para Assets/Textures com dedupe
    // por conteúdo e remapeamos as TextureRefs do modelo.
    m_extractedTextures.clear();
    const std::string texDir = "Assets/Textures";
    const std::vector<std::string> extracted =
        ExtractEmbeddedImages(rel, texDir);
    RemapEmbeddedRefs(*model, AssetPath::Parent(rel));

    // ---------------------------------------- persistência V3D (5A.1)
    // <stem>.v3d + .v3db em Assets/Models/Imported/ (escrita atómica)
    const std::string stem = AssetPath::Stem(AssetPath::FileName(rel));
    std::string v3dDir = "Assets/Models/Imported";
    std::string v3dRel = AssetPath::Join(v3dDir, stem + ".v3d");
    // destino .v3d: se já existe .v3d desta mesma fonte (reimport),
    // reutilizar o nome; senão stem livre (colisão de fontes: sufixo -N)
    std::string existing;
    auto itp = m_byPath.find(assetPath);
    if (itp != m_byPath.end() && !m_entries[itp->second - 1].v3dPath.empty())
        existing = m_entries[itp->second - 1].v3dPath;
    if (!existing.empty())
    {
        v3dRel = existing; // reimport: mesmo destino
    }
    else
    {
        for (u32 n = 0; ; ++n)
        {
            const std::string cand = (n == 0)
                ? AssetPath::Join(v3dDir, stem + ".v3d")
                : AssetPath::Join(v3dDir, stem + "-" + std::to_string(n) + ".v3d");
            if (MtimeOf(Resolve(cand)) == 0) { v3dRel = cand; break; }
            if (n > 64)
                return AssetResult::Fail("demasiados ficheiros '" + stem +
                                         "' em " + v3dDir);
        }
    }

    // garante diretórios do destino (recursivo)
    std::filesystem::create_directories(
        AssetPath::Parent(Resolve(v3dRel)));

    {
        const std::string v3dAbs = Resolve(v3dRel);
        V3dError ve = v3d::Save(*model, v3dAbs);
        if (!ve.ok)
        {
            if (m_diag)
                m_diag->Report(Severity::Error, VYGO_DIAG_CODE(Assets, 3),
                               "gravacao V3D falhou", {}, v3dRel + " — " +
                               ve.message);
            // não é fatal: mantemos o modelo em RAM como no M4
        }
    }

    // registro: fonte + .v3d persistente
    u32 idx = cached ? it->second - 1
                     : (AllocEntry(assetPath),
                        static_cast<u32>(m_entries.size() - 1));
    AssetEntry& e = m_entries[idx];
    e.kind = AssetKind::Model;
    e.state = AssetState::Ready;
    e.model = model; // RAM (o .v3d em disco serve sessões futuras)
    e.error.clear();
    e.sourcePath = rel;
    e.v3dPath = v3dRel;
    e.sourceMtime = MtimeOf(abs);

    if (m_diag)
        m_diag->Report(Severity::Info, VYGO_DIAG_CODE(Assets, 1),
                       "asset importado (V3D persistente)", {},
                       rel + " → " + v3dRel + " — " +
                           std::to_string(model->data.mesh.VertexCount()) +
                           " verts, " +
                           std::to_string(model->data.mesh.submeshes.size()) +
                           " submeshes, " +
                           std::to_string(extracted.size()) + " texturas extraídas");

    return AssetResult::Fine(AssetHandle{idx, idx + 1});
}

std::vector<std::string> AssetManager::ExtractEmbeddedImages(
    const std::string& sourcePath, const std::string& targetDir)
{
    std::vector<std::string> out;
    const std::string rel = AssetPath::Normalize(sourcePath);
    // o parse GLTF já decorreu; reabrimos só para achar embedded: usar
    // cgltf de novo é caro — em vez disso, o ImportGltf marcou refs
    // "embedded://<file>#<idx>"; extraímos os blobs buffer_view aqui.
    // Simples e robusto: re-parse leve (só estrutura) via ImportGltf
    // não devolve imagens... logo lemos o GLTF JSON/GLB diretamente.

    // ---- abordagem direta: cgltf com buffers carregados
    std::string src;
    if (!ReadBinary(Resolve(rel), &src)) return out;

    // re-parse estrutural (mesma validação do import)
    cgltf_options opts{};
    cgltf_data* gltf = nullptr;
    if (cgltf_parse(&opts, src.data(), src.size(), &gltf) != cgltf_result_success)
        return out;
    struct Guard { cgltf_data* d; ~Guard() { cgltf_free(d); } } g{gltf};
    if (cgltf_load_buffers(&opts, gltf, Resolve(rel).c_str()) != cgltf_result_success)
        return out;

    std::error_code ec;
    std::filesystem::create_directories(Resolve(targetDir), ec);

    const std::string dirAbs = Resolve(targetDir);
    const std::string base = AssetPath::Stem(AssetPath::FileName(rel));

    for (usize ii = 0; ii < gltf->images_count; ++ii)
    {
        const cgltf_image& img = gltf->images[ii];
        const u8* data = nullptr;
        usize size = 0;
        std::string mime = img.mime_type ? img.mime_type : "";

        if (img.buffer_view != nullptr && img.buffer_view->buffer != nullptr)
        {
            const cgltf_buffer_view* bv = img.buffer_view;
            const cgltf_buffer* buf = bv->buffer;
            if (buf->data != nullptr)
            {
                data = static_cast<const u8*>(buf->data) + bv->offset;
                size = bv->size;
            }
        }
        if (data == nullptr || size == 0) continue; // uri externo: já tratado

        // dedupe por conteúdo: FNV-1a 64
        u64 hash = 1469598103934665603ull;
        for (usize i = 0; i < size; ++i)
        {
            hash ^= data[i];
            hash *= 1099511628211ull;
        }
        const std::string key = "embedded:" + std::to_string(hash);
        auto known = m_embeddedMap.find(key);
        if (known != m_embeddedMap.end())
        {
            // já extraída (outra imagem igual): só referenciar
            out.push_back(known->second);
            continue;
        }

        // extensão por mime
        std::string ext2 = ".png";
        if (mime.find("jpeg") != std::string::npos) ext2 = ".jpg";
        else if (mime.find("ktx") != std::string::npos) ext2 = ".ktx";

        // nome estável: <stem>_tex<N><ext>
        std::string name;
        for (u32 n = 1; ; ++n)
        {
            name = AssetPath::Join(targetDir,
                base + "_tex" + std::to_string(n) + ext2);
            if (MtimeOf(Resolve(name)) == 0) break;
            if (n > 256) { name.clear(); break; }
        }
        if (name.empty()) continue;

        // escrita atómica
        const std::string tmp = Resolve(name) + ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f.is_open()) continue;
            f.write(reinterpret_cast<const char*>(data),
                    static_cast<std::streamsize>(size));
        }
        if (std::rename(tmp.c_str(), Resolve(name).c_str()) != 0)
        {
            std::remove(tmp.c_str());
            continue;
        }
        m_embeddedMap[key] = name;
        m_extractedTextures.push_back(name);
        out.push_back(name);
    }
    return out;
}

void AssetManager::RemapEmbeddedRefs(ImportedModel& model,
                                     const std::string& assetDir) const
{
    // TextureRef "embedded://x#i" → caminho relativo ao ASSET do ficheiro
    // extraído com o mesmo índice de imagem (a ordem cgltf é estável).
    for (MaterialData& m : model.data.materials)
        for (TextureRef& t : m.textures)
        {
            if (t.path.rfind("embedded://", 0) != 0) continue;
            // embedded://<file>#<imgIndex>
            const usize hash = t.path.rfind('#');
            int imgIdx = -1;
            if (hash != std::string::npos)
                imgIdx = std::atoi(t.path.c_str() + hash + 1);
            if (imgIdx < 0) continue;
            // procurar em m_extractedTextures por ordem de índice
            if (usize(imgIdx) < m_extractedTextures.size())
            {
                const std::string& file = m_extractedTextures[imgIdx];
                // caminho relativo ao diretório do asset GLTF
                t.path = AssetPath::Normalize(
                    std::filesystem::relative(file, assetDir).string());
                // simplificação: caminho relativo ao PROJETO funciona porque
                // o upload resolve relativo ao asset; guardamos "projeto:"
                t.path = file; // caminho relativo ao projeto (Resolve direto)
            }
        }
}

std::string AssetManager::V3dPathFor(const std::string& assetPath) const
{
    const std::string stem = AssetPath::Stem(AssetPath::FileName(assetPath));
    return AssetPath::Join("Assets/Models/Imported", stem + ".v3d");
}

// ---------------------------------------------------------------- load

AssetResult AssetManager::LoadModel(const std::string& v3dPath)
{
    const std::string rel = AssetPath::Normalize(v3dPath);
    if (AssetPath::Extension(rel) != ".v3d")
        return AssetResult::Fail("LoadModel espera .v3d (recebido '" +
                                 AssetPath::Extension(rel) + "')");

    // cache
    auto it = m_byPath.find(rel);
    if (it != m_byPath.end())
    {
        const AssetEntry& e = m_entries[it->second - 1];
        if (e.state == AssetState::Ready)
            return AssetResult::Fine(AssetHandle{it->second - 1, it->second});
        if (e.state == AssetState::Failed)
            return AssetResult::Fail(e.error);
    }

    const std::string abs = Resolve(rel);
    if (MtimeOf(abs) == 0)
        return AssetResult::Fail("ficheiro nao existe: " + rel);

    auto model = std::make_shared<ImportedModel>();
    V3dError ve = v3d::Load(abs, model.get());
    if (!ve.ok)
    {
        u32 idx = (it != m_byPath.end())
            ? it->second - 1
            : (AllocEntry(rel), static_cast<u32>(m_entries.size() - 1));
        AssetEntry& e = m_entries[idx];
        e.kind = AssetKind::Model;
        e.state = AssetState::Failed;
        e.error = ve.message;
        e.model = nullptr;
        if (m_diag)
            m_diag->Report(Severity::Error, VYGO_DIAG_CODE(Assets, 4),
                           "LoadModel falhou", {}, rel + " — " + ve.message);
        return AssetResult::Fail(ve.message);
    }

    u32 idx = (it != m_byPath.end())
        ? it->second - 1
        : (AllocEntry(rel), static_cast<u32>(m_entries.size() - 1));
    AssetEntry& e = m_entries[idx];
    e.kind = AssetKind::Model;
    e.state = AssetState::Ready;
    e.model = std::move(model);
    e.error.clear();
    e.sourcePath = rel; // o .v3d é a fonte (não há GLTF)
    e.sourceMtime = MtimeOf(abs);
    return AssetResult::Fine(AssetHandle{idx, idx + 1});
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
