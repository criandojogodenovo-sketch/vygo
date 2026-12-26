// VYGO — tests/test_assets.cpp
// Marco 4: pipeline de assets — importação GLTF/GLB, V3D, cache,
// hierarquia, materiais, render Vulkan real de mesh importada.

#include "vtest.hpp"

#include "VAssets/AssetManager.hpp"
#include "VAssets/AssetPath.hpp"
#include "VAssets/V3dFormat.hpp"
#include "VAssets/AsyncLoader.hpp"
#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/EditorCommands.hpp"
#include "VRenderer/RenderSystem.hpp"
#include "VRenderer/SceneRenderer.hpp"
#include "VObjects/CameraController.hpp"
#include "VDiagnostics/Diagnostics.hpp"


#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>
#include <sstream>

using namespace vygo;
namespace fs = std::filesystem;

namespace
{

#ifndef VYGO_TEST_FIXTURES
#define VYGO_TEST_FIXTURES "fixtures/generated"
#endif
#define FIX(x) VYGO_TEST_FIXTURES "/" x
const char* kGltf = FIX("duas_caixas.gltf");
const char* kGlb = FIX("duas_caixas.glb");
const char* kBin = FIX("duas_caixas.bin");

std::string ReadTestFile(const char* rel)
{
    std::ifstream f(rel, std::ios::binary);
    if (!f.is_open()) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool HasVulkan()
{
    static int cached = -1;
    if (cached >= 0) return cached != 0;
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vr::RendererContext probe;
    const bool ok = probe.Initialize({}) == vr::RendererState::DeviceReady;
    probe.Shutdown(); // nunca vazar um device só para sondar
    cached = ok ? 1 : 0;
    return cached == 1;
}

} // namespace

// ------------------------------------------------------------- AssetPath

VTEST(assetpath_normalize_join)
{
    VTEST_CHECK_EQ(va::AssetPath::Normalize("a\\\\b//c"), "a/b/c");
    VTEST_CHECK_EQ(va::AssetPath::Normalize("./x/y/"), "x/y");
    VTEST_CHECK_EQ(va::AssetPath::Join("Assets", "Models/a.v3d"),
                   "Assets/Models/a.v3d");
    VTEST_CHECK_EQ(va::AssetPath::Parent("Assets/Models/a.v3d"),
                   "Assets/Models");
    VTEST_CHECK_EQ(va::AssetPath::FileName("a/b/c.png"), "c.png");
    VTEST_CHECK_EQ(va::AssetPath::Stem("a/b/c.png"), "c");
    VTEST_CHECK_EQ(va::AssetPath::Extension("a/b/c.PNG"), ".png");
    VTEST_CHECK_EQ(va::AssetPath::WithExtension("a/b/c.v3d", "png"),
                   "a/b/c.png");
    VTEST_CHECK(va::AssetPath::IsUnder("Assets/Models/x.v3d", "Assets"));
    VTEST_CHECK(!va::AssetPath::IsUnder("Assets2/x", "Assets"));
}

VTEST(p2_normalize_preserva_caminhos_absolutos)
{
    // P2: a '/' inicial era REMOVIDA ("/x" -> "x") — os caminhos
    // absolutos da plataforma (Android "/data/user/0/...", Linux
    // "/home/...", Windows "C:/...") ficavam RELATIVOS e o import
    // procurava na raiz errada.
    // --- Linux (POSIX) ---
    VTEST_CHECK_EQ(va::AssetPath::Normalize("/home/u/proj/a.glb"),
                   "/home/u/proj/a.glb");
    VTEST_CHECK_EQ(va::AssetPath::Normalize("//home//u//x"), "/home/u/x");
    VTEST_CHECK_EQ(va::AssetPath::Normalize("/"), "/");
    // --- Android (POSIX; raiz da app) ---
    VTEST_CHECK_EQ(va::AssetPath::Normalize(
        "/data/user/0/com.vygo.engine/files/MeuProjeto"),
        "/data/user/0/com.vygo.engine/files/MeuProjeto");
    VTEST_CHECK_EQ(va::AssetPath::Normalize(
        "/data/user/0/com.vygo.engine/files/MeuProjeto/Assets/Imported/x.glb"),
        "/data/user/0/com.vygo.engine/files/MeuProjeto/Assets/Imported/x.glb");
    // barras invertidas num caminho absolto (Windows-style num raiz POSIX)
    VTEST_CHECK_EQ(va::AssetPath::Normalize("\\/data\\/x"), "/data/x");
    // --- Windows (drive + UNC) ---
    VTEST_CHECK_EQ(va::AssetPath::Normalize("C:\\Users\\u\\proj\\a.glb"),
                   "C:/Users/u/proj/a.glb");
    VTEST_CHECK_EQ(va::AssetPath::Normalize("c:/Users/u/a.glb"),
                   "c:/Users/u/a.glb");
    VTEST_CHECK_EQ(va::AssetPath::Normalize("D://a//b.glb"), "D:/a/b.glb");
    VTEST_CHECK_EQ(va::AssetPath::Normalize(
        "\\\\server\\share\\proj\\a.glb"), "//server/share/proj/a.glb");
    // relativos continuam iguais (sem regressão)
    VTEST_CHECK_EQ(va::AssetPath::Normalize("Assets/Imported/x.glb"),
                   "Assets/Imported/x.glb");
    VTEST_CHECK_EQ(va::AssetPath::Normalize("./Assets/x"), "Assets/x");
    VTEST_CHECK_EQ(va::AssetPath::Normalize("a/./b"), "a/b");
    // IsAbsolute
    VTEST_CHECK(va::AssetPath::IsAbsolute("/data/x"));
    VTEST_CHECK(va::AssetPath::IsAbsolute("C:/x"));
    VTEST_CHECK(va::AssetPath::IsAbsolute("//srv/share"));
    VTEST_CHECK(!va::AssetPath::IsAbsolute("Assets/x"));
    VTEST_CHECK(!va::AssetPath::IsAbsolute("C:x")); // sem '/' não é absolto
}

VTEST(p2_join_absoluto_nao_prefixa_raiz)
{
    // P2: juntar raiz + caminho ABSOLUTO devolve o absoluto (o import
    // pós-troca de projecto recebia a raiz NOVA mas o ficheiro estava
    // no caminho absoluto antigo — concatenar "raizNova + /abs" criava
    // um caminho inexistente).
    VTEST_CHECK_EQ(va::AssetPath::Join("/proj/B", "/data/app/A/x.glb"),
                   "/data/app/A/x.glb");
    VTEST_CHECK_EQ(va::AssetPath::Join("MeuProjeto",
                   "C:/Users/u/x.glb"), "C:/Users/u/x.glb");
    // relativos continuam a juntar pela raiz
    VTEST_CHECK_EQ(va::AssetPath::Join("MeuProjeto", "Assets/x.glb"),
                   "MeuProjeto/Assets/x.glb");
    // raiz vazia/relativa sem regressão
    VTEST_CHECK_EQ(va::AssetPath::Join("", "x/y"), "x/y");
    VTEST_CHECK_EQ(va::AssetPath::Join("MeuProjeto", ""), "MeuProjeto");
}

// --------------------------------------------------------- importação GLTF

VTEST(import_gltf_multi_mesh_multi_material)
{
    std::string gltf = ReadTestFile(kGltf);
    VTEST_CHECK(!gltf.empty());

    std::string err;
    auto model = va::AssetManager::ImportModelFromBuffer(
        gltf.data(), gltf.size(), kGltf, &err);
    VTEST_CHECK(model != nullptr);
    if (!err.empty() && model == nullptr) std::printf("    erro: %s\n", err.c_str());
    if (model == nullptr) return;

    // 2 nodes, 2 submeshes, 2 materiais
    VTEST_CHECK_EQ(model->scene.nodes.size(), 2u);
    VTEST_CHECK_EQ(model->data.mesh.submeshes.size(), 2u);
    VTEST_CHECK_EQ(model->data.materials.size(), 2u);

    // geometria: 2 primitivas partilham o mesmo accessor (48v/72i cada);
    // o MeshData único achata por primitiva => 96v/144i (offsets absolutos)
    VTEST_CHECK_EQ(model->data.mesh.VertexCount(), 96u);
    VTEST_CHECK_EQ(model->data.mesh.indices.size(), 144u);

    // canais presentes
    VTEST_CHECK(model->data.mesh.HasNormals());
    VTEST_CHECK(model->data.mesh.HasUVs());

    // materiais com nome
    VTEST_CHECK(model->data.materials[0].name == "mat_textura");
    VTEST_CHECK(model->data.materials[1].name == "mat_azul");
    // mat 2 tem fator azul
    const auto& bc = model->data.materials[1].baseColorFactor;
    VTEST_CHECK(bc.z > bc.x && bc.z > bc.y); // azul

    // bounds cobrem os dois cubos (x de -1.25 a 1.25)
    VTEST_CHECK(model->data.mesh.bounds.min.x < -1.0f);
    VTEST_CHECK(model->data.mesh.bounds.max.x > 1.0f);

    // textura do material 0 aponta para checker.png
    VTEST_CHECK_EQ(model->data.materials[0].textures.size(), 1u);
    VTEST_CHECK(model->data.materials[0].textures[0].path == "checker.png");
}

VTEST(import_glb_same_as_gltf)
{
    std::string glb = ReadTestFile(kGlb);
    VTEST_CHECK(!glb.empty());
    std::string gltf = ReadTestFile(kGltf);
    VTEST_CHECK(!gltf.empty());

    std::string e1, e2;
    auto mGlb = va::AssetManager::ImportModelFromBuffer(
        glb.data(), glb.size(), kGlb, &e1);
    auto mGltf = va::AssetManager::ImportModelFromBuffer(
        gltf.data(), gltf.size(), kGltf, &e2);
    VTEST_CHECK(mGlb != nullptr);
    VTEST_CHECK(mGltf != nullptr);
    if (mGlb == nullptr || mGltf == nullptr) return;

    VTEST_CHECK_EQ(mGlb->data.mesh.VertexCount(),
                   mGltf->data.mesh.VertexCount());
    VTEST_CHECK_EQ(mGlb->data.mesh.indices.size(),
                   mGltf->data.mesh.indices.size());
    VTEST_CHECK_EQ(mGlb->data.materials.size(),
                   mGltf->data.materials.size());
    // GLB: imagens incorporadas não têm uri — mas a nossa fixture usa uri
    // externo; ambos devem carregar o binário
    VTEST_CHECK_EQ(mGlb->data.mesh.submeshes.size(), 2u);
}

VTEST(import_invalid_rejected)
{
    // truncado
    {
        std::string err;
        auto m = va::AssetManager::ImportModelFromBuffer(
            "abc", 3, "curto.gltf", &err);
        VTEST_CHECK(m == nullptr);
        VTEST_CHECK(!err.empty());
    }
    // JSON válido sem ser GLTF
    {
        std::string err;
        auto m = va::AssetManager::ImportModelFromBuffer(
            "{\"a\":1}", 7, "fake.gltf", &err);
        VTEST_CHECK(m == nullptr);
    }
    // binário aleatório como glb
    {
        std::string err;
        auto m = va::AssetManager::ImportModelFromBuffer(
            "\x00\x01\x02\x03garbagegarbagegarbage", 27, "lixo.glb", &err);
        VTEST_CHECK(m == nullptr);
    }
}

// ------------------------------------------------------------- AssetManager

VTEST(assetmanager_import_cache_reimport)
{
    fs::create_directories("vtest_assets");
    // copiar fixture para "projeto"
    fs::copy_file(kGltf, "vtest_assets/copia.gltf",
                  fs::copy_options::overwrite_existing);
    fs::copy_file(kBin, "vtest_assets/duas_caixas.bin",
                  fs::copy_options::overwrite_existing);

    va::AssetManager am;
    am.BindProject("vtest_assets", nullptr);

    // importar
    va::AssetResult r = am.ImportModel("copia.gltf");
    VTEST_CHECK(r.ok);
    if (!r.ok) std::printf("    erro: %s\n", r.message.c_str());
    va::AssetHandle h = r.handle;
    VTEST_CHECK(h.IsValid());

    std::shared_ptr<va::ImportedModel> m1 = am.Get(h);
    VTEST_CHECK(m1 != nullptr);

    // 2ª importação: cache (mesmo handle, sem reimport)
    va::AssetResult r2 = am.ImportModel("copia.gltf");
    VTEST_CHECK(r2.ok);
    VTEST_CHECK(r2.handle == h); // mesmo asset

    // Find por caminho
    VTEST_CHECK(am.Find("copia.gltf") == h);
    VTEST_CHECK(am.Find("inexistente.glb") == va::kInvalidAsset);

    // inexistente
    va::AssetResult r3 = am.ImportModel("nao_existe.glb");
    VTEST_CHECK(!r3.ok);

    // extensão inválida
    va::AssetResult r4 = am.ImportModel("copia.gltf.txt");
    VTEST_CHECK(!r4.ok);

    // libertação: useCount==0 → liberta
    VTEST_CHECK_EQ(am.ReleaseUnused(), 1u);
    VTEST_CHECK(am.Get(h) == nullptr); // libertado

    fs::remove_all("vtest_assets");
}

// ------------------------------------------------------------------- V3D

VTEST(v3d_roundtrip)
{
    std::string gltf = ReadTestFile(kGltf);
    std::string err;
    auto model = va::AssetManager::ImportModelFromBuffer(
        gltf.data(), gltf.size(), kGltf, &err);
    VTEST_CHECK(model != nullptr);
    if (!err.empty() && model == nullptr) std::printf("    erro: %s\n", err.c_str());
    if (model == nullptr) return;

    fs::create_directories("vtest_v3d");
    const std::string manifest = "vtest_v3d/m.v3d";
    va::V3dError e = va::v3d::Save(*model, manifest);
    VTEST_CHECK(e.ok);
    if (!e.ok) std::printf("    erro: %s\n", e.message.c_str());

    // manifesto é texto legível
    {
        std::ifstream f(manifest);
        std::stringstream ss;
        ss << f.rdbuf();
        const std::string txt = ss.str();
        VTEST_CHECK(txt.find("\"vygo_v3d\"") != std::string::npos);
        VTEST_CHECK(txt.find("mat_textura") != std::string::npos);
    }

    // load de volta
    va::ImportedModel loaded;
    va::V3dError e2 = va::v3d::Load(manifest, &loaded);
    VTEST_CHECK(e2.ok);
    if (!e2.ok) std::printf("    erro: %s\n", e2.message.c_str());
    if (!e2.ok) return;

    VTEST_CHECK_EQ(loaded.data.mesh.VertexCount(),
                   model->data.mesh.VertexCount());
    VTEST_CHECK_EQ(loaded.data.mesh.indices.size(),
                   model->data.mesh.indices.size());
    VTEST_CHECK_EQ(loaded.data.materials.size(), 2u);
    VTEST_CHECK_EQ(loaded.scene.nodes.size(), model->scene.nodes.size());
    // posição idêntica bit-a-bit
    VTEST_CHECK(loaded.data.mesh.positions == model->data.mesh.positions);
    VTEST_CHECK(loaded.data.mesh.indices == model->data.mesh.indices);

    fs::remove_all("vtest_v3d");
}

VTEST(v3d_corrupted_rejected)
{
    fs::create_directories("vtest_v3d2");
    std::string gltf = ReadTestFile(kGltf);
    std::string err;
    auto model = va::AssetManager::ImportModelFromBuffer(
        gltf.data(), gltf.size(), kGltf, &err);
    VTEST_CHECK(model != nullptr);
    if (model == nullptr) return;

    const std::string manifest = "vtest_v3d2/m.v3d";
    VTEST_CHECK(va::v3d::Save(*model, manifest).ok);

    // corromper binário (truncar)
    {
        std::string binPath = "vtest_v3d2/m.v3db";
        std::string bin;
        std::ifstream f(binPath, std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        bin = ss.str();
        std::ofstream out(binPath, std::ios::binary | std::ios::trunc);
        out.write(bin.data(), bin.size() / 2); // metade
    }
    va::ImportedModel m;
    va::V3dError e = va::v3d::Load(manifest, &m);
    VTEST_CHECK(!e.ok); // tamanho incorreto detetado

    // manifesto com versão futura
    {
        std::ifstream f(manifest);
        std::stringstream ss;
        ss << f.rdbuf();
        std::string txt = ss.str();
        txt.replace(txt.find("\"version\": 1"), 12, "\"version\": 9");
        std::ofstream out("vtest_v3d2/futuro.v3d");
        out << txt;
        // binário com o nome esperado? o manifesto futuro referencia m.v3db
        va::ImportedModel m2;
        va::V3dError e2 = va::v3d::Load("vtest_v3d2/futuro.v3d", &m2);
        VTEST_CHECK(!e2.ok);
    }

    fs::remove_all("vtest_v3d2");
}

// ------------------------------------------- integração com VMeshRenderer

VTEST(scene_renders_imported_asset_offscreen)
{
    if (!HasVulkan())
    {
        std::printf("  [skip] sem driver Vulkan\n");
        return;
    }

    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vr::SetDiagnostics(hub.get());
    vr::SetSwapchainDiagnostics(hub.get());
    vr::SetRenderSystemDiagnostics(hub.get());

    vr::RendererContext ctx;
    VTEST_CHECK(ctx.Initialize({}) == vr::RendererState::DeviceReady);

    vr::RenderSystemDesc rsDesc;
    rsDesc.offscreen = true;
    rsDesc.offscreenWidth = 256;
    rsDesc.offscreenHeight = 256;

    vr::RenderSystem rs;
    VTEST_CHECK(rs.Initialize(&ctx, nullptr, 256, 256, rsDesc));
    VTEST_CHECK(rs.IsReady());

    // importar
    std::string gltf = ReadTestFile(kGltf);
    std::string err;
    auto model = va::AssetManager::ImportModelFromBuffer(
        gltf.data(), gltf.size(), kGltf, &err);
    VTEST_CHECK(model != nullptr);
    if (!err.empty() && model == nullptr) std::printf("    erro: %s\n", err.c_str());

    // AssetManager ligado a um "projeto" com a fixture
    fs::create_directories("vtest_render/Assets/Imported");
    fs::copy_file(kGltf, "vtest_render/Assets/Imported/duas_caixas.gltf",
                  fs::copy_options::overwrite_existing);
    fs::copy_file(kBin, "vtest_render/Assets/Imported/duas_caixas.bin",
                  fs::copy_options::overwrite_existing);
    fs::copy_file(FIX("checker.png"),
                  "vtest_render/Assets/Imported/checker.png",
                  fs::copy_options::overwrite_existing);

    va::AssetManager am;
    am.BindProject("vtest_render", nullptr);
    va::AssetResult r = am.ImportModel("Assets/Imported/duas_caixas.gltf");
    VTEST_CHECK(r.ok);
    if (!r.ok) std::printf("    erro: %s\n", r.message.c_str());

    // textura externa referenciada (checker.png) deve estar no projeto
    // (o GLTF usa uri relativo) — o upload lê via Resolve()

    // cena: objeto com VMeshRenderer apontando ao asset
    vs::SceneManager scene("T");
    const vc::ObjectId id = scene.CreateObject("Caixas");
    auto* mr = scene.Find(id)->AddComponent<vo::VMeshRenderer>();
    mr->meshName = "Assets/Imported/duas_caixas.gltf";

    // SceneRenderer com assets ligados
    vr::SceneRenderer sr;
    VTEST_CHECK(sr.Initialize(&rs));
    sr.BindAssets(&am);
    VTEST_CHECK(sr.textures.Initialize(&rs));

    // 1ª coleta: upload acontece
    std::vector<vr::RenderItem> items;
    vo::CameraController cam;
    cam.PresetEditor();
    sr.CollectFrame(scene, cam, items);
    // 2 submeshes => 2 items PBR (materialId >= 0)
    usize pbrItems = 0;
    for (const auto& it : items)
        if (it.materialId >= 0) ++pbrItems;
    VTEST_CHECK_EQ(pbrItems, 2u);

    // material em GPU válido
    const int mat0 = sr.MaterialIdFor("Assets/Imported/duas_caixas.gltf", 0);
    VTEST_CHECK(mat0 >= 0);

    // render real de um frame offscreen
    const vc::math::Mat4 vp =
        cam.ProjectionMatrix(rs.Aspect()) * cam.ViewMatrix();
    const vr::FrameResult fr = rs.RenderFrame(items, vp, &sr.textures);
    VTEST_CHECK(fr == vr::FrameResult::Ok || fr == vr::FrameResult::NeedRecreate);

    // pixels: o modelo (azul + textura) deve aparecer
    std::vector<u8> px = rs.ReadbackPixels();
    VTEST_CHECK(!px.empty());
    if (!px.empty())
    {
        // centro: alguma cor não-fundo (fundo ~ #101018)
        const u32 w = rs.Width();
        const u32 h = rs.Height();
        usize lit = 0;
        for (u32 y = h / 3; y < h * 2 / 3; y += 2)
            for (u32 x = w / 3; x < w * 2 / 3; x += 2)
            {
                const usize i = (usize(y) * w + x) * 4;
                // BGRa->RGB (swapchain BGRA)
                const u8 rr = px[i + 2], gg = px[i + 1], bb = px[i];
                if (rr + gg + bb > 90) ++lit; // não-fundo escuro
            }
        VTEST_CHECK(lit > 50);
    }

    // ordem: libertar recursos do pool ANTES do device (RAII inverso)
    sr.textures.Shutdown();
    rs.Shutdown();
    ctx.Shutdown();
    fs::remove_all("vtest_render");
}

// ----------------------------------------------------- carregamento repetido

VTEST(light_changes_render_output)
{
    if (!HasVulkan())
    {
        std::printf("  [skip] sem driver Vulkan\n");
        return;
    }
    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vr::SetDiagnostics(hub.get());
    vr::SetSwapchainDiagnostics(hub.get());
    vr::SetRenderSystemDiagnostics(hub.get());

    vr::RendererContext ctx;
    VTEST_CHECK(ctx.Initialize({}) == vr::RendererState::DeviceReady);
    vr::RenderSystemDesc rsDesc;
    rsDesc.offscreen = true;
    rsDesc.offscreenWidth = 256;
    rsDesc.offscreenHeight = 256;
    vr::RenderSystem rs;
    VTEST_CHECK(rs.Initialize(&ctx, nullptr, 256, 256, rsDesc));

    // projeto com a fixture
    fs::create_directories("vtest_light/Assets/Imported");
    const std::string fx = VYGO_TEST_FIXTURES;
    for (const std::string f : {"duas_caixas.gltf", "duas_caixas.bin", "checker.png"})
        fs::copy_file(fx + "/" + f, "vtest_light/Assets/Imported/" + f,
                      fs::copy_options::overwrite_existing);
    va::AssetManager am;
    am.BindProject("vtest_light", nullptr);
    VTEST_CHECK(am.ImportModel("Assets/Imported/duas_caixas.gltf").ok);

    va::AssetManager am2; // 2º manager não deve duplicar em disco (dedupe v3d)
    am2.BindProject("vtest_light", nullptr);
    VTEST_CHECK(am2.ImportModel("Assets/Imported/duas_caixas.gltf").ok);

    vr::SceneRenderer sr;
    VTEST_CHECK(sr.Initialize(&rs));
    sr.BindAssets(&am);
    sr.textures.Initialize(&rs);

    vs::SceneManager scene("L");
    vo::CameraController cam;
    cam.PresetEditor();

    // FASE1/F2 FIX: o modelo existe em AMBOS os renders (o teste antigo
    // só o criava no 2.º — comparava fundo vs modelo, não luz off/on;
    // escondido pelo T1/M10: o modelo PNUT saiu do ciclo sólidos e a
    // "mudança" medida deixou de ser a cor de vértice PNC errada).
    const vc::ObjectId id = scene.CreateObject("Caixas");
    if (auto* o = scene.Find(id))
    {
        auto* mr = o->AddComponent<vo::VMeshRenderer>();
        mr->meshName = "Assets/Imported/duas_caixas.gltf";
    }

    // luz APAGADA: só ambiente
    std::vector<vr::RenderItem> items;
    sr.CollectFrame(scene, cam, items);
    {
        const vc::math::Mat4 vp =
            cam.ProjectionMatrix(rs.Aspect()) * cam.ViewMatrix();
        rs.RenderFrame(items, vp, &sr.textures);
    }
    std::vector<u8> pxOff = rs.ReadbackPixels();

    // luz ACESA: directional "Sun"
    const vc::ObjectId sunId = scene.CreateObject("Sun");
    if (auto* sun = scene.Find(sunId))
        if (auto* l = sun->AddComponent<vo::VLight>())
        { l->type = 0; l->intensity = 1.2f; l->localDirection = {0.45f, -0.8f, -0.4f}; }
    items.clear();
    sr.CollectFrame(scene, cam, items);
    {
        const vc::math::Mat4 vp =
            cam.ProjectionMatrix(rs.Aspect()) * cam.ViewMatrix();
        rs.RenderFrame(items, vp, &sr.textures);
    }
    std::vector<u8> pxOn = rs.ReadbackPixels();

    VTEST_CHECK(!pxOn.empty() && !pxOff.empty());
    if (!pxOn.empty() && !pxOff.empty())
    {
        // comparar apenas pixels onde ALGO mudou (região do modelo):
        // com luz forte, os pixels do mat_azul passam de ~fundo para azul
        // visível. Contar pixels "não-fundo" antes/depois na zona central.
        u32 changedBrighter = 0, changedDarker = 0;
        const u32 w = rs.Width();
        const u32 h = rs.Height();
        for (u32 y = h / 4; y < h * 3 / 4; y += 1)
            for (u32 x = w / 4; x < w * 3 / 4; x += 1)
            {
                const usize i = (usize(y) * w + x) * 4;
                const int bOff = int(pxOff[i]) + pxOff[i + 1] + pxOff[i + 2];
                const int bOn = int(pxOn[i]) + pxOn[i + 1] + pxOn[i + 2];
                if (bOn > bOff + 24) ++changedBrighter;
                else if (bOn + 24 < bOff) ++changedDarker;
            }
        std::printf("    pixels mais brilhantes=%u mais escuros=%u\n",
                    changedBrighter, changedDarker);
        // esperado: centenas de pixels do modelo mais brilhantes
        VTEST_CHECK(changedBrighter > 300);
    }

    sr.textures.Shutdown();
    rs.Shutdown();
    ctx.Shutdown();
    fs::remove_all("vtest_light");
}

VTEST(asset_load_same_path_single_entry)
{
    fs::create_directories("vtest_cache");
    fs::copy_file(kGltf, "vtest_cache/a.gltf", fs::copy_options::overwrite_existing);
    fs::copy_file(kBin, "vtest_cache/duas_caixas.bin",
                  fs::copy_options::overwrite_existing);

    va::AssetManager am;
    am.BindProject("vtest_cache", nullptr);
    va::AssetResult r1 = am.ImportModel("a.gltf");
    VTEST_CHECK(r1.ok);
    VTEST_CHECK_EQ(am.Entries().size(), 1u); // 1 entrada, não 2

    // memória aproximada coerente
    VTEST_CHECK(am.ApproxMemoryBytes() > 0);

    fs::remove_all("vtest_cache");
}


// ------------------------------------------------- assíncrono (5A.7)

VTEST(async_loader_v3d_e_import)
{
    // projeto com a fixture
    fs::create_directories("vtest_async/Assets/Imported");
    const std::string fx = VYGO_TEST_FIXTURES;
    for (const std::string f : {"duas_caixas.gltf", "duas_caixas.bin", "checker.png"})
        fs::copy_file(fx + "/" + f, "vtest_async/Assets/Imported/" + f,
                      fs::copy_options::overwrite_existing);

    va::AssetManager am;
    am.BindProject("vtest_async", nullptr);
    VTEST_CHECK(am.ImportModel("Assets/Imported/duas_caixas.gltf").ok);
    // .v3d gravado pelo import
    VTEST_CHECK(fs::exists("vtest_async/Assets/Models/Imported/duas_caixas.v3d"));

    va::AsyncLoader loader;
    VTEST_CHECK(loader.Initialize(&am));

    // pedir load do .v3d + import do gltf em paralelo
    const u32 id1 = loader.RequestV3d("Assets/Models/Imported/duas_caixas.v3d");
    const u32 id2 = loader.RequestImport("Assets/Imported/duas_caixas.gltf");
    VTEST_CHECK(id1 != 0);
    VTEST_CHECK(id2 != 0);
    VTEST_CHECK(id1 != id2);

    // esperar entrega (timeout de segurança)
    u32 got1 = 0, got2 = 0;
    int tries = 0;
    while ((got1 == 0 || got2 == 0) && tries++ < 400)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        loader.Pump([&](va::AsyncJob& j)
        {
            if (j.id == id1) { got1 = 1; VTEST_CHECK(j.model != nullptr); }
            if (j.id == id2) { got2 = 1; VTEST_CHECK(j.model != nullptr); }
        }, 4);
    }
    VTEST_CHECK(got1 == 1);
    VTEST_CHECK(got2 == 1);
    VTEST_CHECK(loader.PendingCount() == 0);

    // job falho: caminho inexistente
    const u32 id3 = loader.RequestV3d("Assets/Models/Imported/nao_existe.v3d");
    u32 got3 = 0;
    tries = 0;
    while (got3 == 0 && tries++ < 400)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        loader.Pump([&](va::AsyncJob& j)
        {
            if (j.id == id3) { got3 = 1; VTEST_CHECK(j.model == nullptr);
                               VTEST_CHECK(!j.error.empty()); }
        }, 4);
    }
    VTEST_CHECK(got3 == 1);

    loader.Shutdown();
    fs::remove_all("vtest_async");
}

VTEST(async_loader_cancela_e_fica_consistente)
{
    fs::create_directories("vtest_cancel/Assets/Imported");
    const std::string fx = VYGO_TEST_FIXTURES;
    for (const std::string f : {"duas_caixas.gltf", "duas_caixas.bin", "checker.png"})
        fs::copy_file(fx + "/" + f, "vtest_cancel/Assets/Imported/" + f,
                      fs::copy_options::overwrite_existing);
    va::AssetManager am;
    am.BindProject("vtest_cancel", nullptr);
    VTEST_CHECK(am.ImportModel("Assets/Imported/duas_caixas.gltf").ok);

    va::AsyncLoader loader;
    VTEST_CHECK(loader.Initialize(&am));

    // enfileirar N jobs e cancelar alguns
    std::vector<u32> ids;
    for (int i = 0; i < 8; ++i)
        ids.push_back(loader.RequestV3d("Assets/Models/Imported/duas_caixas.v3d"));
    // cancelar os primeiros 3 (provavelmente ainda em fila: parse rápido)
    u32 cancelled = 0;
    for (int i = 0; i < 3; ++i)
        if (loader.Cancel(ids[i])) ++cancelled;
    VTEST_CHECK(cancelled > 0);

    // escoar tudo com Pump (não entrega cancelados)
    u32 delivered = 0, dropped = 0;
    int tries = 0;
    usize seen = 0;
    while (seen < ids.size() && tries++ < 400)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        const u32 n = loader.Pump([&](va::AsyncJob&) { ++delivered; }, 4);
        seen += n;
        // nada a fazer com n individualmente
        (void)n;
    }
    // após escoar: entregues + cancelados(=descartados no Pump) cobre tudo
    // (jobs cancelados em fila contam como "vistos" quando escoados)
    VTEST_CHECK(delivered >= 1);
    VTEST_CHECK(loader.PendingCount() == 0);

    // estado final: nenhum job pendente; Shutdown limpo
    loader.Shutdown();
    VTEST_CHECK(!loader.Running());
    fs::remove_all("vtest_cancel");
}

// ============================================== Bloco 2: import na raiz aberta

namespace
{
/// Prepara um "projecto" com a fixture completa (.gltf + .bin externo +
/// textura checker.png) em Assets/Imported — o cenário multi-ficheiro
/// do selector SAF do Android.
void PrepareB2Project(const std::string& root)
{
    fs::remove_all(root);
    fs::create_directories(root + "/Assets/Imported");
    fs::copy_file(kGltf, root + "/Assets/Imported/duas_caixas.gltf",
                  fs::copy_options::overwrite_existing);
    fs::copy_file(kBin, root + "/Assets/Imported/duas_caixas.bin",
                  fs::copy_options::overwrite_existing);
    fs::copy_file(FIX("checker.png"), root + "/Assets/Imported/checker.png",
                  fs::copy_options::overwrite_existing);
}
} // namespace

VTEST(b2_import_escreve_na_raiz_do_projecto_aberto)
{
    // B2: o import resolve SEMPRE pela raiz do projecto LIGADO
    // (BindProject) — nunca por uma raiz fixa (o Android copiava sempre
    // para MeuProjeto). O .gltf + .bin + textura importam e o .v3d
    // persistente fica DEBAIXO da raiz aberta.
    PrepareB2Project("vtest_b2_projA");
    va::AssetManager amA;
    amA.BindProject("vtest_b2_projA", nullptr);
    va::AssetResult r =
        amA.ImportModel("Assets/Imported/duas_caixas.gltf");
    VTEST_CHECK(r.ok);
    if (!r.ok) std::printf("    erro: %s\n", r.message.c_str());
    // o .v3d persistente vive DENTRO da raiz aberta
    VTEST_CHECK(fs::exists(
        "vtest_b2_projA/Assets/Models/Imported/duas_caixas.v3d"));
    VTEST_CHECK(fs::exists(
        "vtest_b2_projA/Assets/Models/Imported/duas_caixas.v3db"));

    // o MESMO caminho relativo com OUTRO projecto aberto (raiz B, sem
    // o ficheiro): erro REAL com mensagem citando o ficheiro — nunca
    // silêncio, nunca crash
    PrepareB2Project("vtest_b2_projB");
    fs::remove_all("vtest_b2_projB/Assets/Imported"); // raiz B vazia
    va::AssetManager amB;
    amB.BindProject("vtest_b2_projB", nullptr);
    va::AssetResult r2 =
        amB.ImportModel("Assets/Imported/duas_caixas.gltf");
    VTEST_CHECK(!r2.ok);
    VTEST_CHECK(!r2.message.empty());
    VTEST_CHECK(r2.message.find("duas_caixas.gltf") != std::string::npos);

    // e um GLB binário: a fixture usa buffer EXTERNO (uri .bin) — o
    // cenário multi-ficheiro do SAF. SEM o .bin ao lado: erro REAL do
    // importador citando o buffer (não silêncio, não crash).
    fs::create_directories("vtest_b2_projB/Assets/Imported");
    fs::copy_file(kGlb, "vtest_b2_projB/Assets/Imported/duas_caixas.glb",
                  fs::copy_options::overwrite_existing);
    va::AssetResult rNoBin =
        amB.ImportModel("Assets/Imported/duas_caixas.glb");
    VTEST_CHECK(!rNoBin.ok);
    VTEST_CHECK(rNoBin.message.find("buffer") != std::string::npos);

    // COM o .bin + textura ao lado (selecção multi-ficheiro do SAF):
    // importa e o .v3d persiste na raiz aberta
    fs::copy_file(kBin, "vtest_b2_projB/Assets/Imported/duas_caixas.bin",
                  fs::copy_options::overwrite_existing);
    fs::copy_file(FIX("checker.png"),
                  "vtest_b2_projB/Assets/Imported/checker.png",
                  fs::copy_options::overwrite_existing);
    va::AssetResult r3 =
        amB.ImportModel("Assets/Imported/duas_caixas.glb");
    VTEST_CHECK(r3.ok);
    if (!r3.ok) std::printf("    erro glb: %s\n", r3.message.c_str());
    VTEST_CHECK(fs::exists(
        "vtest_b2_projB/Assets/Models/Imported/duas_caixas.v3d"));

    fs::remove_all("vtest_b2_projA");
    fs::remove_all("vtest_b2_projB");
}

VTEST(p3_import_pos_troca_de_projecto_mesma_raiz)
{
    // P3: importar DEPOIS de trocar de projecto — a Activity copia o
    // ficheiro para a raiz do projecto ABERTO; o import tem de o
    // encontrar na MESMA raiz (e nunca ir procurar à raiz antiga).
    // Usa nome NÃO-ASCII (重音.glb) — o SAF preserva o nome UTF-8.
    const std::string rootA = "vtest_p3_projA";
    const std::string rootB = "vtest_p3_projB";
    fs::remove_all(rootA);
    fs::remove_all(rootB);
    PrepareB2Project(rootA); // .gltf/.bin/png na raiz A
    PrepareB2Project(rootB);

    // 1) ficheiro copiado para a raiz B (projecto NOVO), AssetManager
    //    LIGADO à raiz B (pós-troca): import directo funciona
    fs::copy_file(kGlb, rootB + "/Assets/Imported/重音.glb",
                  fs::copy_options::overwrite_existing);
    fs::copy_file(kBin, rootB + "/Assets/Imported/重音.bin",
                  fs::copy_options::overwrite_existing);
    va::AssetManager amB;
    amB.BindProject(rootB, nullptr);
    va::AssetResult r1 = amB.ImportModel("Assets/Imported/重音.glb");
    VTEST_CHECK(r1.ok);
    if (!r1.ok) std::printf("    erro r1: %s\n", r1.message.c_str());
    // o .v3d persiste na raiz B (mesma raiz), com o nome não-ASCII
    VTEST_CHECK(fs::exists(rootB + "/Assets/Models/Imported/重音.v3d"));

    // 2) caminho RELATIVO solto (só o nome): o import procura na MESMA
    //    raiz ligada (Assets/Imported/<nome>) — era o caso do SAF que
    //    copiava para a raiz nova com o gestor ainda ligado à antiga
    va::AssetManager amB2;
    amB2.BindProject(rootB, nullptr);
    va::AssetResult r2 = amB2.ImportModel("重音.glb");
    VTEST_CHECK(r2.ok);
    if (!r2.ok) std::printf("    erro r2: %s\n", r2.message.c_str());

    // 3) ficheiro INEXISTENTE: erro regista o caminho ABSOLUTO
    //    (requisito: "registar o caminho absoluto no erro")
    va::AssetManager amB3;
    amB3.BindProject(rootB, nullptr);
    va::AssetResult r3 = amB3.ImportModel("Assets/Imported/não_existe.glb");
    VTEST_CHECK(!r3.ok);
    VTEST_CHECK(r3.message.find("não_existe.glb") != std::string::npos);
    // absoluto: contém a raiz ligada (relativa ao CWD do teste) — o
    // "procurado em:" aponta o sítio REAL onde se procurou
    VTEST_CHECK(r3.message.find(rootB) != std::string::npos ||
                r3.message.find("procurado em") != std::string::npos);

    // 4) raiz A ligada, ficheiro SÓ na B: erro (não se adivinha raiz
    //    alheia) — mas o caminho absoluto do lado B não aparece como OK
    va::AssetManager amA;
    amA.BindProject(rootA, nullptr);
    fs::copy_file(kGlb, rootA + "/Assets/Imported/só_A.glb",
                  fs::copy_options::overwrite_existing);
    va::AssetResult r4 = amA.ImportModel("Assets/Imported/só_A.glb");
    VTEST_CHECK(r4.ok); // existe na A: importa bem (sem .bin externo o
    // GLB embutido importa; a fixture usa buffer externo => erro citando
    // o buffer, também aceitável). Confirma só que não crash e reporta.
    if (!r4.ok)
        VTEST_CHECK(!r4.message.empty());

    fs::remove_all(rootA);
    fs::remove_all(rootB);
}

VTEST(b2_instanciar_modelo_na_cena_caminho_relativo)
{
    // B2: "instanciar na cena" — a camada partilhada cria os VObjects
    // por node com meshName = caminho RELATIVO ao projecto (a mesma via
    // do drop de asset no desktop e do import SAF no Android).
    PrepareB2Project("vtest_b2_inst");
    va::AssetManager am;
    am.BindProject("vtest_b2_inst", nullptr);
    va::AssetResult r =
        am.ImportModel("Assets/Imported/duas_caixas.gltf");
    VTEST_CHECK(r.ok);
    std::shared_ptr<va::ImportedModel> model = am.Get(r.handle);
    VTEST_CHECK(model != nullptr);
    if (model == nullptr) { fs::remove_all("vtest_b2_inst"); return; }

    vs::SceneManager scene;
    ved::Editor editor;
    ved::EditorCommands cmds;
    editor.BindScene(&scene);
    cmds.BindScene(&scene);
    cmds.BindEditor(&editor);

    std::vector<vc::math::Vec3> pos, scl;
    std::vector<vc::math::Quat> rot;
    std::vector<std::string> names;
    std::vector<std::vector<usize>> children;
    std::vector<u8> hasMesh;
    for (const va::ModelNode& n : model->scene.nodes)
    {
        pos.push_back(n.position);
        rot.push_back(n.rotation);
        scl.push_back(n.scale);
        names.emplace_back(n.name);
        children.push_back(n.children);
        hasMesh.push_back(n.meshSubmeshCount > 0 ? 1 : 0);
    }
    const vc::ObjectId rootId = cmds.InstantiateImportedModel(
        "Assets/Imported/duas_caixas.gltf", pos, rot, scl, names, children,
        model->scene.roots, hasMesh);
    VTEST_CHECK(rootId != vc::kInvalidObjectId);
    VTEST_CHECK_EQ(scene.ObjectCount(), model->scene.nodes.size());

    // todos os nodes com malha referenciam o asset por caminho RELATIVO
    // (portável entre plataformas e projectos)
    scene.ForEach([&](vo::VObject* obj)
    {
        if (auto* mr = obj->FindComponent<vo::VMeshRenderer>())
            VTEST_CHECK(mr->meshName ==
                        "Assets/Imported/duas_caixas.gltf");
    });
    fs::remove_all("vtest_b2_inst");
}

int main()
{
    // FASE1/F2 FIX — causa-raiz do crash 0xC0000409 (Windows/MSVC):
    // a linha antiga era setvbuf(stdout, nullptr, _IOLBF, 0) (commit
    // 600226b, "output line-buffered"). No UCRT, _IOLBF/_IOFBF com buffer
    // NULL exige size >= 2; size=0 é PARÂMETRO INVÁLIDO => em Release o
    // UCRT chama _invoke_watson => __fastfail(FAST_FAIL_FATAL_APP_EXIT=5)
    // => exit 0xC0000409 na 1ª linha do main, antes de qualquer output —
    // daí "crash no arranque sem output", atribuído erradamente ao
    // CRT-init/Vulkan WARP. Evidência (dump WER + /MAP, run 51305394589,
    // job Windows do PR #3): cadeia viva main+0x25 (retorno da 1ª setvbuf)
    // -> setvbuf+0xCC (retorno da chamada de parâmetro-inválido 0x61C17,
    // que grava EINVAL=0x16) -> _invoke_watson -> IsProcessorFeature
    // Present(PF_FASTFAIL_AVAILABLE=0x17) -> int 29h com ecx=5. O glibc
    // aceita a chamada antiga, por isso o Linux/ASan nunca crashou.
    // _IONBF ignora size (válido no UCRT e no glibc) e cumpre MELHOR o
    // objectivo original: output sobrevive a crashes (sem buffer, nada
    // fica retido quando um fail-fast mata o processo).
    setvbuf(stdout, nullptr, _IONBF, 0);
    return vtest::RunAll("Assets");
}
