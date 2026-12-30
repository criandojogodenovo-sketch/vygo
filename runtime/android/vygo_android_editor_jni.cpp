// VYGO Engine — runtime/android/vygo_android_editor_jni.cpp
// ETAPA 2: bridge JNI da INTERFACE ANDROID NATIVA (Java Views).
//
// O editor Android NÃO desenha Dear ImGui: a UI é Android Views por
// cima da viewport Vulkan do SDL (ver EditorUi.java). Esta bridge
// expõe a CAMADA DE COMANDOS (EditorCommands, ETAPA 1) ao Java — as
// mesmas ações da UI ImGui no desktop, sem duplicação do núcleo.
//
// Modelo de threads: o SDL_main corre no thread SDL ("SDLThread").
// Os métodos JNI chamados do thread de UI do Android são despachados
// para o thread SDL através de uma fila sem locks (poll no hook do
// frame) — NUNCA se toca na cena/Vulkan fora do thread SDL. As
// consultas de leitura (hierarquia, inspector) usam um snapshot
// actualizado por frame e protegido por mutex (leves, só strings).

#include "VEditor/EditorCommands.hpp"
#include "VEditor/Editor.hpp"
#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"
#include "VDiagnostics/Diagnostics.hpp"
#include "VDiagnostics/StdioCapture.hpp" // P4: StripAnsiEscapes (terminal)
#include "VRuntime/Runtime.hpp"
#include "vygo_android_editor_jni.hpp" // (mesma pasta) declara vandroid::ReportImportResult
#include "VAssets/AssetManager.hpp"
#include "VAssets/AudioPreview.hpp"

#include <SDL3/SDL.h>
#include <jni.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#define VYGO_LOG(...) __android_log_print(ANDROID_LOG_INFO, "VYGO", __VA_ARGS__)
#else
#define VYGO_LOG(...) do {} while (0)
#endif

using namespace vygo;

namespace
{

// ------------------------------------------------------------- estado global
// preenchido pelo arranque do editor (VygoAndroidUiBind) — ver
// vygo-editor.cpp, que continua a ser o ÚNICO main (SDL_main).

ved::EditorCommands* g_cmds  = nullptr;
vrt::Runtime*        g_rt    = nullptr;

// ------------------------------------------------- fila de comandos (UI->SDL)
// Comandos emitidos pelos botões Java; consumidos no hook do frame
// (thread SDL). Produtor: qualquer thread. Consumidor: thread SDL.
struct UiCommand
{
    int   type = 0;
    i64   a = 0;      // id packed / tool / índice
    f32   f[4] = {};  // valores numéricos (TRS, cor, snap)
    char  text[160] = {}; // nome / novo nome
};

std::mutex               g_cmdMu;
std::deque<UiCommand>    g_pending;

// P4: estado do resultado do import (ReportImportResult em baixo, na
// namespace vandroid; o JNI importResult em baixo também lê daqui)
std::mutex g_importMsgMu;
bool       g_lastImportOk = true;
char       g_lastImportMsg[256] = {};

void PostCommand(const UiCommand& c)
{
    std::lock_guard<std::mutex> lk(g_cmdMu);
    if (g_pending.size() > 128) g_pending.pop_front(); // pressão: drop antigo
    g_pending.push_back(c);
}

bool TakeCommand(UiCommand* out)
{
    std::lock_guard<std::mutex> lk(g_cmdMu);
    if (g_pending.empty()) return false;
    *out = g_pending.front();
    g_pending.pop_front();
    return true;
}

// IDs de comando (espelham EditorUi.java — manter em sincronia)
enum UiCmd
{
    CMD_SET_TOOL = 1,
    CMD_SET_SPACE = 2,
    CMD_TOGGLE_SNAP = 3,
    CMD_SNAP_VALUES = 4,
    CMD_UNDO = 5,
    CMD_REDO = 6,
    CMD_SAVE = 7,
    CMD_CREATE_OBJECT = 8,   // a = índice no catálogo
    CMD_SELECT = 9,          // a = id packed
    CMD_RENAME = 10,         // a = id packed, text = novo nome
    CMD_DUPLICATE = 11,
    CMD_DELETE = 12,
    CMD_CREATE_CHILD = 13,   // a = id packed do pai
    CMD_SET_TRS = 14,        // a = id packed; f[0..2]=pos, f[3..5]=rot deg, f[6..8]=scale
    CMD_SET_LIGHT = 15,      // a = id; f=color rgb, intens, range, outer, inner, enabled
    CMD_FOCUS = 16,
    CMD_RESET_VIEW = 17,
    CMD_VIEWPORT_TOUCH = 18, // f[0..3] = x,y (px), 0/1 down
    CMD_VIEWPORT_DRAG = 19,  // f[0..1] = x,y (px)
    CMD_VIEWPORT_UP = 20,
    CMD_IMPORT_GLB = 21,     // text = caminho relativo copiado pela Activity
    CMD_TOGGLE_LIGHT_ENABLED = 22,
    CMD_NEW_PROJECT = 23,    // text = rootDir (P2: troca de projecto SAF)
    CMD_OPEN_PROJECT = 24,   // text = rootDir
    CMD_CLEAR_TERMINAL = 25, // limpar o ring de diagnóstico (terminal)
    CMD_IMPORT_RESULT = 26,  // P4: resultado do import (text= motivo, a= ok)
    CMD_TOGGLE_ACTIVE = 27,  // B2: a = id packed (ligar/desligar objecto)
    CMD_ADD_COMPONENT = 28,  // B2: a = id packed, text = tipo
    CMD_IMPORT_ASSET = 29,   // B3: text = caminho relativo (imagem/audio)
    CMD_PLAY_AUDIO = 30,    // B3: text = caminho relativo do asset de audio
    CMD_STOP_AUDIO = 31,     // B3: para a pre-audição
    CMD_SET_NAV = 32,        // B5: a = 0 orbitar / 1 pan / 2 zoom
    CMD_JAVA_LOG = 33,       // B10: f[0]=severidade; text=tag: mensagem
    // FASE 4 (bloco 2): corpo físico no inspector Android
    CMD_SET_BODY = 34,       // a=id; f[0]=massa f[1]=atrito f[2]=ressalto f[3]=gravOn
    CMD_SET_BODY_TYPE = 35,  // a=id; f[0]=0 estático/1 rígido/2 cinemático
    // FASE 4 (bloco 3): colisor (inspector Android)
    CMD_SET_COLLIDER_SHAPE = 36,   // a=id; f[0]=0..4 (forma)
    CMD_SET_COLLIDER_SIZE = 37,    // a=id; f[0..2]=size
    CMD_SET_COLLIDER_OFFSET = 38,  // a=id; f[0..2]=offset
    CMD_SET_COLLIDER_ROT = 39,     // a=id; f[0..2]=rotação (graus)
    CMD_SET_COLLIDER_TRIGGER = 40,// a=id; f[0]=0/1
    CMD_SET_COLLIDER_MESH = 41,    // a=id; text=nome da malha
    CMD_SET_COLLIDERS_VISIBLE = 42,// a=0/1 (mostrar/esconder wireframes)
    // FASE 4 (bloco 4): modo play (mesma fachada da UI ImGui)
    CMD_PLAY = 43,        // entra em play (se parado)
    CMD_PLAY_PAUSE = 44,  // pausa/continua (toggle)
    CMD_PLAY_STOP = 45,  // para e repõe a cena exacta
};

// --------------------------------------------------- snapshot (SDL->UI Java)
// Hierarquia + inspector serializados em JSON simples, actualizado no
// fim de cada frame (thread SDL) e lido pelo Java (qualquer thread)
// sob mutex. Formato:
//  {"dirty":1,"count":3,"tool":2,"space":0,"objects":[
//    {"id":123,"name":"Cubo","icon":"cube","sel":1,"children":[...]}]}
struct Snapshot
{
    std::string hierarchy;   // árvore
    std::string inspector;   // objecto selecionado (TRS + componentes)
    std::string assets;      // lista de assets importados
    std::vector<std::string> terminal; // linhas do terminal
    std::string terminalTag; // última tag de severidade
    std::string project;     // FIX 5: nome do projecto aberto
    std::string projectRoot; // B2: raiz do projecto ABERTO (caminho
                             //     completo) — o import SAF copia para aqui
    std::string scene;       // FIX 5: nome da cena activa
    u32        objectCount = 0;
    bool       dirty = false;
    bool       canUndo = false;
    bool       canRedo = false;
    int        tool = 0;
    int        nav = 0;      // B5: 0 orbitar 1 pan 2 zoom
    int        space = 0;    // 0 global 1 local
    bool       collidersOn = true; // FASE 4 (bloco 3): wireframes visíveis
    int        playMode = 0; // FASE 4 (bloco 4): 0 parado/1 a jogar/2 pausa
    bool       snapOn = false;
    f32        snapPos = 0, snapRot = 0, snapScale = 0;
};

Snapshot             g_snap;
std::mutex           g_snapMu;
std::string          g_pendingImport; // import SAF pendente (Java->SDL)
std::mutex           g_pendingImportMu;

// P2: resultado da última troca de projecto (Java pergunta no poll)
std::mutex g_switchMu;
bool       g_lastProjectSwitchOk = true;
char       g_lastProjectSwitchErr[128] = {};
// P4: resultado do último import GLB (mensagem mostrada no ecrã)
// P2: rebind dos assets ao trocar de projecto (registado pelo editor)
void (*g_assetsRebind)(const std::string& root) = nullptr;
va::AssetManager* g_assets = nullptr; // B3: import/play de assets (thread SDL)
// A3: true entre o DOWN (sem gizmo) e o UP — o up sem arrasto é TAP
bool g_tapArmed = false;

// ------------------------------------------------------------- helpers JSON

void JsonEscape(std::string& out, const std::string& s)
{
    for (char c : s)
    {
        switch (c)
        {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:
            if (static_cast<unsigned char>(c) < 0x20)
            {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            }
            else out += c;
        }
    }
}

std::string JsonStr(const std::string& s)
{
    std::string out = "\"";
    JsonEscape(out, s);
    out += "\"";
    return out;
}

/// Ícone por tipo de objecto (mesma fonte do catálogo — ETAPA 3).
std::string IconForObject(vo::VObject* obj)
{
    if (obj == nullptr) return "empty";
    if (obj->FindComponent<vo::VCamera>() != nullptr) return "camera";
    if (const auto* l = obj->FindComponent<vo::VLight>())
    {
        if (l->type == 0) return "light_dir";
        if (l->type == 1) return "light_point";
        return "light_spot";
    }
    if (const auto* mr = obj->FindComponent<vo::VMeshRenderer>())
        return mr->meshName; // cube/sphere/capsule/... (ícone por malha)
    return "empty";
}

/// Ícone para uma entrada do catálogo (menu "+").
std::string IconForType(const ved::ObjectTypeDesc& t)
{
    if (t.isCamera) return "camera";
    if (t.lightType != 255)
    {
        if (t.lightType == 0) return "light_dir";
        if (t.lightType == 1) return "light_point";
        return "light_spot";
    }
    return t.mesh[0] ? t.mesh : "empty";
}

void AppendObjectJson(std::string& out, vo::VObject* obj,
                      bool selected)
{
    out += "{\"id\":";
    out += std::to_string(obj->Id().Packed());
    out += ",\"name\":" + JsonStr(obj->Name());
    out += ",\"icon\":\"" + IconForObject(obj) + "\"";
    out += ",\"sel\":" + std::string(selected ? "1" : "0");
    out += ",\"children\":[";
    for (usize i = 0; i < obj->Children().size(); ++i)
    {
        if (i > 0) out += ",";
        AppendObjectJson(out, obj->Children()[i], selected);
    }
    out += "]}";
}

// FASE5 (gizmos): raio do toque (px da janela -> mundo) com a MESMA
// projecção do DESENHO — Runtime::ComputeViewProj (janela inteira,
// câmara da cena em play). O antigo usava a câmara orbital directamente
// e desalinhava do render em modo play.
ved::Ray TouchRay(f32 x, f32 y)
{
    if (g_rt == nullptr || g_rt->Render() == nullptr) return {};
    int lw = 0, lh = 0;
    if (g_rt->Platform() != nullptr &&
        g_rt->Platform()->NativeWindow().handle != nullptr)
    {
        SDL_GetWindowSize(static_cast<SDL_Window*>(
            g_rt->Platform()->NativeWindow().handle), &lw, &lh);
    }
    if (lw <= 0 || lh <= 0)
    {
        lw = static_cast<int>(g_rt->Render()->Width());
        lh = static_cast<int>(g_rt->Render()->Height());
    }
    return ved::ScreenPointToRay(x, y, static_cast<f32>(lw),
                                 static_cast<f32>(lh),
                                 g_rt->ComputeViewProj());
}

// FASE5 (gizmos): contexto de ecrã do toque (dp) — a mesma projecção
// do desenho + pixel do dedo + tolerância pela densidade do dispositivo
void PushAndroidTouchPick(ved::Editor* ed, f32 x, f32 y)
{
    if (ed == nullptr || g_rt == nullptr || g_rt->Render() == nullptr)
        return;
    int lw = 0, lh = 0;
    SDL_Window* win = nullptr;
    if (g_rt->Platform() != nullptr &&
        g_rt->Platform()->NativeWindow().handle != nullptr)
    {
        win = static_cast<SDL_Window*>(
            g_rt->Platform()->NativeWindow().handle);
        SDL_GetWindowSize(win, &lw, &lh);
    }
    if (lw <= 0 || lh <= 0)
    {
        lw = static_cast<int>(g_rt->Render()->Width());
        lh = static_cast<int>(g_rt->Render()->Height());
    }
    ved::ScreenPick ctx;
    ctx.viewProj = g_rt->ComputeViewProj();
    ctx.viewW = static_cast<f32>(lw);
    ctx.viewH = static_cast<f32>(lh);
    ctx.px = x;
    ctx.py = y;
    f32 dpi = 1.0f;
    if (win != nullptr)
    {
        dpi = SDL_GetWindowDisplayScale(win);
        if (dpi <= 0.0f) dpi = 1.0f;
    }
    ctx.tolPx = ed->GetGizmo().Style().touchPickDp * dpi;
    ed->SetTouchPick(ctx);
}

// ------------------------------------------------- processa um comando (SDL)
void ProcessCommand(const UiCommand& c)
{
    if (g_cmds == nullptr || g_rt == nullptr) return;
    ved::Editor* ed = g_cmds->CoreEditor();
    vs::SceneManager& scene = g_rt->Scene();

    const auto objFromPacked = [&](i64 packed) -> vo::VObject*
    {
        return scene.Find(vc::ObjectId{static_cast<u32>(packed & 0xFFFF'FFFFu),
                                       static_cast<u32>(packed >> 32)});
    };

    switch (c.type)
    {
    case CMD_SET_TOOL:      ed->SetTool(static_cast<ved::Tool>(c.a)); break;
    case CMD_SET_SPACE:
        ed->SetSpace(c.a == 0 ? ved::GizmoSpace::Global
                              : ved::GizmoSpace::Local);
        break;
    case CMD_TOGGLE_SNAP:   ed->SnapMut().enabled = (c.a != 0); break;
    case CMD_SNAP_VALUES:
        ed->SnapMut().positionStep   = c.f[0];
        ed->SnapMut().rotationStepDeg = c.f[1];
        ed->SnapMut().scaleStep      = c.f[2];
        break;
    case CMD_UNDO:          g_cmds->Undo(); break;
    case CMD_REDO:          g_cmds->Redo(); break;
    case CMD_SAVE:          g_cmds->SaveScene(); break;

    case CMD_CREATE_OBJECT:
    {
        const auto& catalog = ved::ObjectTypeCatalog();
        if (c.a >= 0 && static_cast<usize>(c.a) < catalog.size())
            g_cmds->CreateObjectByType(catalog[static_cast<usize>(c.a)].id);
        break;
    }

    case CMD_SELECT:
    {
        if (c.a == 0) g_cmds->ClearSelection();
        else if (vo::VObject* o = objFromPacked(c.a)) g_cmds->Select(o->Id());
        break;
    }

    case CMD_RENAME:
        if (vo::VObject* o = objFromPacked(c.a))
        {
            g_cmds->Select(o->Id());
            g_cmds->RenameSelected(c.text);
        }
        break;

    case CMD_DUPLICATE:     g_cmds->DuplicateSelected(); break;
    case CMD_DELETE:        g_cmds->DeleteSelected(); break;

    case CMD_CREATE_CHILD:
    {
        if (vo::VObject* parent = objFromPacked(c.a))
        {
            g_cmds->Select(parent->Id());
            g_cmds->CreateChild("Filho");
        }
        break;
    }

    case CMD_SET_TRS:
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* t = o->GetTransform())
            {
                t->position = {c.f[0], c.f[1], c.f[2]};
                t->rotation = vc::math::Quat::FromEulerDegrees(
                    {c.f[3], c.f[4], c.f[5]});
                t->scale = {c.f[6], c.f[7], c.f[8]};
            }
        }
        break;
    }

    case CMD_SET_LIGHT:
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* l = o->FindComponent<vo::VLight>())
            {
                l->color = {c.f[0], c.f[1], c.f[2]};
                l->intensity = c.f[3];
                l->range = c.f[4];
                l->outerCutoffDeg = c.f[5];
                l->innerCutoffDeg = c.f[6];
            }
        }
        break;
    }

    case CMD_TOGGLE_LIGHT_ENABLED:
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* l = o->FindComponent<vo::VLight>())
                l->enabled = !l->enabled;
        }
        break;
    }

    case CMD_FOCUS:         g_cmds->FocusSelected(); break;
    case CMD_RESET_VIEW:    g_cmds->ResetView(); break;

    case CMD_VIEWPORT_TOUCH:
    {
        // A3: toque na viewport (a UI Java já garantiu que NÃO é num
        // painel). DOWN tenta agarrar o gizmo ou ARMA o tap (a selecção
        // só acontece no up sem arrasto — orbitar/pan não desselecciona);
        // UP sem arrasto = TAP (selecciona/desselecciona).
        PushAndroidTouchPick(ed, c.f[0], c.f[1]); // FASE5: picking em dp
        const ved::Ray ray = TouchRay(c.f[0], c.f[1]);
        if (c.f[3] > 0.5f) // down
        {
            g_tapArmed = false;
            if (!ed->BeginGizmoDrag(ray))
            {
                ed->ViewportDown(ray);
                g_tapArmed = true;
            }
        }
        else
        {
            if (g_tapArmed) ed->ViewportTap(ray);
            g_tapArmed = false;
            ed->ViewportUp();
        }
        break;
    }

    case CMD_VIEWPORT_DRAG:
    {
        PushAndroidTouchPick(ed, c.f[0], c.f[1]); // FASE5: picking em dp
        const ved::Ray ray = TouchRay(c.f[0], c.f[1]);
        if (ed->State().gizmoDragging) ed->UpdateGizmoDrag(ray);
        else
        {
            // A3: arrasto do dedo ainda baixo => câmara (não é tap)
            if (g_tapArmed) ed->ViewportMove(ray);
            ed->UpdateGizmoHover(ray);
        }
        break;
    }

    case CMD_VIEWPORT_UP:
        // A3: up genérico (sem coordenadas — ex. cancelamento). O tap
        // só é avaliado no CMD_VIEWPORT_TOUCH(up), que traz x/y.
        g_tapArmed = false;
        ed->ViewportUp();
        break;

    case CMD_IMPORT_GLB:
    {
        std::lock_guard<std::mutex> lk(g_pendingImportMu);
        g_pendingImport = c.text;
        break;
    }

    case CMD_NEW_PROJECT:
    case CMD_OPEN_PROJECT:
        // P2 (SAF): troca de projecto pela camada PARTILHADA
        // (EditorCommands::SwitchProject). A Activity copiou o projecto
        // SAF para a pasta da app e passa a raiz em c.text; criar se
        // não existir (novo) / abrir (a = 1 => novo). O resultado vai
        // ao Java por g_lastProjectSwitch (notificada no próximo poll).
        // P1: desc é OUT-PARAM de cópia — o EditorCommands é o DONO
        // persistente do ProjectDesc (BindProject copia); antes o
        // m_project apontava para este desc LOCAL da stack (morto ao
        // sair do case) e o SaveScene seguinte usava memória pendurada.
        if (g_cmds != nullptr)
        {
            ved::ProjectDesc desc; // cópia do resultado (leitura apenas)
            const bool ok = g_cmds->SwitchProject(
                c.text, "Projeto", /*createIfMissing*/ c.a == 1, &desc,
                [](void*, const std::string& root)
                {
                    // rebind dos assets: o AssetManager global do editor
                    // (g_app) — via ponteiro registado em BindEditorUi
                    if (g_assetsRebind != nullptr)
                        g_assetsRebind(root);
                });
            (void)desc; // diagnóstico apenas: o dono é o EditorCommands
            std::lock_guard<std::mutex> lk(g_switchMu);
            g_lastProjectSwitchOk = ok;
            if (!ok) std::snprintf(g_lastProjectSwitchErr,
                                   sizeof(g_lastProjectSwitchErr),
                                   "impossivel abrir '%s'", c.text);
            else g_lastProjectSwitchErr[0] = '\0';
        }
        break;

    case CMD_CLEAR_TERMINAL:
        if (g_rt != nullptr) g_rt->Diag().ClearRing();
        break;

    case CMD_IMPORT_ASSET: // B3: imagem/audio -> assets do projecto
    {
        if (g_assets != nullptr)
        {
            const va::AssetResult r = g_assets->ImportAsset(c.text);
            vandroid::ReportImportResult(r.ok, r.ok ? "ok" : r.message);
        }
        break;
    }

    case CMD_PLAY_AUDIO: // B3: pre-audição pelo NUCLEO (SDL audio)
        if (g_assets != nullptr)
        {
            const std::string abs = g_assets->Resolve(c.text);
            vandroid::ReportImportResult(
                va::AudioPreview::Instance().Play(abs),
                va::AudioPreview::Instance().Name());
        }
        break;

    case CMD_STOP_AUDIO:
        va::AudioPreview::Instance().Stop();
        break;

    case CMD_JAVA_LOG: // B10: log Java -> ring do terminal do editor
        if (g_rt != nullptr)
            g_rt->Diag().Report(
                c.f[0] >= 3.0f ? vd::Severity::Error
                             : c.f[0] >= 2.0f ? vd::Severity::Warning
                                              : vd::Severity::Info,
                VYGO_DIAG_CODE(UI, 9),
                std::string("[Java] ") + c.text);
        break;

    case CMD_SET_NAV: // B5: ferramenta de navegacao da camara (1 dedo)
        if (g_rt != nullptr)
            g_rt->SetCameraNavMode(static_cast<vo::CamNav>(c.a));
        break;

    case CMD_TOGGLE_ACTIVE: // B2: activo do objecto (componentes on/off)
        if (vo::VObject* o = objFromPacked(c.a)) ed->ToggleActive(o->Id());
        break;

    case CMD_SET_BODY: // FASE 4 (bloco 2): propriedades do corpo
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* b = o->FindComponent<vo::VBody>())
            {
                b->mass = std::max(c.f[0], 0.01f);
                b->friction = c.f[1];
                b->restitution = c.f[2];
                b->gravityOn = c.f[3] > 0.5f;
            }
        }
        break;
    }

    case CMD_SET_BODY_TYPE: // FASE 4 (bloco 2): tipo de movimento
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* b = o->FindComponent<vo::VBody>())
            {
                const int t = static_cast<int>(c.f[0]);
                if (t >= 0 && t <= 2) b->type = static_cast<u8>(t);
            }
        }
        break;
    }

    case CMD_SET_COLLIDER_SHAPE: // FASE 4 (bloco 3)
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* cl = o->FindComponent<vo::VCollider>())
            {
                const int s = static_cast<int>(c.f[0]);
                if (s >= 0 && s <= 4) cl->shape = static_cast<u8>(s);
            }
        }
        break;
    }

    case CMD_SET_COLLIDER_SIZE:
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* cl = o->FindComponent<vo::VCollider>())
                cl->size = {c.f[0], c.f[1], c.f[2]};
        }
        break;
    }

    case CMD_SET_COLLIDER_OFFSET:
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* cl = o->FindComponent<vo::VCollider>())
                cl->offset = {c.f[0], c.f[1], c.f[2]};
        }
        break;
    }

    case CMD_SET_COLLIDER_ROT:
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* cl = o->FindComponent<vo::VCollider>())
                cl->offsetEulerDeg = {c.f[0], c.f[1], c.f[2]};
        }
        break;
    }

    case CMD_SET_COLLIDER_TRIGGER:
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* cl = o->FindComponent<vo::VCollider>())
                cl->trigger = c.f[0] > 0.5f;
        }
        break;
    }

    case CMD_SET_COLLIDER_MESH:
    {
        if (vo::VObject* o = objFromPacked(c.a))
        {
            if (auto* cl = o->FindComponent<vo::VCollider>())
                cl->meshName = c.text;
        }
        break;
    }

    case CMD_SET_COLLIDERS_VISIBLE: // botão mostrar/esconder (global)
        ed->SetCollidersVisible(c.a != 0);
        break;

    case CMD_PLAY: // FASE 4 (bloco 4): mesma fachada da UI ImGui
        if (!g_cmds->IsPlaying()) g_cmds->EnterPlay();
        break;

    case CMD_PLAY_PAUSE:
        if (g_cmds->PlayStateNow() == ved::PlayState::Playing)
            g_cmds->PausePlay();
        else if (g_cmds->PlayStateNow() == ved::PlayState::Paused)
            g_cmds->ResumePlay();
        break;

    case CMD_PLAY_STOP:
        g_cmds->StopPlay();
        break;

    case CMD_ADD_COMPONENT: // B2: "+ Componente" funcional
        if (vo::VObject* o = objFromPacked(c.a))
            ed->AddComponent(o->Id(), c.text);
        break;

    default: break;
    }
}

// ------------------------------------------------- snapshot por frame (SDL)
void BuildSnapshot()
{
    if (g_rt == nullptr || g_cmds == nullptr) return;
    ved::Editor* ed = g_cmds->CoreEditor();
    vs::SceneManager& scene = g_rt->Scene();
    const ved::EditorState& st = ed->State();

    Snapshot s;
    s.dirty = g_cmds->Dirty();
    s.canUndo = g_cmds->CanUndo();
    s.canRedo = g_cmds->CanRedo();
    s.objectCount = scene.ObjectCount();
    // FIX 5: nome REAL do projecto e da cena para a topbar Android
    if (const ved::ProjectDesc* p = g_cmds->Project(); p != nullptr)
    {
        s.project = p->name;
        if (s.project.empty()) // fallback: última pasta da raiz
        {
            const std::string& rd = p->rootDir;
            const usize slash = rd.find_last_of('/');
            s.project = (slash == std::string::npos) ? rd
                        : rd.substr(slash + 1);
        }
        // B2: raiz completa do projecto aberto — a Activity copia o
        // ficheiro SAF para <raiz>/Assets/Imported (antes copiava SEMPRE
        // para MeuProjeto, mesmo com outro projecto aberto)
        s.projectRoot = p->rootDir;
    }
    s.scene = scene.Name();
    s.tool = static_cast<int>(st.tool);
    s.nav = static_cast<int>(g_rt->CameraNavMode());
    s.space = (st.space == ved::GizmoSpace::Local) ? 1 : 0;
    s.collidersOn = ed->CollidersVisible(); // FASE 4 (bloco 3)
    s.playMode = static_cast<int>(g_cmds->PlayStateNow()); // FASE 4 (b4)
    s.snapOn = ed->Snap().enabled;
    s.snapPos = ed->Snap().positionStep;
    s.snapRot = ed->Snap().rotationStepDeg;
    s.snapScale = ed->Snap().scaleStep;

    // hierarquia
    s.hierarchy = "{\"objects\":[";
    bool first = true;
    for (vo::VObject* root : scene.Roots())
    {
        if (!first) s.hierarchy += ",";
        first = false;
        AppendObjectJson(s.hierarchy, root,
                         st.selected == root->Id());
    }
    s.hierarchy += "]}";

    // inspector do seleccionado
    if (vo::VObject* sel = ed->Selected())
    {
        const auto* t = sel->GetTransform();
        const vc::math::Vec3 euler = t->rotation.ToEulerDegrees();
        s.inspector = "{\"id\":" + std::to_string(sel->Id().Packed());
        s.inspector += ",\"name\":" + JsonStr(sel->Name());
        // B2: activo = algum componente não-transform ligado
        bool anyEnabled = false;
        for (auto& c : sel->Components())
            if (c->Kind() != vo::ComponentKind::Transform && c->Enabled())
            { anyEnabled = true; break; }
        s.inspector += ",\"active\":" + std::string(anyEnabled ? "1" : "0");
        s.inspector += ",\"pos\":[" + std::to_string(t->position.x) + "," +
                       std::to_string(t->position.y) + "," +
                       std::to_string(t->position.z) + "]";
        s.inspector += ",\"rot\":[" + std::to_string(euler.x) + "," +
                       std::to_string(euler.y) + "," +
                       std::to_string(euler.z) + "]";
        s.inspector += ",\"scale\":[" + std::to_string(t->scale.x) + "," +
                       std::to_string(t->scale.y) + "," +
                       std::to_string(t->scale.z) + "]";
        s.inspector += ",\"icon\":\"" + IconForObject(sel) + "\"";
        // componentes
        s.inspector += ",\"comps\":[";
        bool cf = true;
        if (sel->FindComponent<vo::VMeshRenderer>() != nullptr)
        {
            s.inspector += "{\"type\":\"mesh\"}";
            cf = false;
        }
        if (sel->FindComponent<vo::VCamera>() != nullptr)
        {
            if (!cf) s.inspector += ",";
            s.inspector += "{\"type\":\"camera\"}";
            cf = false;
        }
        if (const auto* l = sel->FindComponent<vo::VLight>())
        {
            if (!cf) s.inspector += ",";
            s.inspector += "{\"type\":\"light\",\"ltype\":" +
                           std::to_string(l->type) +
                           ",\"color\":[" + std::to_string(l->color.x) + "," +
                           std::to_string(l->color.y) + "," +
                           std::to_string(l->color.z) + "]" +
                           ",\"intensity\":" + std::to_string(l->intensity) +
                           ",\"range\":" + std::to_string(l->range) +
                           ",\"inner\":" + std::to_string(l->innerCutoffDeg) +
                           ",\"outer\":" + std::to_string(l->outerCutoffDeg) +
                           ",\"on\":" + std::string(l->enabled ? "1" : "0") +
                           "}";
            cf = false;
        }
        // FASE 4 (bloco 2): corpo físico (inspector Android)
        if (const auto* b = sel->FindComponent<vo::VBody>())
        {
            if (!cf) s.inspector += ",";
            s.inspector += "{\"type\":\"body\",\"btype\":" +
                           std::to_string(b->type) +
                           ",\"mass\":" + std::to_string(b->mass) +
                           ",\"friction\":" + std::to_string(b->friction) +
                           ",\"restitution\":" +
                           std::to_string(b->restitution) +
                           ",\"gravOn\":" +
                           std::string(b->gravityOn ? "1" : "0") +
                           "}";
            cf = false;
        }
        // FASE 4 (bloco 3): colisor (inspector Android)
        if (const auto* c = sel->FindComponent<vo::VCollider>())
        {
            if (!cf) s.inspector += ",";
            s.inspector += "{\"type\":\"collider\",\"shape\":" +
                           std::to_string(c->shape) +
                           ",\"size\":[" + std::to_string(c->size.x) + "," +
                           std::to_string(c->size.y) + "," +
                           std::to_string(c->size.z) + "]" +
                           ",\"offset\":[" + std::to_string(c->offset.x) +
                           "," + std::to_string(c->offset.y) + "," +
                           std::to_string(c->offset.z) + "]" +
                           ",\"rot\":[" + std::to_string(c->offsetEulerDeg.x) +
                           "," + std::to_string(c->offsetEulerDeg.y) + "," +
                           std::to_string(c->offsetEulerDeg.z) + "]" +
                           ",\"trigger\":" +
                           std::string(c->trigger ? "1" : "0") +
                           ",\"mesh\":" + JsonStr(c->meshName) + "}";
        }
        s.inspector += "]}";
    }
    else s.inspector = "{}";

    // terminal (últimos 200 registos do ring de diagnóstico)
    // P4: linhas LIMPAR — sem duplicados (o eco do ConsoleSink já é
    // filtrado no StdioCapture), sem códigos ANSI (StripAnsiEscapes) e
    // com HORA de parede (HH:MM:SS) à frente.
    if (const vd::RingBufferSink* ring = g_rt->Diag().Ring())
    {
        const auto& recs = ring->Records();
        const usize start = (recs.size() > 200) ? recs.size() - 200 : 0;
        for (usize i = start; i < recs.size(); ++i)
        {
            const vd::Record& r = recs[i];
            std::string line = std::string(vd::ToString(r.severity)) + " " +
                               r.code.ToString() + ": " + r.message;
            if (!r.detail.empty()) line += " [" + r.detail + "]";
            // P4: hora de parede (relógio real do dispositivo) — o
            // timestamp do Record é em segundos-desde-arranque, pouco
            // útil para o utilizador saber QUANDO aconteceu.
            {
                char hh[16];
                const std::time_t now = std::time(nullptr);
                std::tm tmv{};
#ifdef _WIN32
                localtime_s(&tmv, &now);
#else
                localtime_r(&now, &tmv);
#endif
                std::snprintf(hh, sizeof(hh), "%02d:%02d:%02d ",
                              tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
                line = std::string(hh) + line;
            }
            // P4: garantir que nenhum escape ANSI escapa (linhas
            // capturadas de terceiros já vêm limpas do StdioCapture;
            // esta é a defesa em profundidade da UI)
            line = vd::StripAnsiEscapes(line);
            s.terminal.push_back(std::move(line));
        }
    }

    {
        std::lock_guard<std::mutex> lk(g_snapMu);
        g_snap = std::move(s);
    }
}

} // namespace

// ----------------------------------------------------- API usada pelo editor

namespace vygo::vandroid
{

/// Chamado pelo arranque do editor (vygo-editor.cpp, Android): liga a
/// bridge ao runtime + camada de comandos e devolve true se a UI nativa
/// deve substituir o ImGui (EditorFrameHook passa a não desenhar UI).
bool BindEditorUi(vrt::Runtime* rt, ved::EditorCommands* cmds)
{
    g_rt = rt;
    g_cmds = cmds;
    VYGO_LOG("ETAPA2: UI nativa Android ligada (Java Views via JNI)");
    return true;
}

/// Consome comandos pendentes + constrói o snapshot. Chamado NO hook do
/// frame do editor (thread SDL), antes do render.
void PumpAndroidUi()
{
    UiCommand c;
    while (TakeCommand(&c)) ProcessCommand(c);
    BuildSnapshot();
}

/// Import SAF pendente (a Activity copiou o ficheiro para a pasta do
/// projecto). O AssetManager importa no thread SDL (falha controlada).
std::string TakePendingImport()
{
    std::lock_guard<std::mutex> lk(g_pendingImportMu);
    std::string out;
    out.swap(g_pendingImport);
    return out;
}

/// P2: o editor regista como religar os assets (AssetManager do g_app)
/// quando a bridge troca de projecto (SwitchProject).
void SetAssetsRebind(void (*fn)(const std::string& rootDir))
{
    g_assetsRebind = fn;
}

// P4: resultado do import (definição — a declaração vem do header, na
// namespace vandroid; os globais vivem na anonymous namespace do TOPO,
// visíveis no ficheiro todo)
void ReportImportResult(bool ok, const std::string& message)
{
    std::lock_guard<std::mutex> lk(g_importMsgMu);
    g_lastImportOk = ok;
    std::snprintf(g_lastImportMsg, sizeof(g_lastImportMsg), "%s",
                  message.c_str());
}

/// B3: o editor regista o AssetManager (import de imagem/audio e
/// pre-audição correm NO THREAD SDL pela camada partilhada).
void SetAssetsManager(va::AssetManager* am)
{
    g_assets = am;
}

// P3: rect livre da viewport (UI nativa -> editor). O setter corre no
// thread UI do Android; o hook do frame (thread SDL) consome com
// TakeAndroidViewportRect — sem locks na leitura do g_app depois de
// aplicado.
namespace
{
std::mutex g_vpRectMu;
float g_vpRect[4] = {0, 0, 0, 0};
bool  g_vpRectPending = false;
}

void SetAndroidViewportRect(float x, float y, float w, float h)
{
    std::lock_guard<std::mutex> lk(g_vpRectMu);
    g_vpRect[0] = x; g_vpRect[1] = y; g_vpRect[2] = w; g_vpRect[3] = h;
    g_vpRectPending = true;
}

bool TakeAndroidViewportRect(float* outX, float* outY,
                             float* outW, float* outH)
{
    std::lock_guard<std::mutex> lk(g_vpRectMu);
    if (!g_vpRectPending) return false;
    g_vpRectPending = false;
    if (outX) *outX = g_vpRect[0];
    if (outY) *outY = g_vpRect[1];
    if (outW) *outW = g_vpRect[2];
    if (outH) *outH = g_vpRect[3];
    return true;
}

} // namespace vygo::vandroid

// ================================================ JNI exports (Java -> C++)

extern "C"
{

// Estado geral (poll da UI Java, ~10 Hz)
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_state(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> lk(g_snapMu);
    std::string json = "{";
    json += "\"dirty\":" + std::string(g_snap.dirty ? "1" : "0");
    json += ",\"count\":" + std::to_string(g_snap.objectCount);
    json += ",\"tool\":" + std::to_string(g_snap.tool);
    json += ",\"space\":" + std::to_string(g_snap.space);
    json += ",\"canUndo\":" + std::string(g_snap.canUndo ? "1" : "0");
    json += ",\"canRedo\":" + std::string(g_snap.canRedo ? "1" : "0");
    json += ",\"snapOn\":" + std::string(g_snap.snapOn ? "1" : "0");
    json += ",\"snapPos\":" + std::to_string(g_snap.snapPos);
    json += ",\"snapRot\":" + std::to_string(g_snap.snapRot);
    json += ",\"snapScale\":" + std::to_string(g_snap.snapScale);
    // FIX 5: nome real do projecto/cena (topbar Android)
    json += ",\"nav\":" + std::to_string(g_snap.nav);
    // FASE 4 (bloco 3): colisores visíveis (botão mostrar/esconder)
    json += ",\"colliders\":" +
            std::string(g_snap.collidersOn ? "1" : "0");
    // FASE 4 (bloco 4): modo play (0 parado/1 a jogar/2 pausado)
    json += ",\"playMode\":" + std::to_string(g_snap.playMode);
    json += ",\"project\":" + JsonStr(g_snap.project);
    json += ",\"scene\":" + JsonStr(g_snap.scene);
    json += "}";
    return env->NewStringUTF(json.c_str());
}

// Hierarquia (árvore completa com ícones)
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_hierarchy(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> lk(g_snapMu);
    return env->NewStringUTF(g_snap.hierarchy.c_str());
}

// B2: raiz completa do projecto ABERTO ("" se nenhum). A Activity copia
// o ficheiro do selector SAF para <raiz>/Assets/Imported — antes copiava
// SEMPRE para AndroidFilesDir()/MeuProjeto (nativeGetFilesRoot) e o
// asset "desaparecia" com outro projecto aberto.
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_getCurrentProjectRoot(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> lk(g_snapMu);
    return env->NewStringUTF(g_snap.projectRoot.c_str());
}

// Inspector (objecto seleccionado)
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_inspector(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> lk(g_snapMu);
    return env->NewStringUTF(g_snap.inspector.c_str());
}

// Terminal (linhas separadas por \n)
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_terminal(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> lk(g_snapMu);
    std::string all;
    for (const std::string& l : g_snap.terminal)
    {
        if (!all.empty()) all += "\n";
        all += l;
    }
    return env->NewStringUTF(all.c_str());
}

// Catálogo de tipos (menu "+"): pares id|nome|categoria|ícone \n
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_objectCatalog(JNIEnv* env, jclass)
{
    std::string all;
    for (const ved::ObjectTypeDesc& t : ved::ObjectTypeCatalog())
    {
        if (!all.empty()) all += "\n";
        all += std::string(t.id) + "|" + t.name + "|" + t.category +
               "|" + (t.mesh[0] ? t.mesh : IconForType(t));
    }
    return env->NewStringUTF(all.c_str());
}

// B3: assets do projecto (varrimento Assets/ com cache 1 s): linhas
// "path|kind|meta|cached" (kind: 0 model, 1 texture, 2 audio)
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_getAssets(JNIEnv* env, jclass)
{
    static std::mutex s_mu;
    static double s_last = -1e9;
    static std::string s_cached;
    std::lock_guard<std::mutex> lk(s_mu);
    const double now = SDL_GetTicks() / 1000.0;
    if (now - s_last < 1.0 && !s_cached.empty())
        return env->NewStringUTF(s_cached.c_str());
    s_last = now;
    s_cached.clear();
    if (g_assets != nullptr)
        for (const va::AssetInfo& a : g_assets->ProjectAssets())
        {
            if (!s_cached.empty()) s_cached += "\n";
            s_cached += a.path + "|" + std::to_string(static_cast<int>(a.kind))
                      + "|" + a.meta + "|" + (a.cached ? "1" : "0");
        }
    return env->NewStringUTF(s_cached.c_str());
}

// B5: ferramenta de navegacao da camara para o ARRASTO de 1 dedo
JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setCameraNav(JNIEnv*, jclass, jint nav)
{
    UiCommand c; c.type = CMD_SET_NAV; c.a = nav; PostCommand(c);
}

// P3 (alinhamento toque/viewport/raio com painéis abertos): a UI nativa
// comunica o rect LIVRE da viewport (px lógicos da janela SDL, sem os
// painéis Android Views). O editor usa-o no CursorRay e no ASPECTO da
// câmara — o raio nasce do rect visível, não da janela inteira.
// Chamado do thread UI a cada mudança de painéis; valores <=0 => volta
// ao default (janela inteira).
JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setViewportRect(JNIEnv*, jclass,
                                               jfloat x, jfloat y,
                                               jfloat w, jfloat h)
{
    vandroid::SetAndroidViewportRect(x, y, w, h);
}

// B10: log Java (erros/toasts) para o terminal do editor (núcleo)
JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_javaLog(JNIEnv* env, jclass, jint severity,
                                       jstring tag, jstring message)
{
    UiCommand c; c.type = CMD_JAVA_LOG; c.f[0] = static_cast<f32>(severity);
    const char* t = env->GetStringUTFChars(tag, nullptr);
    const char* m = env->GetStringUTFChars(message, nullptr);
    std::snprintf(c.text, sizeof(c.text), "%s: %s", t ? t : "", m ? m : "");
    if (t != nullptr) env->ReleaseStringUTFChars(tag, t);
    if (m != nullptr) env->ReleaseStringUTFChars(message, m);
    PostCommand(c);
}

// --- comandos (post para o thread SDL) ---

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setTool(JNIEnv*, jclass, jint tool)
{
    UiCommand c; c.type = CMD_SET_TOOL; c.a = tool; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setSpace(JNIEnv*, jclass, jint space)
{
    UiCommand c; c.type = CMD_SET_SPACE; c.a = space; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_toggleSnap(JNIEnv*, jclass, jboolean on)
{
    UiCommand c; c.type = CMD_TOGGLE_SNAP; c.a = on ? 1 : 0; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setSnapValues(JNIEnv*, jclass, jfloat pos,
                                             jfloat rot, jfloat scale)
{
    UiCommand c; c.type = CMD_SNAP_VALUES;
    c.f[0] = pos; c.f[1] = rot; c.f[2] = scale; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_undo(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_UNDO; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_redo(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_REDO; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_save(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_SAVE; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_createObject(JNIEnv*, jclass, jint index)
{
    UiCommand c; c.type = CMD_CREATE_OBJECT; c.a = index; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_select(JNIEnv*, jclass, jlong packed)
{
    UiCommand c; c.type = CMD_SELECT; c.a = packed; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_rename(JNIEnv* env, jclass, jlong packed,
                                      jstring name)
{
    UiCommand c; c.type = CMD_RENAME; c.a = packed;
    const char* utf = env->GetStringUTFChars(name, nullptr);
    if (utf != nullptr)
    {
        std::snprintf(c.text, sizeof(c.text), "%s", utf);
        env->ReleaseStringUTFChars(name, utf);
    }
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_duplicate(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_DUPLICATE; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_deleteSelected(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_DELETE; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_createChild(JNIEnv*, jclass, jlong packed)
{
    UiCommand c; c.type = CMD_CREATE_CHILD; c.a = packed; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setTransform(JNIEnv*, jclass, jlong packed,
    jfloat px, jfloat py, jfloat pz,
    jfloat rx, jfloat ry, jfloat rz,
    jfloat sx, jfloat sy, jfloat sz)
{
    UiCommand c; c.type = CMD_SET_TRS; c.a = packed;
    c.f[0] = px; c.f[1] = py; c.f[2] = pz;
    c.f[3] = rx; c.f[4] = ry; c.f[5] = rz;
    c.f[6] = sx; c.f[7] = sy; c.f[8] = sz;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setLight(JNIEnv*, jclass, jlong packed,
    jfloat r, jfloat g, jfloat b, jfloat intensity, jfloat range,
    jfloat outerDeg, jfloat innerDeg)
{
    UiCommand c; c.type = CMD_SET_LIGHT; c.a = packed;
    c.f[0] = r; c.f[1] = g; c.f[2] = b; c.f[3] = intensity;
    c.f[4] = range; c.f[5] = outerDeg; c.f[6] = innerDeg;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_toggleLightEnabled(JNIEnv*, jclass, jlong packed)
{
    UiCommand c; c.type = CMD_TOGGLE_LIGHT_ENABLED; c.a = packed;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_focus(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_FOCUS; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_resetView(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_RESET_VIEW; PostCommand(c);
}

// --- gestos da viewport (a UI Java filtra painéis; só chega o que é
//     da viewport) ---

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_viewportTouch(JNIEnv*, jclass, jfloat x,
                                             jfloat y, jboolean down)
{
    UiCommand c; c.type = CMD_VIEWPORT_TOUCH;
    c.f[0] = x; c.f[1] = y; c.f[2] = 0; c.f[3] = down ? 1.0f : 0.0f;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_viewportDrag(JNIEnv*, jclass, jfloat x,
                                            jfloat y)
{
    UiCommand c; c.type = CMD_VIEWPORT_DRAG; c.f[0] = x; c.f[1] = y;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_viewportUp(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_VIEWPORT_UP; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_importGlb(JNIEnv* env, jclass, jstring relPath)
{
    UiCommand c; c.type = CMD_IMPORT_GLB;
    const char* utf = env->GetStringUTFChars(relPath, nullptr);
    if (utf != nullptr)
    {
        std::snprintf(c.text, sizeof(c.text), "%s", utf);
        env->ReleaseStringUTFChars(relPath, utf);
    }
    PostCommand(c);
}

// Autosave síncrono: chamado do onPause da Activity (thread UI). O
// evento WILL_ENTER_BACKGROUND pode nunca chegar a ser processado
// (o SDL bloqueia o thread SDL no pause) — gravar AQUI garante que a
// cena está no disco mesmo que o Android mate o processo em seguida.
// Thread-safety: o thread SDL está bloqueado no pause quando isto
// corre (o pause é sequencial na Activity); o pior caso é gravar o
// estado do último frame completo.
// FASE5/P5: a jogar já NÃO se ignora o autosave — grava a cena de
// ANTES do play (o snapshot do PlayMode), nunca o estado simulado,
// preservando o indicador de alterações. O MESMO comando partilhado
// do desktop (EditorCommands::BackgroundSave).
JNIEXPORT void JNICALL
Java_com_vygo_engine_MainActivity_nativeSaveNow(JNIEnv*, jclass)
{
    if (g_cmds != nullptr)
    {
        if (!g_cmds->BackgroundSave())
            VYGO_LOG("autosave onPause: falha ao gravar cena");
        else if (g_cmds->IsPlaying())
            VYGO_LOG("autosave onPause: cena PRE-PLAY gravada (a jogar)");
        else
            VYGO_LOG("autosave onPause: cena gravada");
    }
}

// Terminal: limpar o ring de diagnóstico (botão "Limpar" da folha
// inferior). Vai pela FILA de comandos: o ClearRing corre no thread
// SDL (junto ao BuildSnapshot), sem corrida com a iteração do ring.
JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_clearTerminal(JNIEnv*, jclass)
{
    UiCommand c;
    c.type = CMD_CLEAR_TERMINAL;
    PostCommand(c);
}

// ---- P2: troca de projecto (Activity copiou do SAF para a app) ----------

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_switchProject(JNIEnv* env, jclass,
                                             jstring rootDir, jint isNew)
{
    UiCommand c;
    c.type = CMD_NEW_PROJECT; // mesmo caso: cria se não existir (a=1)
    c.a = isNew;
    const char* utf = env->GetStringUTFChars(rootDir, nullptr);
    if (utf != nullptr)
    {
        std::snprintf(c.text, sizeof(c.text), "%s", utf);
        env->ReleaseStringUTFChars(rootDir, utf);
    }
    PostCommand(c);
}

// ---- P2/P4: resultados (poll Java) --------------------------------------

/// P2: resultado da última troca de projecto: "ok" | "erro: motivo".
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_projectSwitchResult(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> lk(g_switchMu);
    std::string r = g_lastProjectSwitchOk
        ? "ok"
        : std::string("erro: ") + g_lastProjectSwitchErr;
    return env->NewStringUTF(r.c_str());
}

/// P4: resultado do último import GLB: "ok" | "erro: motivo".
JNIEXPORT jstring JNICALL
Java_com_vygo_engine_EditorJni_importResult(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> lk(g_importMsgMu);
    std::string r = g_lastImportOk
        ? "ok"
        : std::string("erro: ") + g_lastImportMsg;
    return env->NewStringUTF(r.c_str());
}

// ---- B2: inspector (activo + adicionar componente) ----------------------

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_toggleActive(JNIEnv*, jclass, jlong packed)
{
    UiCommand c; c.type = CMD_TOGGLE_ACTIVE; c.a = packed; PostCommand(c);
}

JNIEXPORT jboolean JNICALL
Java_com_vygo_engine_EditorJni_addComponent(JNIEnv* env, jclass,
                                            jlong packed, jstring type)
{
    // valida o tipo AQUI (a adição real corre no thread SDL)
    const char* utf = env->GetStringUTFChars(type, nullptr);
    if (utf == nullptr) return JNI_FALSE;
    const std::string t = utf;
    env->ReleaseStringUTFChars(type, utf);
    const bool known = (t == "mesh" || t == "mesh_renderer" ||
                        t == "camera" || t == "light_dir" ||
                        t == "light_point" || t == "light_spot" ||
                        t == "light" ||
                        t == "body" || // FASE 4 (bloco 2)
                        t == "collider_box" || t == "collider_sphere" ||
                        t == "collider_capsule" || t == "collider_plane" ||
                        t == "collider_mesh"); // FASE 4 (bloco 3)
    if (!known) return JNI_FALSE;
    UiCommand c; c.type = CMD_ADD_COMPONENT; c.a = packed;
    std::snprintf(c.text, sizeof(c.text), "%s", t.c_str());
    PostCommand(c);
    return JNI_TRUE;
}

// ---- FASE 4 (bloco 2): corpo físico (inspector Android) --------------------

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setBody(JNIEnv*, jclass, jlong packed,
                                       jfloat mass, jfloat friction,
                                       jfloat restitution, jboolean gravOn)
{
    UiCommand c; c.type = CMD_SET_BODY; c.a = packed;
    c.f[0] = mass; c.f[1] = friction;
    c.f[2] = restitution; c.f[3] = gravOn ? 1.0f : 0.0f;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setBodyType(JNIEnv*, jclass, jlong packed,
                                           jint type)
{
    UiCommand c; c.type = CMD_SET_BODY_TYPE; c.a = packed;
    c.f[0] = static_cast<f32>(type);
    PostCommand(c);
}

// ---- FASE 4 (bloco 3): colisor (inspector Android) -------------------------

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setColliderShape(JNIEnv*, jclass,
                                                jlong packed, jint shape)
{
    UiCommand c; c.type = CMD_SET_COLLIDER_SHAPE; c.a = packed;
    c.f[0] = static_cast<f32>(shape);
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setColliderSize(JNIEnv*, jclass,
                                               jlong packed, jfloat sx,
                                               jfloat sy, jfloat sz)
{
    UiCommand c; c.type = CMD_SET_COLLIDER_SIZE; c.a = packed;
    c.f[0] = sx; c.f[1] = sy; c.f[2] = sz;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setColliderOffset(JNIEnv*, jclass,
                                                 jlong packed, jfloat ox,
                                                 jfloat oy, jfloat oz)
{
    UiCommand c; c.type = CMD_SET_COLLIDER_OFFSET; c.a = packed;
    c.f[0] = ox; c.f[1] = oy; c.f[2] = oz;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setColliderRotation(JNIEnv*, jclass,
                                                   jlong packed, jfloat rx,
                                                   jfloat ry, jfloat rz)
{
    UiCommand c; c.type = CMD_SET_COLLIDER_ROT; c.a = packed;
    c.f[0] = rx; c.f[1] = ry; c.f[2] = rz;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setColliderTrigger(JNIEnv*, jclass,
                                                  jlong packed,
                                                  jboolean on)
{
    UiCommand c; c.type = CMD_SET_COLLIDER_TRIGGER; c.a = packed;
    c.f[0] = on ? 1.0f : 0.0f;
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setColliderMesh(JNIEnv* env, jclass,
                                               jlong packed, jstring mesh)
{
    UiCommand c; c.type = CMD_SET_COLLIDER_MESH; c.a = packed;
    const char* utf = env->GetStringUTFChars(mesh, nullptr);
    if (utf != nullptr)
    {
        std::snprintf(c.text, sizeof(c.text), "%s", utf);
        env->ReleaseStringUTFChars(mesh, utf);
    }
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setCollidersVisible(JNIEnv*, jclass,
                                                   jboolean on)
{
    UiCommand c; c.type = CMD_SET_COLLIDERS_VISIBLE;
    c.a = on ? 1 : 0;
    PostCommand(c);
}

// ---- FASE 4 (bloco 4): modo play (ecrã inteiro pela câmara da cena) ------

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_play(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_PLAY; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_pausePlay(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_PLAY_PAUSE; PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_stopPlay(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_PLAY_STOP; PostCommand(c);
}

// ---- B4: definições (grelha + sensibilidade da câmara) ------------------

// B3: import de imagem/audio (caminho JA copiado para o projecto)
JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_importAsset(JNIEnv* env, jclass, jstring relPath)
{
    UiCommand c; c.type = CMD_IMPORT_ASSET;
    const char* utf = env->GetStringUTFChars(relPath, nullptr);
    if (utf != nullptr)
    {
        std::snprintf(c.text, sizeof(c.text), "%s", utf);
        env->ReleaseStringUTFChars(relPath, utf);
    }
    PostCommand(c);
}

// B3: pre-audição de áudio (núcleo partilhado)
JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_playAudio(JNIEnv* env, jclass, jstring relPath)
{
    UiCommand c; c.type = CMD_PLAY_AUDIO;
    const char* utf = env->GetStringUTFChars(relPath, nullptr);
    if (utf != nullptr)
    {
        std::snprintf(c.text, sizeof(c.text), "%s", utf);
        env->ReleaseStringUTFChars(relPath, utf);
    }
    PostCommand(c);
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_stopAudio(JNIEnv*, jclass)
{
    UiCommand c; c.type = CMD_STOP_AUDIO; PostCommand(c);
}

JNIEXPORT jboolean JNICALL
Java_com_vygo_engine_EditorJni_getGridVisible(JNIEnv*, jclass)
{
    return (g_rt != nullptr && g_rt->SceneRenderer() != nullptr &&
            g_rt->SceneRenderer()->GridVisible()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setGridVisible(JNIEnv*, jclass, jboolean on)
{
    if (g_rt != nullptr && g_rt->SceneRenderer() != nullptr)
        g_rt->SceneRenderer()->SetGridVisible(on == JNI_TRUE);
}

JNIEXPORT jfloat JNICALL
Java_com_vygo_engine_EditorJni_getCameraSensitivity(JNIEnv*, jclass)
{
    return (g_rt != nullptr) ? g_rt->EditorCamera().Sensitivity() : 1.0f;
}

JNIEXPORT void JNICALL
Java_com_vygo_engine_EditorJni_setCameraSensitivity(JNIEnv*, jclass,
                                                    jfloat multiplier)
{
    if (g_rt != nullptr)
        g_rt->EditorCamera().SetSensitivity(multiplier);
}

} // extern "C"
