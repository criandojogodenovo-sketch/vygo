// VYGO Engine — runtime/vygo-editor.cpp
// O EDITOR 3D da VYGO (Marco 3): viewport Vulkan + hierarquia + inspector
// + gizmos + projetos/cenas. UI em Dear ImGui (ADR-0008) sobre o runtime
// existente — nenhum renderer paralelo.

#include "VRuntime/Runtime.hpp"
#include "VPlatform/PlatformAndroid.hpp"
#include "VEditor/Editor.hpp"
#include "VEditor/EditorCommands.hpp" // ETAPA 1: camada de comandos partilhada
#include "VEditor/PlayMode.hpp"      // FASE 4 (bloco 4): modo play
#include "VEditor/EditorUI.hpp"
#include "VEditor/SceneSerializer.hpp"
#include "VEditor/ProjectManager.hpp"
#include "VEditor/ColliderDrawing.hpp" // FASE 4 (bloco 3): wireframes
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"
#include "VAssets/AssetManager.hpp"
#include "VRenderer/Geometry.hpp" // FASE 4: triângulos de malhas builtin
#include "VEditor/EditorUI.hpp"
// M6: fonte TTF embutida (Include/VEditor/vygo_editor_font.h, gerada por
// scripts/gen_editor_font.py) — ImGui escalável por DPI
#include "VEditor/vygo_editor_font.h"

#include <nlohmann/json.hpp> // FASE 4: comparação normalizada (playtest)

#if defined(VYGO_PLATFORM_SDL3)
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#if defined(VYGO_ANDROID)
#include "android/vygo_android_fixtures.h" // fixtures embutidas (5B.1)
#include "android/vygo_android_editor_jni.hpp" // ETAPA 2: UI nativa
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
    ved::EditorCommands commands; // ETAPA 1: ações partilhadas ImGui/Android
    ved::EditorUI     ui;
    ved::ProjectDesc  project;
    va::AssetManager  assets;
    bool              projectOpen = false;
    bool              imguiReady = false;
    bool              noUI = false; // modo debug: render sem UI
    bool              importDemo = false; // importar fixture na 1ª vez
    // A3: true desde o ViewportDown até o dedo/rato soltar — só então
    // o tap (up sem arrasto) selecciona/desselecciona
    bool              viewportArmed = false;
    // P3 (alinhamento toque/viewport/raio): rect LÓGICO da viewport
    // LIVRE (sem painéis), em px da janela. Default: janela inteira.
    // Android: a UI nativa comunica o rect (painéis laterais/folha
    // inferior) por nativeSetViewportRect; desktop: o hook ImGui
    // calcula a zona central livre. O raio (ScreenPointToRay) e o
    // ASPECTO da câmara usam ESTE rect — o toque fica alinhado com o
    // que se vê mesmo com painéis abertos.
    struct Rect { float x = 0, y = 0, w = 0, h = 0; } viewportRect;
    bool              viewportRectValid = false;
#if defined(VYGO_ANDROID)
    bool              androidNativeUi = true; // ETAPA 2: Views nativas
#endif
};

EditorApp g_app;

// ETAPA 2 (autosave): app vai para background — gravar a cena AGORA
// (WILL_ENTER_BACKGROUND / onPause). Chamado pelo Runtime quando a
// plataforma o reporta; em Android pode ser a última CPU antes de o
// SO matar o processo ("a cena perdeu-se ao sair").
// FASE5/P5: a jogar já NÃO se salta o autosave — grava a cena de
// ANTES do play (o snapshot do PlayMode), nunca o estado simulado,
// preservando o indicador de alterações. Parado: como sempre.
void EditorBackgroundSave()
{
    if (!g_app.projectOpen) return;
    if (!g_app.commands.BackgroundSave())
        std::fprintf(stderr, "[VYGO] autosave: falha ao gravar cena\n");
    else if (g_app.commands.IsPlaying())
        std::printf("[VYGO] autosave: cena PRE-PLAY gravada (a jogar)\n");
    else
        std::printf("[VYGO] autosave: cena gravada (background)\n");
}

// M7: ferramenta inicial (CLI --tool; evidência de gizmo nos screenshots
// de referência do harness)
ved::Tool g_startTool = ved::Tool::Select;

// Bloco 1 (evidência de teste): --expose N injecta SDL_EVENT_WINDOW_EXPOSED
// no frame N (o MESMO evento que o Android entrega ao voltar do selector
// SAF — o Runtime reage como em dispositivo); --recreate N chama
// RecreateSurface directamente no frame N (o código do ramo Android,
// compilado e corrido em desktop). O E2E da CI valida que o editor
// SOBREVIVE ao restauro e sai limpo (era o fecho ao importar).
int g_exposeFrame = -1;
int g_recreateFrame = -1;
int g_testFrame = 0;
// FASE 4 (bloco 4): --playtest (E2E determinístico do modo play)
bool g_playtest = false;
int g_playtestShot = 0; // 1=shot pedida, 2=capturar
// FASE5 (gizmos): --gizmopick (E2E do alinhamento toque/desenho)
bool g_gizmopick = false;

// --------------------------------------------------------- raio do cursor

/// Converte posição do rato em raio de mundo (câmara orbital).
/// MARCO 6: o input (rato/toque sintético) chega em PONTOS LÓGICOS da
/// janela (SDL_GetMouseState/touch->mouse usam window->w/h). A UI e este
/// raio têm de usar o MESMO espaço — dividir pontos lógicos pelos px
/// físicos da swapchain desviava o raio por ~DPI (2.6x num telemóvel):
/// era a 2.ª causa do "objeto salta ao arrastar" (Android/HiDPI).
/// Delega em ved::ScreenPointToRay (função pura, testável em VTEST).
ved::Ray CursorRay(int mouseX, int mouseY)
{
    vr::RenderSystem* rs = g_app.runtime->Render();
    vo::CameraController& cam = g_app.runtime->EditorCamera();
    if (rs == nullptr) return {};

    // dimensões LÓGICAS da janela (mesmo espaço do input do backend)
    int lw = 0, lh = 0;
    if (g_app.runtime->Platform() != nullptr &&
        g_app.runtime->Platform()->NativeWindow().handle != nullptr)
    {
        SDL_GetWindowSize(static_cast<SDL_Window*>(
            g_app.runtime->Platform()->NativeWindow().handle), &lw, &lh);
    }
    if (lw <= 0 || lh <= 0) { lw = static_cast<int>(rs->Width());
                              lh = static_cast<int>(rs->Height()); }

    // FASE5 (gizmos): o raio usa EXACTAMENTE a projecção com que o
    // RenderOneFrame DESENHOU este frame — Runtime::ComputeViewProj
    // (aspecto da JANELA INTEIRA; câmara da cena em play, orbital em
    // edição). O antigo "rect livre da viewport" desalinhava o toque do
    // desenho: o render desenhava na janela inteira mas o raio nascia
    // do rect com OUTRO aspecto — o gizmo aparecia num sítio e o dedo
    // apanhava outro. Pontos lógicos vs px físicos: o input vem em
    // pontos lógicos e a escala física é uniforme, logo o aspecto é o
    // mesmo e a normalização (px/w, py/h) coincide com a do render.
    const vc::math::Mat4 viewProj = g_app.runtime->ComputeViewProj();
    return ved::ScreenPointToRay(static_cast<f32>(mouseX),
                                 static_cast<f32>(mouseY),
                                 static_cast<f32>(lw), static_cast<f32>(lh),
                                 viewProj);
}

/// FASE5 (gizmos): injeta no editor o contexto de ecrã do toque — a
/// MESMA projecção do desenho (ComputeViewProj), dimensões lógicas da
/// janela, pixel do input actual e tolerância dp->px pela densidade
/// (desktop: escala 1 == 1dp por px lógico; Android: display scale).
void PushTouchPickContext(f32 px, f32 py)
{
    if (g_app.runtime == nullptr) return;
    vr::RenderSystem* rs = g_app.runtime->Render();
    if (rs == nullptr) return;
    int lw = 0, lh = 0;
    if (g_app.runtime->Platform() != nullptr &&
        g_app.runtime->Platform()->NativeWindow().handle != nullptr)
    {
        SDL_GetWindowSize(static_cast<SDL_Window*>(
            g_app.runtime->Platform()->NativeWindow().handle), &lw, &lh);
    }
    if (lw <= 0 || lh <= 0) { lw = static_cast<int>(rs->Width());
                              lh = static_cast<int>(rs->Height()); }
    ved::ScreenPick ctx;
    ctx.viewProj = g_app.runtime->ComputeViewProj();
    ctx.viewW = static_cast<f32>(lw);
    ctx.viewH = static_cast<f32>(lh);
    ctx.px = px;
    ctx.py = py;
    // densidade: SDL display scale (1.0 desktop; ~2.75 telemóvel)
    f32 dpi = 1.0f;
    if (SDL_Window* win = static_cast<SDL_Window*>(
            g_app.runtime->Platform()->NativeWindow().handle))
    {
        dpi = SDL_GetWindowDisplayScale(win);
        if (dpi <= 0.0f) dpi = 1.0f;
    }
    ctx.tolPx = g_app.editor.GetGizmo().Style().touchPickDp * dpi;
    g_app.editor.SetTouchPick(ctx);
}

// -------------------------------------------------------------- overlay UI

// FASE 4 (bloco 3): provider de meia-largura de malhas para o wireframe
// dos colisores de malha (delega no Editor — provider do AssetManager).
vc::math::Vec3 EditorMeshExtents(void* user, const std::string& meshName)
{
    return static_cast<ved::Editor*>(user)->MeshHalfExtentsFor(meshName);
}

// FASE 4: meia-largura LOCAL de uma malha por nome (picking de bounds
// REAIS, caixa implícita no play e wireframe de colisores de malha).
// Builtin: tamanhos conhecidos; importados: bounds do MeshData.
vc::math::Vec3 AssetMeshExtents(void* user, const std::string& meshName)
{
    const auto* am = static_cast<va::AssetManager*>(user);
    // ETAPA 3: builtins conhecidos (mesma geometria do Geometry.cpp)
    if (meshName == "capsule") return {0.25f, 0.5f, 0.25f};
    if (meshName == "plane")   return {0.5f, 0.02f, 0.5f};
    if (meshName == "torus")   return {0.5f, 0.15f, 0.5f};
    if (meshName == "cone" || meshName == "cylinder" ||
        meshName == "sphere" || meshName == "cube" ||
        meshName.empty())
        return {0.5f, 0.5f, 0.5f};
    if (am == nullptr) return {0, 0, 0};
    const va::AssetHandle h = am->Find(meshName);
    if (!h.IsValid()) return {0, 0, 0}; // fallback builtin
    if (std::shared_ptr<va::ImportedModel> m = am->Get(h))
    {
        if (!m->data.mesh.bounds.IsValid()) return {0, 0, 0};
        const vc::math::Vec3 he =
            (m->data.mesh.bounds.max - m->data.mesh.bounds.min) * 0.5f;
        // degenerado (plano/linha): garantir espessura mínima
        return {std::max(he.x, 0.05f), std::max(he.y, 0.05f),
                std::max(he.z, 0.05f)};
    }
    return {0, 0, 0};
}

// FASE 4 (bloco 4): triângulos de uma malha p/ colisor de malha (estático).
// Builtins: a MESMA geometria que o renderer desenha. Importados: o
// MeshData do AssetManager (posições + índices, espaço local do asset).
bool EditorMeshTriangles(void* user, const std::string& meshName,
                         std::vector<f32>* out)
{
    if (out == nullptr) return false;
    out->clear();
    const auto emitPNU = [&](const vr::MeshPNU& mesh)
    {
        out->reserve(mesh.indices.size() * 9);
        for (u32 idx : mesh.indices)
        {
            const vr::VertexPNU& v = mesh.vertices[idx];
            out->push_back(v.x); out->push_back(v.y); out->push_back(v.z);
        }
    };
    if (meshName == "cube") { emitPNU(vr::MakeCubePNU()); return true; }
    if (meshName == "sphere") { emitPNU(vr::MakeSpherePNU()); return true; }
    if (meshName == "capsule") { emitPNU(vr::MakeCapsulePNU()); return true; }
    if (meshName == "plane") { emitPNU(vr::MakePlanePNU()); return true; }
    if (meshName == "cylinder") { emitPNU(vr::MakeCylinderPNU()); return true; }
    if (meshName == "cone") { emitPNU(vr::MakeConePNU()); return true; }
    if (meshName == "torus") { emitPNU(vr::MakeTorusPNU()); return true; }

    auto* am = static_cast<va::AssetManager*>(user);
    if (am == nullptr) return false;
    const va::AssetHandle h = am->Find(meshName);
    if (!h.IsValid()) return false;
    const std::shared_ptr<va::ImportedModel> model = am->Get(h);
    if (model == nullptr) return false;
    const va::MeshData& md = model->data.mesh;
    if (md.positions.empty() || md.indices.empty()) return false;
    out->reserve(md.indices.size() * 9);
    for (u32 idx : md.indices)
    {
        const usize p = static_cast<usize>(idx) * 3;
        if (p + 2 >= md.positions.size()) return false;
        out->push_back(md.positions[p]);
        out->push_back(md.positions[p + 1]);
        out->push_back(md.positions[p + 2]);
    }
    return true;
}

// FASE 4 (bloco 3): wireframes dos V-Collisions no viewport — PARTILHADO
// Android/desktop (desenhado pelo hook, antes do ramo Android). Regras:
// roxo normal; trigger amarelo; seleccionado roxo claro + GROSSO (na
// camada overlay dos gizmos); escondível (EditorState::showColliders).
// No MODO JOGO não se desenham (invisíveis no jogo).
void DrawSceneColliders()
{
    if (g_app.runtime == nullptr || g_app.runtime->SceneRenderer() == nullptr)
        return;
    if (!g_app.editor.CollidersVisible()) return;

    vr::SceneRenderer* sr = g_app.runtime->SceneRenderer();
    auto& normal = sr->colliders;
    auto& overlay = sr->gizmos; // seleccionado => grosso, por cima
    const ved::EditorState& st = g_app.editor.State();
    g_app.runtime->Scene().ForEach([&](vo::VObject* obj)
    {
        const auto* col = obj->FindComponent<vo::VCollider>();
        if (col == nullptr || !col->Enabled()) return;
        ved::BuildColliderWire(*obj, *col, st.selected == obj->Id(),
                               &normal, &overlay,
                               static_cast<void*>(&g_app.editor),
                               EditorMeshExtents);
    });
}


#ifndef VYGO_EDITOR_FIXTURES
#define VYGO_EDITOR_FIXTURES "tests/fixtures/generated"
#endif

#if defined(VYGO_PLATFORM_SDL3) && defined(VYGO_WITH_EDITOR)

void OverlayImGui(void*, VkCommandBuffer cmd)
{
    if (g_app.noUI) return;
    ImDrawData* dd = ImGui::GetDrawData();
    if (dd == nullptr || !dd->Valid) return;

    // T3: pré-rotação da UI (fallback: surface sem IDENTITY). O backend
    // ImGui Vulkan projeta com DisplaySize (espaço lógico). Rodamos os
    // VÉRTICES e CLIP-RECTS em CPU para o espaço do buffer (rodado) —
    // a UI aparece direita no ecrã. IDENTITY: nada muda (custo zero).
    vr::RenderSystem* rs = g_app.runtime ? g_app.runtime->Render() : nullptr;
    if (rs != nullptr && rs->FramePreRotated() && dd->CmdListsCount > 0)
    {
        const VkSurfaceTransformFlagBitsKHR t = rs->FrameTransform();
        const f32 w = static_cast<f32>(dd->DisplaySize.x);
        const f32 h = static_cast<f32>(dd->DisplaySize.y);
        // rotação de UM PONTO (px lógicos topo-esquerda Y-para-baixo ->
        // px do buffer): igual ao MapBufferToContent INVERSO
        // (conteúdo->buffer). Derivado de NdcRotation (ver RenderSystem).
        const auto rot = [t, w, h](f32 x, f32 y,
                                   f32* ox, f32* oy) 
        {
            switch (t)
            {
            case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR:
                *ox = h - y; *oy = x;       break;  // buffer: W_b=h, H_b=w
            case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR:
                *ox = w - x; *oy = h - y;   break;
            case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR:
                *ox = y; *oy = w - x;       break;
            default: *ox = x; *oy = y;      break;
            }
        };
        for (int n = 0; n < dd->CmdListsCount; ++n)
        {
            ImDrawList* dl = dd->CmdLists[n];
            for (ImDrawVert& v : dl->VtxBuffer)
            {
                f32 rx, ry;
                rot(v.pos.x, v.pos.y, &rx, &ry);
                v.pos.x = rx; v.pos.y = ry;
            }
            for (ImDrawCmd& c : dl->CmdBuffer)
            {
                f32 x0, y0, x1, y1;
                rot(c.ClipRect.x, c.ClipRect.y, &x0, &y0);
                rot(c.ClipRect.z, c.ClipRect.w, &x1, &y1);
                c.ClipRect.x = std::min(x0, x1);
                c.ClipRect.y = std::min(y0, y1);
                c.ClipRect.z = std::max(x0, x1);
                c.ClipRect.w = std::max(y0, y1);
            }
        }
        // o backend lê DisplaySize para a ortho e para o scissor do
        // fb: trocar para o espaço do BUFFER (já rodado)
        dd->DisplaySize.x = static_cast<float>(
            (t == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ||
             t == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR) ? h : w);
        dd->DisplaySize.y = static_cast<float>(
            (t == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ||
             t == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR) ? w : h);
    }

    ImGui_ImplVulkan_RenderDrawData(dd, cmd);
}

/// Callback do painel Assets: importa (ou reimporta) o caminho pedido.
/// Bloco 3: a rota é por extensão — modelos (.glb/.gltf) pelo pipeline
/// V3D, imagens/áudio pelo ImportAsset (mesma via do SAF Android).
bool EditorImportCallback(void*, const std::string& path)
{
    const std::string ext = path.size() > 4
        ? path.substr(path.find_last_of('.') ) : path;
    const bool isModel = ext == ".glb" || ext == ".gltf";
    const bool isImgAud = ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
                          ext == ".ogg" || ext == ".wav";
    if (isImgAud)
    {
        va::AssetResult r = g_app.assets.ImportAsset(path);
        if (!r.ok)
            std::fprintf(stderr, "import %s: %s\n", path.c_str(),
                          r.message.c_str());
        return r.ok;
    }
    va::AssetResult r = g_app.assets.ImportModel(isModel ? path : "");
    if (!r.ok)
        std::fprintf(stderr, "import %s: %s\n", path.c_str(),
                     r.message.c_str());
    return r.ok;
}

/// Encaminha eventos SDL ao ImGui (hook cru da plataforma).
/// M9/A2 POLÍTICA DE CONSUMO: o ImGui consome MOUSE_*/KEY_*/TEXT (retorna
/// true → a plataforma não os processa). Os FINGER_* NÃO são consumidos
/// aqui (o backend ImGui não os usa): seguem para a plataforma, que
/// mantém o mapa dedo→slot denso com deltas — a emulação de rato por
/// dedo (PlatformSDL3) é a única fonte do cursor para UI E viewport.
bool EditorSDLEventHook(void*, const void* sdlEvent)
{
    SDL_Event* e = static_cast<SDL_Event*>(const_cast<void*>(sdlEvent));
    // dedos: deixar passar (política M9/A2) — processados no backend
    if (e->type == SDL_EVENT_FINGER_DOWN ||
        e->type == SDL_EVENT_FINGER_MOTION ||
        e->type == SDL_EVENT_FINGER_UP ||
        e->type == SDL_EVENT_FINGER_CANCELED)
        return false;

    // T3: coerência do TOQUE com o que se VÊ. Em pré-rotação (fallback
    // sem IDENTITY) o input chega no espaço do BUFFER; a UI/cena vivem
    // no espaço LÓGICO. Remapeamos AS COORDENADAS do evento antes de
    // qualquer consumidor (ImGui e plataforma recebem o mesmo valor —
    // sem duplicação nem dessincronização). IDENTITY: custo zero.
    if (g_app.runtime != nullptr)
    {
        vr::RenderSystem* rs = g_app.runtime->Render();
        if (rs != nullptr && rs->FramePreRotated())
        {
            int bw = 0, bh = 0;
            if (SDL_Window* win = static_cast<SDL_Window*>(
                    g_app.runtime->Platform()->NativeWindow().handle))
            {
                SDL_GetWindowSizeInPixels(win, &bw, &bh);
            }
            if (bw > 0 && bh > 0)
            {
                const auto map = [&](f32& x, f32& y)
                {
                    f32 ox, oy;
                    vr::RenderSystem::MapBufferToContent(
                        rs->FrameTransform(), static_cast<u32>(bw),
                        static_cast<u32>(bh), x, y, &ox, &oy);
                    x = ox; y = oy;
                };
                switch (e->type)
                {
                case SDL_EVENT_MOUSE_MOTION:  map(e->motion.x, e->motion.y); break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_UP:
                    map(e->button.x, e->button.y); break;
                default: break; // FINGER já saiu acima; teclado não tem pos
                }
            }
        }
    }
    return ImGui_ImplSDL3_ProcessEvent(e);
}

/// Frame do editor: UI + gizmos + input. Chamado pelo hook do runtime.
/// MARCO 6 — ordem e arbitragem:
///   1. NewFrame dos backends (antes de consultar WantCaptureMouse —
///      sem isto o estado ficava um frame atrasado);
///   2. o input pertence à UI? => câmara suprimida;
///   3. drag ativo? => câmara suprimida (o mesmo dedo nunca manipula E
///      orbita: era a causa do "cubo salta ao arrastar");
///   4. fora da UI: hover de gizmo; clique = seleciona (nunca transforma);
///   5. ViewportUp termina a operação sem perder a transformação.
void EditorFrameHook(void*)
{
    // ---- B1: injecção de restauro de janela (testes E2E desktop) ----
    // (--expose N / --recreate N; ver comentário no global)
    if (g_exposeFrame >= 0 || g_recreateFrame >= 0)
    {
        if (g_app.runtime != nullptr && g_app.runtime->Platform() != nullptr &&
            g_app.runtime->Platform()->NativeWindow().handle != nullptr)
        {
            SDL_Window* win = static_cast<SDL_Window*>(
                g_app.runtime->Platform()->NativeWindow().handle);
            if (g_testFrame == g_exposeFrame)
            {
                SDL_Event e{};
                e.type = SDL_EVENT_WINDOW_EXPOSED;
                e.window.windowID = SDL_GetWindowID(win);
                SDL_PushEvent(&e);
                std::printf("[VYGO] B1: EXPOSED injectado no frame %d\n",
                            g_testFrame);
            }
            if (g_testFrame == g_recreateFrame &&
                g_app.runtime->Render() != nullptr)
            {
                vr::RenderSystem* rs = g_app.runtime->Render();
                const bool ok = rs->RecreateSurface(rs->Width(), rs->Height());
                std::printf("[VYGO] B1: RecreateSurface directo (frame %d): %s\n",
                            g_testFrame, ok ? "OK" : "FALHOU (mantida anterior)");
            }
        }
        ++g_testFrame;
    }

    // ---- FASE 4 (bloco 4): MODO PLAY (PARTILHADO Android/desktop) ----
    // 1. em segundo plano (Android onPause / janela minimizada) a
    //    simulação PAUSA — nunca avança às escuras;
    // 2. TickPlay: passo fixo 1/60 (acumulador interno) e sincronização
    //    física -> VTransform; triggers vão ao terminal (VPH-2xx);
    // 3. a câmara de render passa a ser a DA CENA (Runtime override) —
    //    no Stop volta exactamente à câmara orbital do editor.
    if (g_app.commands.IsPlaying())
    {
        if (g_app.runtime->Platform() != nullptr &&
            g_app.runtime->Platform()->Lifecycle() != vp::AppLifecycle::Running &&
            g_app.commands.PlayStateNow() == ved::PlayState::Playing)
        {
            g_app.commands.PausePlay();
        }
        g_app.commands.TickPlay(g_app.runtime->Clock().Frame().delta);
    }
    g_app.runtime->SetPlayCameraOverride(g_app.commands.IsPlaying());

#if defined(VYGO_ANDROID)
    // ETAPA 2: NO Android não se desenha Dear ImGui — a UI é Android
    // Views (EditorUi.java) por cima da viewport. Este hook apenas
    // bombeará a bridge (comandos + snapshot) + input da viewport.
    if (g_app.androidNativeUi)
    {
        vandroid::PumpAndroidUi();

        // P3: rect livre da viewport comunicado pela UI nativa (mudança
        // de painéis) — aplica ao g_app para o CursorRay/aspecto.
        {
            float rx = 0, ry = 0, rw = 0, rh = 0;
            if (vandroid::TakeAndroidViewportRect(&rx, &ry, &rw, &rh))
            {
                g_app.viewportRect = {rx, ry, rw, rh};
                g_app.viewportRectValid = rw > 1.0f && rh > 1.0f;
            }
        }

        // import SAF pendente (a Activity copiou o ficheiro para
        // Assets/Imported); importar com a AssetManager no thread SDL
        if (const std::string pend = vandroid::TakePendingImport();
            !pend.empty())
        {
            // P3 (import passo-a-passo): 1-2 vieram do Java (escolha,
            // cópia com nome+tamanho). 3-5 correm AQUI no núcleo:
            // leitura, instanciação na cena e upload à GPU (o upload
            // é lazy — regista-se quando o render o pedir).
            std::printf("[VYGO] IMPORT passo 3/5 leitura+parse: %s\n",
                        pend.c_str());
            va::AssetResult r = g_app.assets.ImportModel(pend);
            if (!r.ok)
            {
                std::fprintf(stderr,
                             "[VYGO] IMPORT passo 3/5 leitura FALHOU: %s\n",
                             r.message.c_str());
            }
            else
            {
                std::printf("[VYGO] IMPORT passo 4/5 instanciação na cena\n");
                if (std::shared_ptr<va::ImportedModel> model =
                     g_app.assets.Get(g_app.assets.Find(pend)))
                {
                // C2: instanciar o modelo NA CENA pela camada partilhada
                // (mesma via do drop de asset no desktop — hierarquia do
                // modelo preservada, VMeshRenderer por node com malha)
                std::vector<vc::math::Vec3> pos, scl;
                std::vector<vc::math::Quat> rot;
                std::vector<std::string> names;
                std::vector<std::vector<usize>> children;
                std::vector<usize> roots;
                std::vector<u8> hasMesh;
                const usize nn = model->scene.nodes.size();
                pos.reserve(nn); rot.reserve(nn); scl.reserve(nn);
                names.reserve(nn); hasMesh.reserve(nn);
                for (usize i = 0; i < nn; ++i)
                {
                    const va::ModelNode& n = model->scene.nodes[i];
                    pos.push_back(n.position);
                    rot.push_back(n.rotation);
                    scl.push_back(n.scale);
                    names.emplace_back(n.name);
                    children.push_back(n.children);
                    hasMesh.push_back(n.meshSubmeshCount > 0 ? 1 : 0);
                }
                for (usize rIdx : model->scene.roots) roots.push_back(rIdx);
                const vc::ObjectId rootId =
                    g_app.commands.InstantiateImportedModel(
                        pend, pos, rot, scl, names, children, roots, hasMesh);
                std::printf("[VYGO] IMPORT passo 4/5 instanciação OK "
                            "(raiz %u, %zu nodes)\n",
                            rootId.Packed(), nn);
                }
            }
            // P4: o MOTIVO chega ao ecrã (toast/terminal) via poll Java
            vandroid::ReportImportResult(r.ok, r.message);
        }

        vr::RenderSystem* rsA = g_app.runtime->Render();
        // FASE 4 (bloco 4): a jogar NÃO se edita — sem gizmos, sem
        // selecção por toque, sem colisores no ecrã (invisíveis no jogo).
        const bool playingA = g_app.commands.IsPlaying();
        // input da viewport: 1 dedo = rato emulado pelo PlatformSDL3
        // (mesmo espaço lógico da UI); toque selecciona, arrasto sobre
        // uma alça do gizmo transforma. A UI Java consome os toques
        // nos painéis (Android Views) — o SDL só vê os da viewport.
        if (rsA != nullptr && !playingA)
        {
            // FASE5 (gizmos): contexto de ecrã (dp) para o picking do
            // toque — MESMA projecção do desenho + pixel do dedo
            float mxA = 0.0f, myA = 0.0f;
            SDL_GetMouseState(&mxA, &myA);
            PushTouchPickContext(mxA, myA);
            float mx = 0.0f, my = 0.0f;
            SDL_GetMouseState(&mx, &my);
            const ved::Ray ray = CursorRay(static_cast<int>(mx),
                                           static_cast<int>(my));
            const vp::InputState& in =
                g_app.runtime->Platform()->Input();
            const bool anyDown =
                SDL_GetMouseState(nullptr, nullptr) != 0;
            const bool downThisFrame = in.mousePressed[static_cast<usize>(
                vp::MouseButton::Left)];

            if (g_app.editor.State().gizmoDragging)
            {
                g_app.editor.UpdateGizmoDrag(ray);
                if (!anyDown) g_app.editor.ViewportUp(); // dedo soltou
            }
            else
            {
                g_app.editor.UpdateGizmoHover(ray);
                if (downThisFrame)
                {
                    // A3: o down tenta agarrar uma alça do gizmo; se
                    // agarrou, é manipulação (nunca tap). Se não, o down
                    // só ARMAZENA o candidato — a selecção acontece no
                    // TAP (up sem arrasto), nunca ao orbitar.
                    // P3: o gizmo tem PRIORIDADE sobre objetos e câmara
                    // (testado primeiro; só falha no gizmo segue o fluxo
                    // de selecção/órbita). O grab é registado no
                    // terminal: alça + ponto tocado (mundo).
                    if (g_app.editor.BeginGizmoDrag(ray))
                    {
                        const auto& st = g_app.editor.State();
                        const char* handleName =
                            st.lastGizmoGrabAxis == 0 ? "eixo X" :
                            st.lastGizmoGrabAxis == 1 ? "eixo Y" :
                            st.lastGizmoGrabAxis == 2 ? "eixo Z" :
                            st.lastGizmoGrabAxis == 3 ? "plano XY" :
                            st.lastGizmoGrabAxis == 4 ? "plano YZ" :
                            st.lastGizmoGrabAxis == 5 ? "plano ZX" :
                            st.lastGizmoGrabAxis == 6 ? "escala uniforme"
                                                       : "?";
                        std::printf(
                            "[VYGO] gizmo: alça %s agarrada — ponto "
                            "(%.2f, %.2f, %.2f)\n",
                            handleName,
                            st.lastGizmoGrabPoint.x,
                            st.lastGizmoGrabPoint.y,
                            st.lastGizmoGrabPoint.z);
                    }
                    else
                    {
                        g_app.editor.ViewportDown(ray);
                        g_app.viewportArmed = true;
                    }
                }
                else if (anyDown)
                {
                    // A3: dedo ainda baixo e a mover => arrasto (câmara
                    // orbita/pan) — marca "não é um tap"
                    if (g_app.viewportArmed)
                        g_app.editor.ViewportMove(ray);
                }
                else if (g_app.viewportArmed)
                {
                    // A3: up sem drag nem arrasto = TAP: selecciona o
                    // objecto tocado ou desselecciona no vazio
                    g_app.editor.ViewportTap(ray);
                    g_app.viewportArmed = false;
                }
            }
        }

        // gizmos do frame (a UI Java não desenha gizmos — o núcleo sim).
        // FASE 4 (bloco 4): no MODO JOGO não há gizmos nem colisores
        // (invisíveis no jogo) — só a cena pela câmara da cena.
        if (rsA != nullptr && g_app.runtime->SceneRenderer() != nullptr &&
            !playingA)
        {
            auto& gizmos = g_app.runtime->SceneRenderer()->gizmos;
            gizmos.Clear();
            const vo::CameraController& cam = g_app.runtime->EditorCamera();
            for (const auto& line :
                 g_app.editor.BuildGizmoLines(cam.EyePosition()))
                gizmos.AddWorldLine(line.a, line.b, line.color);
        }
        // FASE 4 (bloco 3): wireframes dos colisores (depois do
        // Clear() dos gizmos — o seleccionado vive na camada overlay).
        // A jogar ficam invisíveis.
        if (!playingA) DrawSceneColliders();
        // 1 dedo orbita / 2 dedos pan+pinça (PumpCameraInput do Runtime,
        // com os gestos já implementados no PlatformSDL3). Suprimir
        // apenas quando um drag do gizmo está ativo.
        g_app.runtime->SetCameraInputSuppressed(
            g_app.editor.ManipulationActive());
        return;
    }
#endif

    ImGuiIO& io = ImGui::GetIO();

    // backends: novo frame (na ordem documentada do ImGui)
    if (g_app.imguiReady)
    {
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
    }

    vr::RenderSystem* rs = g_app.runtime->Render();
    ved::EditorState& st = const_cast<ved::EditorState&>(g_app.editor.State());

#if defined(VYGO_ANDROID)
    // M7 FIX H: import SAF pendente (a bridge java copiou o ficheiro para
    // Assets/Imported); importar AGORA com a AssetManager — falha controlada
    // (AssetResult::Fail + popup), nunca crash.
    if (const std::string pend = vygo::vp::AndroidTakePendingModelImport();
        !pend.empty())
    {
        std::printf("[VYGO] M7: import SAF pendente: %s\n", pend.c_str());
        va::AssetResult r = g_app.assets.ImportModel(pend);
        if (!r.ok)
            std::fprintf(stderr, "[VYGO] M7: import SAF falhou (controlado): %s\n",
                         r.message.c_str());
    }
#endif

    // sincronizar a ferramenta de navegação da toolbar com o runtime
    // (NavTool da UI -> CamNav do controller; enum espelhado 1:1)
    switch (g_app.ui.NavMode())
    {
        case ved::NavTool::Orbit: g_app.runtime->SetCameraNavMode(vo::CamNav::Orbit); break;
        case ved::NavTool::Pan:   g_app.runtime->SetCameraNavMode(vo::CamNav::Pan);   break;
        case ved::NavTool::Zoom:  g_app.runtime->SetCameraNavMode(vo::CamNav::Zoom);  break;
    }

    // FASE 4 (bloco 4): MODO JOGO — Esc para parar (o separador Edição
    // da UI faz o mesmo); F6 pausa/continua. A jogar não se edita.
    if (g_app.commands.IsPlaying())
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
            g_app.commands.StopPlay();
        if (ImGui::IsKeyPressed(ImGuiKey_F6))
        {
            if (g_app.commands.PlayStateNow() == ved::PlayState::Playing)
                g_app.commands.PausePlay();
            else if (g_app.commands.PlayStateNow() ==
                     ved::PlayState::Paused)
                g_app.commands.ResumePlay();
        }
    }

    if (rs != nullptr && !g_app.commands.IsPlaying())
    {
        // posição em pontos lógicos (mesmo espaço da UI e do CursorRay)
        float mx = 0.0f, my = 0.0f;
        SDL_GetMouseState(&mx, &my);
        const ved::Ray ray = CursorRay(static_cast<int>(mx), static_cast<int>(my));
        // FASE5 (gizmos): contexto de ecrã (dp) para o picking do
        // toque — MESMA projecção do desenho + pixel do cursor
        PushTouchPickContext(mx, my);

        // M6: a UI tem o input (painel/janela tocados)? A câmara fica
        // suprimida — NÃO basta "não clicar": o arrasto sobre um painel
        // era lido como órbita (bug "painéis mexem a viewport").
        const bool uiCaptures = !g_app.noUI &&
            (io.WantCaptureMouse || io.WantCaptureKeyboard);
        g_app.runtime->SetCameraInputSuppressed(
            uiCaptures || g_app.editor.ManipulationActive());

        // M7 FIX F + FASE1/P1.7: teclado virtual Android.
        // - 1 toque num campo abre o teclado (io.WantTextInput sobe com o
        //   foco; DragFloat incluído via WantTextInput do ImGui 1.92);
        // - campo NUMÉRICO (DragFloat/DragVec3 do Inspector) => teclado
        //   NUMÉRICO (SDL_TEXTINPUT_TYPE_NUMBER; Android: inputType
        //   numérico real);
        // - o backend ImGui já faz SDL_SetTextInputArea com a posição do
        //   campo => o teclado NÃO o tapa (a janela desloca/pan).
        {
            SDL_Window* win = static_cast<SDL_Window*>(
                g_app.runtime->Platform()->NativeWindow().handle);
            if (win != nullptr)
            {
                const bool wantNum = ved::EditorUI::NumericFieldActive();
                if (io.WantTextInput && !SDL_TextInputActive(win))
                {
                    SDL_PropertiesID props = SDL_CreateProperties();
                    SDL_SetPointerProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER,
                        (void*)(intptr_t)(wantNum
                            ? SDL_TEXTINPUT_TYPE_NUMBER
                            : SDL_TEXTINPUT_TYPE_TEXT));
                    // Android: inputType explícito (2 = TYPE_CLASS_NUMBER)
                    // — sobrepõe-se ao type genérico no Android.
                    SDL_SetNumberProperty(
                        props, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER,
                        wantNum ? 0x00001202 : 0x00000001); // number|decimal
                    SDL_StartTextInputWithProperties(win, props);
                    SDL_DestroyProperties(props);
                }
                else if (!io.WantTextInput && SDL_TextInputActive(win))
                {
                    SDL_StopTextInput(win);
                }
            }
        }

        if (g_app.editor.State().gizmoDragging)
        {
            g_app.editor.UpdateGizmoDrag(ray);
            if (!io.MouseDown[0]) g_app.editor.ViewportUp(); // soltou
        }
        else
        {
            g_app.editor.UpdateGizmoHover(ray);

            // A3: clique no viewport (não sobre UI): down arma o tap;
            // o arrasto marca "não-tap"; o up sem arrasto selecciona.
            // (Desktop mantém o comportamento de sempre: clique curto
            // = seleccionar/desseleccionar; arrastar = câmara/gizmo.)
            const bool mouseClicked = !g_app.noUI && ImGui::IsMouseClicked(0)
                                      && !io.WantCaptureMouse;
            const bool mouseDown = ImGui::IsMouseDown(0) && !io.WantCaptureMouse;
            if (mouseClicked)
            {
                // P3: gizmo primeiro (prioridade); grab registado no
                // terminal: alça + ponto tocado (mundo) — igual ao
                // Android (mesma camada partilhada).
                if (g_app.editor.BeginGizmoDrag(ray))
                {
                    const auto& st = g_app.editor.State();
                    const char* handleName =
                        st.lastGizmoGrabAxis == 0 ? "eixo X" :
                        st.lastGizmoGrabAxis == 1 ? "eixo Y" :
                        st.lastGizmoGrabAxis == 2 ? "eixo Z" :
                        st.lastGizmoGrabAxis == 3 ? "plano XY" :
                        st.lastGizmoGrabAxis == 4 ? "plano YZ" :
                        st.lastGizmoGrabAxis == 5 ? "plano ZX" :
                        st.lastGizmoGrabAxis == 6 ? "escala uniforme"
                                                   : "?";
                    std::printf(
                        "[VYGO] gizmo: alça %s agarrada — ponto "
                        "(%.2f, %.2f, %.2f)\n",
                        handleName,
                        st.lastGizmoGrabPoint.x,
                        st.lastGizmoGrabPoint.y,
                        st.lastGizmoGrabPoint.z);
                }
                else
                {
                    g_app.editor.ViewportDown(ray);
                    g_app.viewportArmed = true;
                }
            }
            else if (mouseDown)
            {
                if (g_app.viewportArmed)
                    g_app.editor.ViewportMove(ray);
            }
            else if (g_app.viewportArmed)
            {
                g_app.editor.ViewportTap(ray);
                g_app.viewportArmed = false;
            }
        }

        // atalhos de ferramenta (Q/W/E/R — significados desktop intactos)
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
            // M6: F = enquadrar seleção; Home = vista inicial
            if (ImGui::IsKeyPressed(ImGuiKey_F)) g_app.ui.FocusSelected();
            if (ImGui::IsKeyPressed(ImGuiKey_Home)) g_app.ui.ResetView();

            // M6: setas — nudge do objeto selecionado (passo 0.1, Shift
            // 1.0): X/Y em Select, X/Z nas ferramentas de transformação
            // (convenção de editores 3D: nudge lateral no plano da vista).
            {
                const ImGuiKey arrowKeys[4] = {ImGuiKey_LeftArrow, ImGuiKey_RightArrow,
                                               ImGuiKey_UpArrow,   ImGuiKey_DownArrow};
                bool anyArrow = false;
                for (ImGuiKey k : arrowKeys)
                    if (ImGui::IsKeyDown(k)) { anyArrow = true; break; }
                if (anyArrow)
                {
                    const f32 step = io.KeyShift ? 1.0f : 0.1f;
                    vc::math::Vec3 d{0, 0, 0};
                    if (ImGui::IsKeyDown(ImGuiKey_LeftArrow))  d.x -= step;
                    if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) d.x += step;
                    const bool selTool = (st.tool == ved::Tool::Select);
                    if (ImGui::IsKeyDown(ImGuiKey_UpArrow))
                        { if (selTool) d.y += step; else d.z += step; }
                    if (ImGui::IsKeyDown(ImGuiKey_DownArrow))
                        { if (selTool) d.y -= step; else d.z -= step; }
                    if (vo::VObject* sel = g_app.editor.Selected())
                    {
                        auto* t = sel->GetTransform();
                        t->position = t->position + d;
                    }
                }
            }
        }

        // cancelar drag (Esc): devolve o TRS do início do agarre (M6)
        if (st.gizmoDragging && ImGui::IsKeyPressed(ImGuiKey_Escape))
            g_app.editor.CancelManipulation();
    }

    // ---- atualizar linhas de gizmo no SceneRenderer
    // FASE 4 (bloco 4): no MODO JOGO não há gizmos nem colisores no
    // ecrã (invisíveis no jogo) — a câmara é a da cena, sem edição.
    if (rs != nullptr && g_app.runtime->SceneRenderer() != nullptr &&
        !g_app.commands.IsPlaying())
    {
        auto& gizmos = g_app.runtime->SceneRenderer()->gizmos;
        gizmos.Clear();
        const vo::CameraController& cam = g_app.runtime->EditorCamera();
        for (const auto& line : g_app.editor.BuildGizmoLines(cam.EyePosition()))
            gizmos.AddWorldLine(line.a, line.b, line.color);
        // FASE 4 (bloco 3): wireframes dos colisores (o seleccionado
        // vive na camada overlay dos gizmos)
        DrawSceneColliders();
    }

    // ---- desenhar a UI (layout em pontos lógicos: M6)
    if (!g_app.noUI)
    {
        int lw = 0, lh = 0;
        if (g_app.runtime->Platform() != nullptr &&
            g_app.runtime->Platform()->NativeWindow().handle != nullptr)
            SDL_GetWindowSize(static_cast<SDL_Window*>(
                g_app.runtime->Platform()->NativeWindow().handle), &lw, &lh);
        if (lw <= 0) lw = static_cast<int>(rs ? rs->Width() : 1280);
        if (lh <= 0) lh = static_cast<int>(rs ? rs->Height() : 720);
        g_app.ui.UpdateLayout(static_cast<u32>(lw), static_cast<u32>(lh));
        ImGui::NewFrame();
        g_app.ui.Draw();
        ImGui::EndFrame();
        ImGui::Render();

        // FASE1/P1.7: painéis redimensionados => gravar (por frame só
        // quando mudou — m_layoutDirty; barato: um ficheiro pequeno)
        if (g_app.ui.LayoutDirty())
            g_app.ui.SavePanelLayout(g_app.project.rootDir);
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

// ------------------------------------------------------------ FASE 4 (bloco 4)
// --playtest: E2E determinístico do MODO PLAY (CI). Valida os três
// aceites da fase: cubo cai e assenta; trigger dispara; Play/Stop repõe
// a cena EXACTA sem marcar alterações. Os ids de objectos MUDAM no
// restauro (pool recicla) — compara-se a estrutura com ids normalizados
// pela ordem de criação (a única coisa que o restauro não preserva).
static std::string NormalizeSceneJson(const std::string& content)
{
    nlohmann::json j;
    try { j = nlohmann::json::parse(content); }
    catch (...) { return "JSON_INVALIDO"; }
    std::unordered_map<u64, u64> remap;
    if (j.contains("objects") && j["objects"].is_array())
    {
        auto& objs = j["objects"];
        for (usize i = 0; i < objs.size(); ++i)
            remap[objs[i]["id"].get<u64>()] = static_cast<u64>(i);
        for (auto& o : objs)
        {
            o["id"] = remap[o["id"].get<u64>()];
            if (!o["parent"].is_null())
                o["parent"] = remap[o["parent"].get<u64>()];
        }
    }
    if (j.contains("activeCamera") && !j["activeCamera"].is_null())
        j["activeCamera"] = remap[j["activeCamera"].get<u64>()];
    return j.dump(2);
}

/// Executa o teste de play; devolve 0 (pass) ou 1 (fail).
static int RunPlayTest(vrt::Runtime& runtime)
{
    vs::SceneManager& scene = runtime.Scene();
    ved::EditorCommands& cmds = g_app.commands;

    // ---- cena de teste determinística --------------------------------
    scene.Clear();
    scene.SetName("PlayTest");

    // chão: corpo estático + colisor plano (20x20)
    const vc::ObjectId groundId = scene.CreateObject("Chao");
    if (vo::VObject* g = scene.Find(groundId))
    {
        if (auto* b = g->AddComponent<vo::VBody>()) b->type = 0;
        if (auto* c = g->AddComponent<vo::VCollider>())
        {
            c->shape = 3;
            c->size = {10.0f, 0.0f, 0.0f};
        }
    }
    // cubo: corpo rígido + colisor caixa, a cair de y=5
    const vc::ObjectId cubeId = scene.CreateObject("Cubo");
    if (vo::VObject* cu = scene.Find(cubeId))
    {
        if (auto* mr = cu->AddComponent<vo::VMeshRenderer>())
            mr->meshName = "cube";
        if (auto* b = cu->AddComponent<vo::VBody>())
        {
            b->type = 1; // rígido
            b->mass = 1.0f;
        }
        if (auto* c = cu->AddComponent<vo::VCollider>())
            c->shape = 0; // caixa 0.5
        cu->GetTransform()->position = {0.0f, 5.0f, 0.0f};
    }
    // volume de trigger (sem corpo): sensor estático em y=0..2
    const vc::ObjectId trigId = scene.CreateObject("Volume");
    if (vo::VObject* t = scene.Find(trigId))
    {
        if (auto* c = t->AddComponent<vo::VCollider>())
        {
            c->shape = 0;
            c->size = {2.0f, 1.0f, 2.0f};
            c->trigger = true;
        }
        t->GetTransform()->position = {0.0f, 1.0f, 0.0f};
    }
    // câmara da cena (o jogo renderiza por AQUI)
    const vc::ObjectId camId = scene.CreateObject("MainCamera");
    if (vo::VObject* cam = scene.Find(camId))
    {
        cam->AddComponent<vo::VCamera>();
        cam->GetTransform()->position = {0.0f, 3.0f, 8.0f};
        cam->GetTransform()->rotation =
            vc::math::Quat::FromEulerDegrees({-12.0f, 0.0f, 0.0f});
        scene.SetActiveCamera(camId);
    }

    std::string antes;
    if (!ved::SceneSerializer::SaveToString(scene, &antes))
    {
        std::printf("PLAYTEST FAIL: snapshot pré-play\n");
        return 1;
    }
    const bool dirtyAntes = cmds.Dirty();

    // ---- PLAY ----------------------------------------------------------
    // hook activo para os frames REAIS (tick do play + câmara da cena +
    // auto-pausa); UI desligada (sem ImGui de backend no playtest)
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        g_app.noUI = true;
        runtime.SetEditorHook(nullptr, EditorFrameHook);
        runtime.SetBackgroundHook(nullptr,
                                  [](void*) { EditorBackgroundSave(); });
    }
    if (!cmds.EnterPlay())
    {
        std::printf("PLAYTEST FAIL: EnterPlay\n");
        return 1;
    }
    const f32 y0 = scene.Find(cubeId)->GetTransform()->position.y;

    // 5 s de simulação determinística (300 passos de 1/60)
    for (int i = 0; i < 300; ++i) cmds.TickPlay(1.0f / 60.0f);
    const f32 y1 = scene.Find(cubeId)->GetTransform()->position.y;
    const bool assentou = (y1 > 0.42f && y1 < 0.60f);
    std::printf("FISICA TESTE: cubo cai de y=%.2f para y=%.2f -> %s\n",
                static_cast<double>(y0), static_cast<double>(y1),
                assentou ? "assentou" : "NAO ASSENTOU");

    // trigger: o cubo atravessa o volume (sensor regista ENTRAR)
    const u32 eventos = cmds.CorePlayMode().Stats().triggerEvents;
    const bool disparou = eventos > 0;
    std::printf("TRIGGER TESTE: %u evento(s) -> %s\n",
                static_cast<unsigned>(eventos),
                disparou ? "disparou" : "NAO disparou");

    // FASE5/P5: autosave em background DURANTE o play — o MESMO
    // caminho do WILL_ENTER_BACKGROUND (desktop) / onPause (Android).
    // Tem de gravar a cena PRÉ-PLAY (o snapshot: cubo em y=y0, não a
    // posição simulada y1) e preservar o indicador de alterações.
    EditorBackgroundSave();
    const bool dirtyAutoOk = (cmds.Dirty() == dirtyAntes);
    bool autoPrePlay = false;
    std::string autoDetalhe = "sem projecto aberto";
    if (const ved::ProjectDesc* proj = cmds.Project())
    {
        vs::SceneManager disco("AutoDisco");
        const std::string cenaPath =
            ved::ProjectManager::ResolvePath(*proj, "Scenes/Main.vscene");
        if (ved::SceneSerializer::Load(disco, cenaPath))
        {
            if (vo::VObject* cubo = disco.FindByName("Cubo"))
            {
                const f32 yDisco = cubo->GetTransform()->position.y;
                autoPrePlay = (yDisco > y0 - 0.01f && yDisco < y0 + 0.01f);
                autoDetalhe = "cubo no disco y="
                              + std::to_string(static_cast<f64>(yDisco))
                              + " (y0=" + std::to_string(static_cast<f64>(y0))
                              + ", simulado y1="
                              + std::to_string(static_cast<f64>(y1)) + ")";
            }
            else autoDetalhe = "cubo nao encontrado no disco";
        }
        else autoDetalhe = "cena em disco nao abriu: " + cenaPath;
    }
    std::printf("AUTOSAVE PLAY: %s -> %s; dirty %s\n",
                autoDetalhe.c_str(),
                autoPrePlay ? "PRE-PLAY (ok)" : "SIMULADO (ERRO)",
                dirtyAutoOk ? "preservado" : "MUDOU (ERRO)");

    // alguns frames REAIS pela câmara da cena (valida o caminho de
    // render do play no E2E; captura para evidência)
    int rc = runtime.Run();
    if (g_playtestShot == 1)
    {
        if (SaveScreenshot("playtest_jogo.ppm"))
            std::printf("screenshot do modo play gravado: playtest_jogo.ppm\n");
    }
    if (rc != 0) std::printf("PLAYTEST: runtime.Run terminou com %d\n", rc);

    // ---- PARAR repõe a cena exacta ------------------------------------
    cmds.StopPlay();
    std::string depois;
    if (!ved::SceneSerializer::SaveToString(scene, &depois))
    {
        std::printf("PLAYTEST FAIL: snapshot pós-stop\n");
        return 1;
    }
    const std::string nAntes = NormalizeSceneJson(antes);
    const std::string nDepois = NormalizeSceneJson(depois);
    const bool identica = (nAntes == nDepois);
    std::printf("PLAY/STOP: cena %s\n",
                identica ? "IDENTICA (estrutura)" : "ALTERADA (ERRO)");
    if (!identica)
    {
        std::printf("  antes:  %s\n", nAntes.c_str());
        std::printf("  depois: %s\n", nDepois.c_str());
    }
    const bool dirtyOk = (cmds.Dirty() == dirtyAntes);
    std::printf("DIRTY: %s (antes=%d depois=%d)\n",
                dirtyOk ? "inalterado" : "MUDOU (ERRO)",
                dirtyAntes ? 1 : 0, cmds.Dirty() ? 1 : 0);

    const bool pass = assentou && disparou && identica && dirtyOk &&
                      autoPrePlay && dirtyAutoOk;
    std::printf("PLAYTEST %s\n", pass ? "PASS" : "FAIL");
    ImGui::DestroyContext();
    return pass ? 0 : 1;
}

// ------------------------------------------------- FASE5 (gizmos): --gizmopick
// E2E do ALINHAMENTO toque/desenho: projecta CADA alça dos gizmos com a
// matriz DO RENDERER (Runtime::ComputeViewProj — a mesma que desenha o
// frame), toca nesse pixel pela via REAL do input (CursorRay +
// contexto dp + Editor::BeginGizmoDrag) e confirma que a ALÇA AGARRADA
// é a projectada — com os rects dos painéis ABERTOS e FECHADOS (o raio
// deixou de depender do rect). Cobrimos ainda arrasto (mover), largar
// (commit) e ANULAR (Esc — repõe o TRS exacto).
static int RunGizmoPickTest(vrt::Runtime& runtime)
{
    vs::SceneManager& scene = runtime.Scene();
    ved::Editor& ed = g_app.editor;
    ved::EditorCommands& cmds = g_app.commands;

    // cena própria: um alvo no ponto onde a câmara default mira
    if (cmds.IsPlaying()) cmds.StopPlay();
    scene.Clear();
    const vc::ObjectId id = scene.CreateObject("Alvo");
    if (vo::VObject* o = scene.Find(id))
    {
        if (auto* mr = o->AddComponent<vo::VMeshRenderer>())
            mr->meshName = "cube";
        o->GetTransform()->position = {0.0f, 0.5f, 0.0f};
    }
    ed.Select(id);
    const vc::math::Vec3 origin{0.0f, 0.5f, 0.0f};

    // dimensões LÓGICAS da janela (o espaço do input)
    int lw = 0, lh = 0;
    if (g_app.runtime->Platform() != nullptr &&
        g_app.runtime->Platform()->NativeWindow().handle != nullptr)
    {
        SDL_GetWindowSize(static_cast<SDL_Window*>(
            g_app.runtime->Platform()->NativeWindow().handle), &lw, &lh);
    }
    if (lw <= 0 || lh <= 0)
    {
        lw = static_cast<int>(runtime.Render()->Width());
        lh = static_cast<int>(runtime.Render()->Height());
    }

    const ved::GizmoStyle& st = ed.GetGizmo().Style();
    // camDist como o Pick o calcula (raio pelo CENTRO, nasce no near)
    const ved::Ray probe = CursorRay(lw / 2, lh / 2);
    const f32 camDist = (probe.origin - origin).Length();
    const f32 ss = ved::Gizmo::SizeScaleForDistance(camDist,
                                                    st.referenceDistance);
    const f32 axisLen = st.axisLength * ss;
    const f32 rr = st.rotateRadius * ss;
    std::printf("GIZMOPICK: janela %dx%d, camDist=%.2f, ss=%.2f\n",
                lw, lh, static_cast<double>(camDist),
                static_cast<double>(ss));

    int fails = 0;
    int checks = 0;

    // tenta agarrar a alça esperada tocando no pixel projectado da
    // âncora (via REAL: CursorRay + contexto dp + BeginGizmoDrag)
    auto tryHandle = [&](ved::Tool tool, int expected,
                         const vc::math::Vec3& anchor, f32 offPx,
                         const char* desc)
    {
        ++checks;
        ed.SetTool(tool);
        const vc::math::Mat4 vp = runtime.ComputeViewProj();
        const vc::math::Vec2 sp = ved::ProjectWorldToScreen(
            anchor, vp, static_cast<f32>(lw), static_cast<f32>(lh));
        PushTouchPickContext(sp.x + offPx, sp.y);
        const ved::Ray ray =
            CursorRay(static_cast<int>(sp.x + offPx), static_cast<int>(sp.y));
        const bool grabbed = ed.BeginGizmoDrag(ray);
        const int got = grabbed ? ed.State().lastGizmoGrabAxis : -1;
        ed.CancelManipulation(); // repõe TRS e termina o drag
        if (!grabbed || got != expected)
        {
            ++fails;
            std::printf("GIZMOPICK FALHOU: %s (esperado %d, obtido %d, "
                        "grabbed=%d, pixel %.1f,%.1f)\n",
                        desc, expected, got, grabbed ? 1 : 0,
                        static_cast<double>(sp.x + offPx),
                        static_cast<double>(sp.y));
        }
    };

    // ------------------------ ANULAR (Esc) e LARGAR (commit) — Move eixo X
    auto testAnularLargar = [&](const char* descPaineis)
    {
        ed.SetTool(ved::Tool::Move);
        const vc::math::Mat4 vp = runtime.ComputeViewProj();
        const vc::math::Vec3 tip = origin + vc::math::Vec3::Right() * axisLen;
        const vc::math::Vec2 sp = ved::ProjectWorldToScreen(
            tip, vp, static_cast<f32>(lw), static_cast<f32>(lh));
        const vc::math::Vec2 c = ved::ProjectWorldToScreen(
            origin, vp, static_cast<f32>(lw), static_cast<f32>(lh));
        vc::math::Vec2 dir = sp - c;
        const f32 dl = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        if (dl < 1e-3f) dir = {1.0f, 0.0f};
        else dir = dir * (1.0f / dl);
        const vc::math::Vec3 startPos =
            scene.Find(id)->GetTransform()->position;

        // ---- ANULAR: agarra, arrasta, Esc => TRS reposto
        PushTouchPickContext(sp.x, sp.y);
        ed.BeginGizmoDrag(CursorRay(static_cast<int>(sp.x),
                                    static_cast<int>(sp.y)));
        const vc::math::Vec2 drag = sp + dir * 80.0f;
        PushTouchPickContext(drag.x, drag.y);
        ed.UpdateGizmoDrag(CursorRay(static_cast<int>(drag.x),
                                     static_cast<int>(drag.y)));
        ++checks;
        const bool moveu =
            (scene.Find(id)->GetTransform()->position - startPos).Length()
                > 0.01f;
        ed.CancelManipulation();
        const bool reposto =
            (scene.Find(id)->GetTransform()->position - startPos).Length()
                < 1e-4f;
        if (!moveu || !reposto)
        {
            ++fails;
            std::printf("GIZMOPICK FALHOU: anular %s (moveu=%d reposto=%d)"
                        "\n", descPaineis, moveu ? 1 : 0, reposto ? 1 : 0);
        }

        // ---- LARGAR: agarra, arrasta, solta => TRS fica (commit)
        PushTouchPickContext(sp.x, sp.y);
        ed.BeginGizmoDrag(CursorRay(static_cast<int>(sp.x),
                                    static_cast<int>(sp.y)));
        PushTouchPickContext(drag.x, drag.y);
        ed.UpdateGizmoDrag(CursorRay(static_cast<int>(drag.x),
                                     static_cast<int>(drag.y)));
        ed.ViewportUp(); // soltar (commit)
        ++checks;
        const bool ficou =
            (scene.Find(id)->GetTransform()->position - startPos).Length()
                > 0.01f;
        if (!ficou)
        {
            ++fails;
            std::printf("GIZMOPICK FALHOU: largar/commit %s (nao ficou)"
                        "\n", descPaineis);
        }
        // repor para o próximo estado de painéis
        scene.Find(id)->GetTransform()->position = startPos;
    };

    // alças por ferramenta (âncoras inequívocas na vista 3/4 default)
    const vc::math::Vec3 ax = vc::math::Vec3::Right();
    const vc::math::Vec3 ay = vc::math::Vec3::Up();
    const vc::math::Vec3 az = vc::math::Vec3(0, 0, 1);
    for (int paineis = 0; paineis <= 1; ++paineis)
    {
        // rects dos painéis: ABERTOS (rect parcial) e FECHADOS — o
        // resultado tem de ser IGUAL (o raio usa a janela inteira)
        g_app.viewportRectValid = (paineis == 1);
        if (paineis == 1)
        {
            g_app.viewportRect = {180.0f, 60.0f,
                                  static_cast<f32>(lw) - 180.0f - 240.0f,
                                  static_cast<f32>(lh) - 60.0f - 120.0f};
        }
        const char* desc = paineis ? "paineis abertos" : "paineis fechados";
        std::printf("GIZMOPICK: %s (rect %s)\n", desc,
                    paineis ? "parcial" : "off");

        // Move: eixos (ponta) + planos (centro do quadrado)
        tryHandle(ved::Tool::Move, 0, origin + ax * axisLen, 0, "Move eixo X");
        tryHandle(ved::Tool::Move, 1, origin + ay * axisLen, 0, "Move eixo Y");
        tryHandle(ved::Tool::Move, 2, origin + az * axisLen, 0, "Move eixo Z");
        const f32 mid = (st.planeHandleMin + st.planeHandleMax) * 0.5f
                        * axisLen;
        tryHandle(ved::Tool::Move, 3, origin + ax * mid + ay * mid, 0,
                  "Move plano XY");
        tryHandle(ved::Tool::Move, 4, origin + ay * mid + az * mid, 0,
                  "Move plano YZ");
        tryHandle(ved::Tool::Move, 5, origin + az * mid + ax * mid, 0,
                  "Move plano ZX");

        // Rotate: anéis (pontos a 45° — inequívocos entre os 3)
        const f32 q = rr * 0.7071f;
        tryHandle(ved::Tool::Rotate, 0, origin + vc::math::Vec3(0, q, q), 0,
                  "Rotate anel X");
        tryHandle(ved::Tool::Rotate, 1, origin + vc::math::Vec3(q, 0, q), 0,
                  "Rotate anel Y");
        tryHandle(ved::Tool::Rotate, 2, origin + vc::math::Vec3(q, q, 0), 0,
                  "Rotate anel Z");

        // Scale: eixos (ponta, 0.8x) + uniforme (centro)
        const f32 sLen = axisLen * 0.8f;
        tryHandle(ved::Tool::Scale, 0, origin + ax * sLen, 0, "Scale eixo X");
        tryHandle(ved::Tool::Scale, 1, origin + ay * sLen, 0, "Scale eixo Y");
        tryHandle(ved::Tool::Scale, 2, origin + az * sLen, 0, "Scale eixo Z");
        tryHandle(ved::Tool::Scale, 6, origin, 0, "Scale uniforme");

        // tolerância dp: tocar a +12px do pixel da alça AINDA agarra
        tryHandle(ved::Tool::Move, 0, origin + ax * axisLen, 12.0f,
                  "Move eixo X (dp tol)");
        tryHandle(ved::Tool::Rotate, 2, origin + vc::math::Vec3(q, q, 0),
                  12.0f, "Rotate anel Z (dp tol)");

        // anular + largar (uma vez por estado de painéis)
        testAnularLargar(desc);
    }
    g_app.viewportRectValid = false;

    std::printf("GIZMOPICK: %d verificacoes, %d falhas\n", checks, fails);
    std::printf("GIZMOPICK %s\n", fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : 1;
}

// --------------------------------------------------------------------- main

#if defined(VYGO_PLATFORM_SDL3) && defined(VYGO_WITH_EDITOR)

/// Corpo partilhado desktop/Android (5B). Devolve exit code.
/// M6: winW/winH opcionais (0 = default da plataforma) — usados pelos
/// screenshots de referência em diferentes resoluções/orientações.
static int VygoEditorRun(const std::string& projectArg, int frames,
                         const char* screenshotOutArg, bool noUI,
                         u32 winW = 0, u32 winH = 0)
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
    // M6: override explícito (screenshots de referência / testes de layout)
    if (winW > 0 && winH > 0)
    {
        desc.platform.windowWidth  = winW;
        desc.platform.windowHeight = winH;
    }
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

    // ---- editor core + camada de comandos (ETAPA 1) + UI
    g_app.editor.BindScene(&runtime.Scene());
    g_app.commands.BindScene(&runtime.Scene());
    g_app.commands.BindEditor(&g_app.editor);
    g_app.commands.BindCamera(&runtime.EditorCamera());
    g_app.ui.Bind(&g_app.editor, &runtime.Scene());
    g_app.ui.BindCamera(&runtime.EditorCamera()); // M6: Foco/Reset
    g_app.ui.BindCommands(&g_app.commands); // ETAPA 1: undo/redo/menu +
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
    // ETAPA 1: comandos conhecem o projeto aberto (SaveScene/LoadScene
    // resolvem "Scenes/Main.vscene" pela camada de projeto, nunca fixo)
    g_app.commands.BindProject(&g_app.project);

    // ---- assets (M4): gestor ligado à raiz do projeto
    g_app.assets.BindProject(projectDir, nullptr);

    // M9/A3: picking com bounds REAIS — importados usam os bounds do
    // modelo (MeshData::bounds), builtin ficam a ±0.5. O provider evita
    // acoplar o VEditor ao VAssets. FASE 4: a MESMA função serve o play
    // (caixa implícita) e o wireframe de colisores de malha.
    g_app.editor.SetMeshHalfExtentsProvider(&g_app.assets,
                                            AssetMeshExtents);
    g_app.commands.CorePlayMode().BindDiagnostics(&runtime.Diag());
    g_app.commands.CorePlayMode().BindMeshExtents(&g_app.assets,
                                                  AssetMeshExtents);
    g_app.commands.CorePlayMode().BindMeshTriangles(&g_app.assets,
                                                    EditorMeshTriangles);
    // ligar o pipeline de assets ao renderer da cena
    if (vr::SceneRenderer* sr = runtime.SceneRenderer(); sr != nullptr)
    {
        sr->BindAssets(&g_app.assets);
        sr->textures.Initialize(rs);
        g_app.ui.BindAssets(&g_app.assets, sr);
        g_app.ui.SetImportCallback(nullptr, EditorImportCallback);
        g_app.ui.BindDiagnostics(&runtime.Diag());
    }

    // T4: SEM fixture demo — a cena inicial é só Cubo + câmara + luz.
    // (O bloco antigo extraía duas_caixas.gltf/.bin/.glb/checker.png e
    // importava/instanciava o asset demo no arranque. Ficheiros já
    // existentes em projetos do utilizador NÃO são apagados — apenas
    // deixam de ser criados/instanciados automaticamente.)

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
            // FIX 8: conteúdo de arranque pela CAMADA PARTILHADA
            // (EditorCommands::CreateStartupScene — Cubo+Câmara+Luz), a
            // mesma via do SwitchProject (novo projecto SAF). Sem
            // duplicação do núcleo por plataforma.
            const u32 n = g_app.commands.CreateStartupScene();
            std::printf("conteudo de arranque: %u objetos\n", n);
        }
    }

    // FASE1/P1.7: tamanhos de painel persistidos (Settings/layout.json)
    g_app.ui.LoadPanelLayout(g_app.project.rootDir);

    // M7: ferramenta inicial do CLI (--tool) — depois da cena pronta
    g_app.editor.SetTool(g_startTool);

    // FASE 4 (bloco 4): --playtest — E2E do modo play e SAIR (não abre
    // o ciclo do editor; usado pela CI Linux com xvfb)
    if (g_playtest)
    {
        g_playtestShot = 1;
        const int rc = RunPlayTest(runtime);
        g_app.runtime = nullptr;
        runtime.Shutdown();
        std::printf("VYGO Editor terminou (playtest %d)\n", rc);
        return rc;
    }

    // FASE5 (gizmos): --gizmopick — E2E do alinhamento toque/desenho
    // (projecta cada alça com a matriz do renderer, toca nesse pixel,
    // confirma a alça; painéis abertos/fechados; anular e largar)
    if (g_gizmopick)
    {
        const int rc = RunGizmoPickTest(runtime);
        g_app.runtime = nullptr;
        runtime.Shutdown();
        std::printf("VYGO Editor terminou (gizmopick %d)\n", rc);
        return rc;
    }

#if defined(VYGO_ANDROID)
    // ETAPA 2: interface Android NATIVA (Java Views via EditorJni).
    // Não se cria ImGui no Android; a bridge JNI liga-se à camada de
    // comandos e o hook do frame (EditorFrameHook) bombeará os
    // comandos + snapshot. O teclado numérico e o SAF são da Activity.
    if (g_app.androidNativeUi)
    {
        vandroid::BindEditorUi(&runtime, &g_app.commands);
        // P2 (SAF): troca de projecto — a bridge religa os assets à
        // nova raiz (o SwitchProject corre na bridge, o AssetManager
        // vive aqui). BindProject usa caminhos relativos à raiz nova.
        vandroid::SetAssetsManager(&g_app.assets);
        vandroid::SetAssetsRebind([](const std::string& rootDir)
        {
            g_app.assets.BindProject(rootDir, nullptr);
            std::printf("[VYGO] P2: assets religados a %s\n",
                        rootDir.c_str());
        });
        VYGO_STAGE("ETAPA2: UI nativa Android activa (sem ImGui)");
        runtime.SetEditorHook(nullptr, EditorFrameHook);
        runtime.SetBackgroundHook(nullptr,
                                  [](void*) { EditorBackgroundSave(); });
        VYGO_STAGE("VYGO_BOOT_010 ciclo principal (UI nativa)");
        const int exitCodeNative = runtime.Run();
        VYGO_STAGE("ciclo terminou (exit %d)", exitCodeNative);
        // gravar ao sair (persistir trabalho) — camada de comandos
        g_app.commands.SaveScene();
        g_app.runtime = nullptr;
        runtime.Shutdown();
        std::printf("VYGO Editor terminou (%d)\n", exitCodeNative);
        return exitCodeNative;
    }
#endif

    // ---- ImGui: contexto + tema + backends SDL3/Vulkan
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr; // sem persistir layout (determinístico p/ CI)

    // MARCO 6 — fonte escalável real (TTF embutido) + escala por DPI:
    // a ProggyClean 13px fixa era ~5px físicos num telemóvel (ilegível)
    // e os estilos "escalavam" espaçamentos sem escalar texto.
    // FontScaleDpi multiplica o TAMANHO RASTERIZADO (nítido a qualquer
    // escala — não é zoom de bitmap); ScaleAllSizes ajusta paddings/
    // botões na mesma proporção. DisplayFramebufferScale deixa o backend
    // SDL3 gerir (px físicos/DisplaySize).
    {
        ImGuiStyle& style = ImGui::GetStyle();
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false; // o array é constexpr do binário
        io.Fonts->AddFontFromMemoryTTF(
            const_cast<unsigned char*>(vygo::ved::kEditorFontTtf),
            static_cast<int>(vygo::ved::kEditorFontTtfSize),
            16.0f, &cfg); // base 16px lógicos
        style.FontSizeBase = 16.0f;

        SDL_Window* win = static_cast<SDL_Window*>(
            runtime.Platform()->NativeWindow().handle);
        const f32 dpi = (win != nullptr) ? SDL_GetWindowDisplayScale(win)
                                         : 1.0f;
        // telemóvel (density ~2.75): texto ~44px físicos = ~16dp; desktop
        // 1.0 fica igual ao anterior (compatibilidade preservada)
        style.FontScaleDpi = (dpi > 1.0f) ? dpi : 1.0f;
        style.ScaleAllSizes(style.FontScaleDpi);
        VYGO_STAGE("M6 fonte/DPI: scale=%.2f (fonte base 16px)",
                   static_cast<double>(style.FontScaleDpi));
    }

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

    // ETAPA 2 (autosave): gravar quando a app vai para background
    runtime.SetBackgroundHook(nullptr, [](void*) { EditorBackgroundSave(); });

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

    // ---- gravar a cena de volta para o projeto (persistir trabalho).
    // ETAPA 1: passa pela camada de comandos (mesma chamada do botão
    // Guardar e do autosave — um único sítio com dirty tracking).
    {
        if (g_app.commands.SaveScene())
        {
            // E2E da CI verifica esta linha (grep "cena gravada") — o
            // formato mantém o do serializer pré-ETAPA 1
            const std::string scenePath =
                ved::ProjectManager::ResolvePath(g_app.project,
                                                 "Scenes/Main.vscene");
            std::printf("cena gravada: %s\n", scenePath.c_str());
        }
        else
        {
            const std::string scenePath =
                ved::ProjectManager::ResolvePath(g_app.project,
                                                 "Scenes/Main.vscene");
            std::fprintf(stderr, "aviso: falha ao gravar cena: %s\n",
                         scenePath.c_str());
        }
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
    u32 winW = 0, winH = 0; // M6: --win WxH (screenshots de referência)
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
        else if (std::strcmp(argv[i], "--win") == 0 && i + 1 < argc)
        {
            if (std::sscanf(argv[++i], "%ux%u", &winW, &winH) != 2
                || winW < 320 || winH < 240 || winW > 7680 || winH > 4320)
            {
                std::fprintf(stderr, "--win: formato WxH (ex.: 1280x640)\n");
                return 1;
            }
        }
        else if (std::strcmp(argv[i], "--tool") == 0 && i + 1 < argc)
        {
            // M7: ferramenta inicial (evidência de gizmo nos screenshots:
            // --tool move|rotate|scale|select)
            const std::string t = argv[++i];
            if (t == "move") g_startTool = ved::Tool::Move;
            else if (t == "rotate") g_startTool = ved::Tool::Rotate;
            else if (t == "scale") g_startTool = ved::Tool::Scale;
            else g_startTool = ved::Tool::Select;
        }
        else if (std::strcmp(argv[i], "--playtest") == 0)
            g_playtest = true; // FASE 4: E2E do modo play
        else if (std::strcmp(argv[i], "--gizmopick") == 0)
            g_gizmopick = true; // FASE5: E2E do alinhamento dos gizmos
        else if (std::strcmp(argv[i], "--expose") == 0 && i + 1 < argc)
            g_exposeFrame = std::atoi(argv[++i]); // B1: teste de restauro
        else if (std::strcmp(argv[i], "--recreate") == 0 && i + 1 < argc)
            g_recreateFrame = std::atoi(argv[++i]); // B1: teste de superfície
    }
    return VygoEditorRun(projectDir, frames,
                         screenshotOut.empty() ? nullptr : screenshotOut.c_str(),
                         noUI, winW, winH);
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
static int VygoEditorRun(const std::string&, int, const char*, bool,
                         u32 = 0, u32 = 0)
{
    std::fprintf(stderr, "VYGO Editor requer VYGO_WITH_EDITOR\n");
    return 1;
}
int main() { return VygoEditorRun("", 0, nullptr, false); }
#endif // VYGO_PLATFORM_SDL3 && VYGO_WITH_EDITOR
