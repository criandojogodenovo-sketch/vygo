// VYGO Engine — runtime/vygo-editor.cpp
// O EDITOR 3D da VYGO (Marco 3): viewport Vulkan + hierarquia + inspector
// + gizmos + projetos/cenas. UI em Dear ImGui (ADR-0008) sobre o runtime
// existente — nenhum renderer paralelo.

#include "VRuntime/Runtime.hpp"
#include "VPlatform/PlatformAndroid.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/EditorUI.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VEditor/ProjectManager.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"
#include "VAssets/AssetManager.hpp"
#include "VEditor/EditorUI.hpp"

#if defined(VYGO_PLATFORM_SDL3)
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#if defined(VYGO_ANDROID)
#include "android/vygo_android_fixtures.h" // fixtures embutidas (5B.1)
#endif // define main->SDL_main; em Android exporta
                           // SDL_main (chamado pela SDLActivity via JNI);
                           // em desktop fornece main() que invoca SDL_main
#endif

#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <filesystem>
#include <string>

using namespace vygo;

namespace
{

// ------------------------------------------------------------- estado global

struct EditorApp
{
    vrt::Runtime*     runtime = nullptr;
    ved::Editor       editor;
    ved::EditorUI     ui;
    ved::ProjectDesc  project;
    va::AssetManager  assets;
    bool              projectOpen = false;
    bool              imguiReady = false;
    bool              noUI = false; // modo debug: render sem UI
    bool              importDemo = false; // importar fixture na 1ª vez
};

EditorApp g_app;

// --------------------------------------------------------- raio do cursor

/// Converte posição do rato em raio de mundo (câmara orbital).
ved::Ray CursorRay(int mouseX, int mouseY)
{
    using namespace vygo::vc::math;

    vr::RenderSystem* rs = g_app.runtime->Render();
    vo::CameraController& cam = g_app.runtime->EditorCamera();
    if (rs == nullptr) return {};

    const f32 w = static_cast<f32>(rs->Width());
    const f32 h = static_cast<f32>(rs->Height());

    // NDC (Vulkan: Y para baixo já está correto com a projeção com flip)
    const f32 ndcX = (static_cast<f32>(mouseX) / w) * 2.0f - 1.0f;
    const f32 ndcY = (static_cast<f32>(mouseY) / h) * 2.0f - 1.0f;

    const Mat4 viewProj = cam.ProjectionMatrix(rs->Aspect()) * cam.ViewMatrix();
    const Mat4 invVP = Mat4::Inverse(viewProj);

    // dois pontos em clip space (near/far em NDC z=0/1 — profundidade Vulkan)
    const Vec4 nearPt = invVP * Vec4(ndcX, ndcY, 0.0f, 1.0f);
    const Vec4 farPt  = invVP * Vec4(ndcX, ndcY, 1.0f, 1.0f);

    Vec3 p0{nearPt.x / nearPt.w, nearPt.y / nearPt.w, nearPt.z / nearPt.w};
    Vec3 p1{farPt.x / farPt.w, farPt.y / farPt.w, farPt.z / farPt.w};

    ved::Ray ray;
    ray.origin = p0;
    ray.dir = (p1 - p0).Normalized();
    return ray;
}

// -------------------------------------------------------------- overlay UI

#ifndef VYGO_EDITOR_FIXTURES
#define VYGO_EDITOR_FIXTURES "tests/fixtures/generated"
#endif

#if defined(VYGO_PLATFORM_SDL3) && defined(VYGO_WITH_EDITOR)

void OverlayImGui(void*, VkCommandBuffer cmd)
{
    if (!g_app.noUI)
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
}

/// Callback do painel Assets: importa (ou reimporta) o caminho pedido.
bool EditorImportCallback(void*, const std::string& path)
{
    va::AssetResult r = g_app.assets.ImportModel(path);
    if (!r.ok)
        std::fprintf(stderr, "import %s: %s\n", path.c_str(),
                     r.message.c_str());
    return r.ok;
}

/// Encaminha eventos SDL ao ImGui (hook cru da plataforma).
bool EditorSDLEventHook(void*, const void* sdlEvent)
{
    return ImGui_ImplSDL3_ProcessEvent(static_cast<const SDL_Event*>(sdlEvent));
}

/// Frame do editor: UI + gizmos + input. Chamado pelo hook do runtime.
void EditorFrameHook(void*)
{
    ImGuiIO& io = ImGui::GetIO();

    // backends: novo frame (na ordem documentada do ImGui)
    if (g_app.imguiReady)
    {
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
    }

    // ---- gizmos: raio do cursor sobre o viewport
    vr::RenderSystem* rs = g_app.runtime->Render();
    ved::EditorState& st = const_cast<ved::EditorState&>(g_app.editor.State());

    if (rs != nullptr)
    {
        float mx = 0.0f, my = 0.0f;
        SDL_GetMouseState(&mx, &my);
        const ved::Ray ray = CursorRay(static_cast<int>(mx), static_cast<int>(my));

        // drag ativo?
        if (g_app.editor.State().gizmoDragging)
        {
            g_app.editor.UpdateGizmoDrag(ray);
            if (!io.MouseDown[0]) g_app.editor.EndGizmoDrag();
        }
        else
        {
            g_app.editor.UpdateGizmoHover(ray);

            // clique no viewport (não sobre UI): picking de objeto/gizmo
            if (ImGui::IsMouseClicked(0) && !io.WantCaptureMouse)
            {
                if (!g_app.editor.BeginGizmoDrag(ray))
                {
                    // picking de objeto
                    const vc::ObjectId hit = g_app.editor.PickObject(ray);
                    if (hit != vc::kInvalidObjectId) g_app.editor.Select(hit);
                }
            }
        }

        // atalhos de ferramenta
        if (!io.WantCaptureKeyboard)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Q)) g_app.editor.SetTool(ved::Tool::Select);
            if (ImGui::IsKeyPressed(ImGuiKey_W)) g_app.editor.SetTool(ved::Tool::Move);
            if (ImGui::IsKeyPressed(ImGuiKey_E)) g_app.editor.SetTool(ved::Tool::Rotate);
            if (ImGui::IsKeyPressed(ImGuiKey_R)) g_app.editor.SetTool(ved::Tool::Scale);
            if (ImGui::IsKeyPressed(ImGuiKey_Z) && io.KeyCtrl)
            {
                // undo estrutural primeiro; transformações como fallback
                if (g_app.editor.UndoStruct() == 0) g_app.editor.Undo();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Y) && io.KeyCtrl)
            {
                if (g_app.editor.RedoStruct() == 0) g_app.editor.Redo();
            }
            if (ImGui::IsKeyPressed(ImGuiKey_G))
                g_app.editor.SetSpace(st.space == ved::GizmoSpace::Global
                                          ? ved::GizmoSpace::Local
                                          : ved::GizmoSpace::Global);
        }

        // cancelar drag (Esc)
        if (st.gizmoDragging && ImGui::IsKeyPressed(ImGuiKey_Escape))
            g_app.editor.EndGizmoDrag(); // TODO: restaurar estado inicial exato
    }

    // ---- atualizar linhas de gizmo no SceneRenderer
    if (rs != nullptr && g_app.runtime->SceneRenderer() != nullptr)
    {
        auto& gizmos = g_app.runtime->SceneRenderer()->gizmos;
        gizmos.Clear();
        const vo::CameraController& cam = g_app.runtime->EditorCamera();
        for (const auto& line : g_app.editor.BuildGizmoLines(cam.EyePosition()))
            gizmos.AddWorldLine(line.a, line.b, line.color);
    }

    // ---- desenhar a UI
    if (!g_app.noUI)
    {
        g_app.ui.UpdateLayout(rs ? rs->Width() : 1280);
        ImGui::NewFrame();
        g_app.ui.Draw();
        ImGui::EndFrame();
        ImGui::Render();
    }
}

#endif // VYGO_PLATFORM_SDL3 && VYGO_WITH_EDITOR

// ------------------------------------------------------------- screenshot

bool SaveScreenshot(const std::string& path)
{
    vr::RenderSystem* rs = g_app.runtime->Render();
    if (rs == nullptr) return false;

    const std::vector<u8> px = rs->ReadbackSwapchainPixels();
    if (px.empty()) return false;

    const u32 w = rs->Width();
    const u32 h = rs->Height();

    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) return false;
    std::fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (u32 y = 0; y < h; ++y)
        for (u32 x = 0; x < w; ++x)
        {
            const usize i = (static_cast<usize>(y) * w + x) * 4;
            // swapchain B8G8R8A8: trocar R e B para RGB do PPM
            std::fputc(px[i + 2], f); std::fputc(px[i + 1], f); std::fputc(px[i], f);
        }
    std::fclose(f);
    return true;
}

} // namespace

// --------------------------------------------- diagnóstico 5B.6 (logger)
// O logger antigo passava a string crua ao AndroidLog: %s/%d apareciam
// literais no logcat. Aqui a linha é formatada com vsnprintf antes de sair
// para stderr e para o logcat (tag VYGO). Em falha crítica, o Android mostra
// uma SDL_ShowSimpleMessageBox com o diagnóstico em vez de fechar a seco.
namespace
{
void VYGOStageEmit(const std::string& line);

#if defined(VYGO_ANDROID)
void VYGOStageEmit(const std::string& line)
{
    std::fprintf(stderr, "[VYGO] %s\n", line.c_str());
    std::fflush(stderr);
    vygo::vp::AndroidLog(line.c_str());
}

void VYGOFatalBox(const char* title, const std::string& body)
{
    std::string msg = body;
    if (msg.size() > 1800) msg.resize(1800);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, msg.c_str(), nullptr);
}

std::string VYGODiagSummary(vrt::Runtime& rt)
{
    std::string out;
    if (const vygo::vd::RingBufferSink* ring = rt.Diag().Ring())
    {
        for (const vygo::vd::Record& rec : ring->Records())
        {
            if (rec.severity < vygo::vd::Severity::Error) continue;
            out += std::string(vygo::vd::ToString(rec.severity)) + " " +
                   rec.code.ToString() + ": " + rec.message;
            if (!rec.detail.empty()) out += " [" + rec.detail + "]";
            out += "\n";
        }
    }
    if (out.empty()) out = rt.StatusReport();
    return out;
}
#else
void VYGOStageEmit(const std::string& line)
{
    std::fprintf(stderr, "[VYGO] %s\n", line.c_str());
    std::fflush(stderr);
}

void VYGOFatalBox(const char*, const std::string&) {}

std::string VYGODiagSummary(vrt::Runtime& rt)
{
    return rt.StatusReport();
}
#endif

void VYGOStagePrint(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char buf[2048];
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    VYGOStageEmit(std::string(buf));
}
} // namespace

#define VYGO_STAGE(msg, ...) VYGOStagePrint((msg), ##__VA_ARGS__)

// --------------------------------------------------------------------- main

#if defined(VYGO_PLATFORM_SDL3) && defined(VYGO_WITH_EDITOR)

/// Corpo partilhado desktop/Android (5B). Devolve exit code.
static int VygoEditorRun(const std::string& projectArg, int frames,
                         const char* screenshotOutArg, bool noUI)
{
    std::string projectDir = projectArg;
    std::string screenshotOut = screenshotOutArg ? screenshotOutArg : "";

    // 5B.7 (reabertura da Activity no mesmo processo): o SDL_main pode correr
    // DUAS vezes no mesmo processo (Activity recriada sem matar o processo).
    // g_app é estático e sobrevive à 1.ª sessão — repor os flags que só são
    // válidos dentro de uma sessão. Sem isto, a 2.ª sessão arrancava com
    // imguiReady=true antes de recriar o contexto (crash ImGui) e
    // projectOpen de um projeto já fechado.
    g_app.imguiReady = false;
    g_app.projectOpen = false;
    g_app.noUI = noUI;
    g_app.importDemo = false;
    g_app.runtime = nullptr; // o anterior já foi destruído no fim da 1.ª sessão

    // ---- runtime (janela + Vulkan + cena + câmara)
    vrt::RuntimeDesc desc;
    desc.platform.appName     = "VYGO Editor";
    desc.platform.windowTitle = "VYGO Engine — Editor 3D";
    desc.platform.wantWindow  = true;
#if defined(VYGO_ANDROID)
    // Android: a SDL usa as dimensões da janela nativa; estes são só
    // defaults se nada existir (landscape)
    desc.platform.windowWidth  = 1280;
    desc.platform.windowHeight = 720;
#else
    desc.platform.windowWidth  = 1560;
    desc.platform.windowHeight = 860;
#endif
    desc.renderer.appName      = "VYGO Editor";
    desc.maxFrames = frames;

    VYGO_STAGE("VYGO_BOOT_005 Inicializar runtime (SDL3+Vulkan)");
    vrt::Runtime runtime;
    if (!runtime.Initialize(desc))
    {
        const std::string diag = VYGODiagSummary(runtime);
        VYGO_STAGE("FALHA CRITICA: runtime.Initialize() — diagnostico:\n%s",
                   diag.c_str());
        std::fprintf(stderr, "VYGO Editor: inicializacao falhou\n%s\n",
                     diag.c_str());
        VYGOFatalBox("VYGO: inicializacao falhou", diag);
        runtime.Shutdown();
        return 1;
    }
    g_app.runtime = &runtime;
    std::printf("%s", runtime.StatusReport().c_str());
    {
        const std::string st = runtime.StatusReport();
        VYGO_STAGE("runtime pronto. %s", st.c_str());
    }

    vr::RenderSystem* rs = runtime.Render();
    if (rs == nullptr)
    {
        // 5B.6: diagnóstico Vulkan explícito (estado + notas + detalhes do hub)
        // e diálogo em Android em vez de fecho silencioso (exit 2).
        std::string diag = "Estado Vulkan: " + runtime.Renderer().DescribeState() + "\n";
        for (const std::string& note : runtime.Renderer().Trace().notes)
            diag += "- " + note + "\n";
        diag += VYGODiagSummary(runtime);
        VYGO_STAGE("FALHA CRITICA: sem Vulkan/surface — diagnostico:\n%s",
                   diag.c_str());
        std::fprintf(stderr, "VYGO Editor: sem Vulkan — impossivel editar\n%s\n",
                     diag.c_str());
        VYGOFatalBox("VYGO: sem Vulkan/superfície", diag);
        runtime.Shutdown();
        return 2;
    }
    VYGO_STAGE("VYGO_BOOT_007 Vulkan ativo: render system pronto (swapchain ok)");

    // ---- editor core + UI
    g_app.editor.BindScene(&runtime.Scene());
    g_app.ui.Bind(&g_app.editor, &runtime.Scene());
#if defined(VYGO_ANDROID)
    // 5B: modo touch — gizmos 1.8x, alvos maiores, sem dependência de rato
    g_app.editor.SetTouchMode(true);
    g_app.editor.SnapMut().positionStep = 0.25f; // dedos > precisão
#endif

    // ---- projeto: abre ou cria (default ./VYGOProject)
    if (projectDir.empty()) projectDir = "VYGOProject";
    VYGO_STAGE("abrindo projeto: %s", projectDir.c_str());
    ved::ProjectError pe = ved::ProjectManager::Open(projectDir, &g_app.project);
    if (!pe.ok)
    {
        std::printf("projeto novo em %s...\n", projectDir.c_str());
        pe = ved::ProjectManager::Create(projectDir, "MeuProjeto", &g_app.project);
        if (!pe.ok)
        {
            // 5B.1: caminho não gravável (causa clássica: fallback
            // /sdcard em scoped storage). Logcat explícito + saída 3.
            const std::string diag = "projeto: " + projectDir + "\n" + pe.message;
            VYGO_STAGE("FALHA CRITICA: criar projeto em '%s': %s",
                       projectDir.c_str(), pe.message.c_str());
            std::fprintf(stderr, "falha ao criar projeto: %s\n", pe.message.c_str());
            VYGOFatalBox("VYGO: projeto indisponível", diag);
            runtime.Shutdown();
            return 3;
        }
        VYGO_STAGE("projeto criado: %s", projectDir.c_str());
    }
    else VYGO_STAGE("projeto aberto: %s", projectDir.c_str());
    g_app.projectOpen = true;

    // ---- assets (M4): gestor ligado à raiz do projeto
    g_app.assets.BindProject(projectDir, nullptr);

    // ligar o pipeline de assets ao renderer da cena
    if (vr::SceneRenderer* sr = runtime.SceneRenderer(); sr != nullptr)
    {
        sr->BindAssets(&g_app.assets);
        sr->textures.Initialize(rs);
        g_app.ui.BindAssets(&g_app.assets, sr);
        g_app.ui.SetImportCallback(nullptr, EditorImportCallback);
        g_app.ui.BindDiagnostics(&runtime.Diag());
    }

    // cópia da fixture de demonstração para o projeto (1ª execução)
    {
        std::error_code ec;
        std::filesystem::create_directories(
            projectDir + "/Assets/Imported", ec);
#if defined(VYGO_ANDROID)
        // 5B.1: fixtures EMBUTIDAS no binário (o APK não empacota
        // tests/fixtures): extraídas para o projeto na 1ª execução.
        VYGO_STAGE("extraindo fixtures embutidas para o projeto");
        for (const vygo::vp::EmbeddedFixture* fx =
                 vygo::vp::kEmbeddedFixtures; fx->name != nullptr; ++fx)
        {
            const std::string dst = projectDir + "/Assets/Imported/" + fx->name;
            if (std::filesystem::exists(dst, ec)) continue;
            std::FILE* out = std::fopen(dst.c_str(), "wb");
            if (out == nullptr)
            {
                VYGO_STAGE("aviso: nao foi possivel extrair %s", fx->name);
                continue;
            }
            std::fwrite(fx->data, 1, fx->size, out);
            std::fclose(out);
        }
#else
        for (const char* f : {"duas_caixas.gltf", "duas_caixas.bin",
                              "duas_caixas.glb", "checker.png"})
        {
            const std::string src =
                std::string(VYGO_EDITOR_FIXTURES) + "/" + f;
            const std::string dst = projectDir + "/Assets/Imported/" + f;
            if (!std::filesystem::exists(dst, ec) &&
                std::filesystem::exists(src, ec))
                std::filesystem::copy_file(src, dst,
                    std::filesystem::copy_options::overwrite_existing, ec);
        }
#endif
        // importa a fixture (a partir da 2ª sessão o .gltf reimporta igual)
        va::AssetResult ir = g_app.assets.ImportModel(
            "Assets/Imported/duas_caixas.glb");
        if (ir.ok)
        {
            std::printf("asset demo importado: Assets/Imported/duas_caixas.glb\n");
            VYGO_STAGE("asset demo importado com sucesso");
        }
        else
        {
            std::printf("asset demo: %s\n", ir.message.c_str());
            VYGO_STAGE("aviso: asset demo nao importado: %s", ir.message.c_str());
        }
    }

    // cena inicial do projeto -> runtime; se vazia, cria conteúdo de arranque
    {
        const std::string scenePath =
            ved::ProjectManager::ResolvePath(g_app.project,
                                             "Scenes/Main.vscene");
        ved::SerializeStats stats;
        ved::SerializeError se =
            ved::SceneSerializer::Load(runtime.Scene(), scenePath, &stats);
        if (se.ok && stats.objectCount > 0)
        {
            std::printf("cena carregada: %u objetos\n", stats.objectCount);
        }
        else
        {
            if (!se.ok)
                std::printf("cena inicial invalida (%s) — comecando limpa\n",
                            se.message.c_str());
            else
                std::printf("cena inicial vazia — criando conteudo de arranque\n");

            runtime.Scene().Clear();
            // conteúdo de demonstração (cubo + filhos + câmara)
            const vc::ObjectId cubeId =
                g_app.editor.CreateObject("Cubo", true);

            // asset demo (M4): instanciar o modelo importado na cena
            if (va::AssetHandle ah = g_app.assets.Find(
                    "Assets/Imported/duas_caixas.glb"); ah.IsValid())
            {
                if (std::shared_ptr<va::ImportedModel> mdl =
                        g_app.assets.Get(ah))
                {
                    const vc::ObjectId rootId =
                        ved::EditorUI::InstantiateModelToScene(
                            &runtime.Scene(), &g_app.editor, mdl,
                            "Assets/Imported/duas_caixas.glb");
                    if (rootId != vc::kInvalidObjectId)
                        std::printf("asset demo instanciado na cena (raiz id %u)\n",
                                    rootId.index);
                }
            }
            if (vo::VObject* cube = runtime.Scene().Find(cubeId))
            {
                cube->GetTransform()->position = {0.0f, 0.5f, 0.0f};
                cube->GetTransform()->scale = {1.2f, 1.2f, 1.2f};
            }
            const vc::ObjectId childId =
                runtime.Scene().CreateChild(cubeId, "Filho");
            if (vo::VObject* child = runtime.Scene().Find(childId))
            {
                child->GetTransform()->position = {2.0f, 0.0f, 0.0f};
                child->AddComponent<vo::VMeshRenderer>()->meshName = "cube";
            }
            const vc::ObjectId camId =
                runtime.Scene().CreateObject("MainCamera");
            if (vo::VObject* cam = runtime.Scene().Find(camId))
            {
                cam->AddComponent<vo::VCamera>();
                runtime.Scene().SetActiveCamera(camId);
            }

            // 5A.4: luz solar direcional na cena de arranque (PBR dinâmico)
            const vc::ObjectId sunId =
                runtime.Scene().CreateObject("Sun");
            if (vo::VObject* sun = runtime.Scene().Find(sunId))
            {
                auto* l = sun->AddComponent<vo::VLight>();
                if (l != nullptr)
                {
                    l->type = 0; // directional
                    l->intensity = 1.1f;
                    l->localDirection = {0.45f, -0.8f, -0.4f};
                }
            }
            g_app.editor.Select(cubeId);
        }
    }

    // ---- ImGui: contexto + tema + backends SDL3/Vulkan
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr; // sem persistir layout (determinístico p/ CI)

    ved::EditorUI_InitTheme();

    ImGui_ImplSDL3_InitForVulkan(static_cast<SDL_Window*>(
        runtime.Platform()->NativeWindow().handle));
    ImGui_ImplVulkan_InitInfo initInfo{};
    initInfo.ApiVersion = VK_API_VERSION_1_1;
    initInfo.Instance = runtime.Renderer().Instance();
    initInfo.PhysicalDevice = runtime.Renderer().PhysicalDevice().handle;
    initInfo.Device = rs->Device();
    initInfo.QueueFamily = rs->GraphicsQueueFamily();
    initInfo.Queue = rs->GraphicsQueue();
    initInfo.PipelineInfoMain.RenderPass = rs->RenderPass();
    initInfo.MinImageCount = 2;
    // 5B.3: casar com o número real de imagens da swapchain (no Android pode
    // ser minImageCount+1 = 3); valor fixo 2 pode desalinhar os frame
    // buffers do backend Vulkan do ImGui em drivers Adreno/Mali.
    initInfo.ImageCount = (rs->SwapchainImageCount() >= 2)
                              ? rs->SwapchainImageCount() : 2u;
    initInfo.DescriptorPoolSize = 128;
    initInfo.CheckVkResultFn = [](VkResult r) // 5B.2: erros Vulkan do backend
    {                          // deixam de ser silenciosos
        if (r != VK_SUCCESS)
        {
            std::fprintf(stderr, "[VYGO] ImGui-Vulkan erro VkResult=%d\n", (int)r);
            VYGO_STAGE("ImGui-Vulkan: erro VkResult %d", (int)r);
        }
    };
    if (!ImGui_ImplVulkan_Init(&initInfo))
    {
        const std::string diag =
            "ImGui_ImplVulkan_Init falhou (device=" +
            std::string(runtime.Renderer().PhysicalDevice().name) + ").\n" +
            VYGODiagSummary(runtime);
        VYGO_STAGE("FALHA CRITICA: ImGui_ImplVulkan_Init() — diagnostico:\n%s",
                   diag.c_str());
        std::fprintf(stderr, "VYGO Editor: ImGui Vulkan init falhou\n%s\n",
                     diag.c_str());
        VYGOFatalBox("VYGO: interface gráfica falhou", diag);
        runtime.Shutdown();
        return 4;
    }
    g_app.imguiReady = true;
    VYGO_STAGE("VYGO_BOOT_008 ImGui Vulkan pronto");

    // overlay da UI dentro do render pass do runtime
    rs->SetOverlayCallback(nullptr, OverlayImGui);
    g_app.noUI = noUI;

    // hook do frame do editor (UI + gizmos + input)
    runtime.SetEditorHook(nullptr, EditorFrameHook);

    // eventos SDL -> ImGui (antes de PumpEvents do runtime)
    runtime.Platform()->SetRawEventHook(nullptr, EditorSDLEventHook);

    // ---- ciclo principal (o hook do editor corre a UI/gizmos por frame)
    VYGO_STAGE("VYGO_BOOT_010 ciclo principal iniciado (primeiro frame a seguir)");
    const int exitCode = runtime.Run();
    VYGO_STAGE("ciclo principal terminou (exit %d) — encerrando ordenadamente", exitCode);

    // ---- screenshot da ÚLTIMA imagem apresentada (antes de desligar:
    // dispositivo/swapchain ainda vivos; UI já renderizada por cima)
    if (!screenshotOut.empty())
    {
        if (SaveScreenshot(screenshotOut))
            std::printf("screenshot gravado: %s\n", screenshotOut.c_str());
        else
            std::fprintf(stderr, "aviso: screenshot falhou\n");
    }

    // ---- gravar a cena de volta para o projeto (persistir trabalho)
    {
        const std::string scenePath =
            ved::ProjectManager::ResolvePath(g_app.project,
                                             "Scenes/Main.vscene");
        ved::SerializeStats stats;
        const ved::SerializeError se =
            ved::SceneSerializer::Save(runtime.Scene(), scenePath, &stats);
        if (se.ok)
            std::printf("cena gravada: %s (%u objetos, %u componentes)\n",
                        scenePath.c_str(), stats.objectCount,
                        stats.componentCount);
        else
            std::fprintf(stderr, "aviso: falha ao gravar cena: %s\n",
                         se.message.c_str());
    }

    // ---- encerramento (ordem: ImGui -> runtime)
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    g_app.runtime = nullptr; // sessão a terminar: nada aponta para o runtime
    runtime.Shutdown();
    std::printf("VYGO Editor terminado (%d)\n", exitCode);
    return exitCode;
}

// ------------------------------------------------------------------ entry
// desktop: main(); Android: SDL_main() — ambos usam VygoEditorRun().

#ifndef VYGO_ANDROID
int main(int argc, char** argv)
{
    std::string projectDir;
    std::string screenshotOut;
    int frames = -1;
    bool noUI = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--project") == 0 && i + 1 < argc)
            projectDir = argv[++i];
        else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            frames = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc)
            screenshotOut = argv[++i];
        else if (std::strcmp(argv[i], "--no-ui") == 0)
            noUI = true;
    }
    return VygoEditorRun(projectDir, frames,
                         screenshotOut.empty() ? nullptr : screenshotOut.c_str(),
                         noUI);
}

#else // ANDROID (5B): entry pela SDLActivity; raiz gravável via JNI

int main(int argc, char** argv)
{
    (void)argc; (void)argv;
    VYGO_STAGE("VYGO_BOOT_001 SDL_main: arranque VYGO Editor 0.1 (Android)");
    const std::string filesDir = vygo::vp::AndroidFilesDir();
    VYGO_STAGE("pasta de ficheiros: %s", filesDir.c_str());
    const std::string projectDir = filesDir + "/MeuProjeto";
    const int rc = VygoEditorRun(projectDir, /*frames*/ 0,
                                 /*screenshot*/ nullptr, /*noUI*/ false);
    VYGO_STAGE("SDL_main terminou (%d)", rc);
    return rc;
}

#endif // !VYGO_ANDROID

#else // !WITH_EDITOR
static int VygoEditorRun(const std::string&, int, const char*, bool)
{
    std::fprintf(stderr, "VYGO Editor requer VYGO_WITH_EDITOR\n");
    return 1;
}
int main() { return VygoEditorRun("", 0, nullptr, false); }
#endif // VYGO_PLATFORM_SDL3 && VYGO_WITH_EDITOR
