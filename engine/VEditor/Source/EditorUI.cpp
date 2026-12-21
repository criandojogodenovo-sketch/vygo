// VYGO Engine — VEditor/Source/EditorUI.cpp
// Dear ImGui: tema VYGO (grafite/preto + vermelho), painéis do editor.
// Regra: esta camada NÃO modifica a cena diretamente — chama sempre a
// API do Editor (core), que valida tudo.

#include "VEditor/EditorUI.hpp"
#include "VPlatform/PlatformAndroid.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VAssets/AssetManager.hpp"
#include "VAssets/AssetPath.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <cstdio>
#include <cstdlib>
#include "VRenderer/SceneRenderer.hpp"
#include "VRenderer/RenderSystem.hpp"

#include <imgui.h>
#include <cstring>

namespace vygo::ved
{

using vygo::vo::VObject;
using namespace vygo::vc::math;

namespace
{

// paleta VYGO
constexpr f32 kBgDim[4]     = {0.055f, 0.059f, 0.075f, 1.0f}; // #0E0F13
constexpr f32 kBgPanel[4]   = {0.086f, 0.094f, 0.114f, 1.0f}; // #16181D
constexpr f32 kBgPanelHi[4] = {0.125f, 0.137f, 0.165f, 1.0f}; // #20232A
constexpr f32 kRed[4]       = {0.863f, 0.106f, 0.165f, 1.0f}; // #DC1B2A VYGO
constexpr f32 kText[4]      = {0.898f, 0.902f, 0.914f, 1.0f};
constexpr f32 kTextDim[4]   = {0.541f, 0.557f, 0.604f, 1.0f};

f32* Dup(const f32 (&c)[4]) { // ImGui quer float* mutável nos estilos
    static f32 buf[8][4];
    static int slot = 0;
    slot = (slot + 1) % 8;
    buf[slot][0]=c[0]; buf[slot][1]=c[1]; buf[slot][2]=c[2]; buf[slot][3]=c[3];
    return buf[slot];
}

} // namespace

void EditorUI_InitTheme()
{
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 4.0f;
    s.FrameRounding     = 3.0f;
    s.GrabRounding      = 3.0f;
    s.TabRounding       = 4.0f;
    s.WindowPadding     = ImVec2(8, 8);
    s.FramePadding      = ImVec2(8, 4);
    s.ItemSpacing       = ImVec2(8, 6);
    s.WindowBorderSize  = 1.0f;
    s.FrameBorderSize   = 0.0f;
    s.GrabMinSize       = 12.0f;    // alvos de arrasto confortáveis
    s.TouchExtraPadding = ImVec2(2, 2);

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImVec4(kText[0], kText[1], kText[2], kText[3]);
    c[ImGuiCol_TextDisabled]         = ImVec4(kTextDim[0], kTextDim[1], kTextDim[2], kTextDim[3]);
    c[ImGuiCol_WindowBg]             = ImVec4(kBgPanel[0], kBgPanel[1], kBgPanel[2], 1.0f);
    c[ImGuiCol_ChildBg]              = ImVec4(kBgPanel[0], kBgPanel[1], kBgPanel[2], 1.0f);
    c[ImGuiCol_PopupBg]              = ImVec4(kBgPanelHi[0], kBgPanelHi[1], kBgPanelHi[2], 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.16f, 0.17f, 0.20f, 0.60f);
    c[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg]              = ImVec4(kBgDim[0], kBgDim[1], kBgDim[2], 1.0f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.13f, 0.14f, 0.17f, 1.0f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.15f, 0.16f, 0.20f, 1.0f);
    c[ImGuiCol_TitleBg]              = ImVec4(kBgDim[0], kBgDim[1], kBgDim[2], 1.0f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(kBgDim[0], kBgDim[1], kBgDim[2], 1.0f);
    c[ImGuiCol_TitleBgCollapsed]     = ImVec4(kBgDim[0], kBgDim[1], kBgDim[2], 1.0f);
    c[ImGuiCol_MenuBarBg]            = ImVec4(kBgDim[0], kBgDim[1], kBgDim[2], 1.0f);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(kBgDim[0], kBgDim[1], kBgDim[2], 1.0f);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.20f, 0.21f, 0.26f, 1.0f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.26f, 0.27f, 0.33f, 1.0f);
    c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(kRed[0], kRed[1], kRed[2], 1.0f);
    c[ImGuiCol_CheckMark]            = ImVec4(kRed[0], kRed[1], kRed[2], 1.0f);
    c[ImGuiCol_SliderGrab]           = ImVec4(kRed[0], kRed[1], kRed[2], 0.85f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(kRed[0], kRed[1], kRed[2], 1.0f);
    c[ImGuiCol_Button]               = ImVec4(kBgPanelHi[0], kBgPanelHi[1], kBgPanelHi[2], 1.0f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.17f, 0.18f, 0.22f, 1.0f);
    c[ImGuiCol_ButtonActive]         = ImVec4(kRed[0], kRed[1], kRed[2], 1.0f);
    c[ImGuiCol_Header]               = ImVec4(0.16f, 0.17f, 0.21f, 1.0f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.19f, 0.20f, 0.25f, 1.0f);
    c[ImGuiCol_HeaderActive]         = ImVec4(kRed[0], kRed[1], kRed[2], 0.80f);
    c[ImGuiCol_Separator]            = ImVec4(0.16f, 0.17f, 0.20f, 0.60f);
    c[ImGuiCol_Tab]                  = ImVec4(kBgPanel[0], kBgPanel[1], kBgPanel[2], 1.0f);
    c[ImGuiCol_TabHovered]           = ImVec4(kRed[0], kRed[1], kRed[2], 0.60f);
    c[ImGuiCol_TabSelected]          = ImVec4(0.17f, 0.18f, 0.23f, 1.0f);
    c[ImGuiCol_PlotLines]            = ImVec4(kRed[0], kRed[1], kRed[2], 1.0f);
    c[ImGuiCol_PlotHistogram]        = ImVec4(kRed[0], kRed[1], kRed[2], 1.0f);
    c[ImGuiCol_TableHeaderBg]        = ImVec4(kBgDim[0], kBgDim[1], kBgDim[2], 1.0f);
    c[ImGuiCol_TableRowBg]           = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(1, 1, 1, 0.02f);
    c[ImGuiCol_DragDropTarget]       = ImVec4(kRed[0], kRed[1], kRed[2], 0.90f);
    c[ImGuiCol_NavCursor]            = ImVec4(kRed[0], kRed[1], kRed[2], 1.0f);
}

// ------------------------------------------------------------------- draw

void EditorUI::Draw()
{
    if (m_editor == nullptr || m_scene == nullptr) return;

    DrawToolbar();

    const bool compact = (m_ui.layout == EditorLayout::Compact);

    // Desktop: hierarquia esquerda fixa, inspector direita fixa.
    // Compact: painéis como janelas recolhíveis sobre o viewport.
    if (m_ui.showHierarchy)
    {
        if (!compact)
        {
            ImGui::SetNextWindowPos(ImVec2(8, 64), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImVec2(280, 480), ImGuiCond_FirstUseEver);
        }
        DrawHierarchy();
    }
    if (m_ui.showInspector)
    {
        if (!compact)
        {
            const ImGuiIO& io = ImGui::GetIO();
            ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 308, 64),
                                    ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImVec2(300, 480), ImGuiCond_FirstUseEver);
        }
        DrawInspector();
    }
    if (m_ui.showAssets) DrawAssetBrowser();
    if (m_ui.showConsole) DrawConsole();
    DrawSnapSettings();
    DrawAddComponentPopup();
}

void EditorUI::DrawToolbar()
{
    const EditorState& st = m_editor->State();

    // toolbar: janela fina no topo do viewport (sem titlebar)
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, 52));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
                           | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar
                           | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("##vygo-toolbar", nullptr, flags))
    {
        ImGui::End();
        ImGui::PopStyleVar(2);
        return;
    }

    // identidade: nome VYGO
    ImGui::TextUnformatted("VYGO");
    ImGui::SameLine();
    ImGui::TextDisabled("| %s", m_scene->Name().c_str());
    ImGui::SameLine(0, 20);

    struct ToolBtn { Tool tool; const char* label; const char* key; };
    const ToolBtn tools[] = {
        {Tool::Select, "Selecionar (Q)", "Q"},
        {Tool::Move,   "Mover (W)",      "W"},
        {Tool::Rotate, "Rodar (E)",      "E"},
        {Tool::Scale,  "Escalar (R)",    "R"},
    };
    for (const auto& tb : tools)
    {
        const bool active = (st.tool == tb.tool);
        if (active)
        {
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImVec4(kRed[0], kRed[1], kRed[2], 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        }
        if (ImGui::Button(tb.label))
            m_editor->SetTool(tb.tool);
        if (active) ImGui::PopStyleColor(2);
        ImGui::SameLine();
    }

    ImGui::SameLine(0, 20);
    if (ImGui::Button(st.space == GizmoSpace::Global ? "Global" : "Local"))
        m_editor->SetSpace(st.space == GizmoSpace::Global ? GizmoSpace::Local
                                                           : GizmoSpace::Global);
    ImGui::SameLine(0, 20);
    if (ImGui::Button("+ Objeto"))
        m_editor->CreateObject("Objeto");
    ImGui::SameLine();
    if (ImGui::Button("+ Filho"))
        m_editor->CreateChild("Filho");
    ImGui::SameLine();
    if (ImGui::Button("Duplicar"))
        m_editor->DuplicateSelected();
    ImGui::SameLine();
    if (ImGui::Button("Apagar"))
        m_editor->DeleteSelected();
    ImGui::SameLine(0, 20);
    if (ImGui::Button("Desfazer"))
        m_editor->Undo();
    ImGui::SameLine();
    if (ImGui::Button("Refazer"))
        m_editor->Redo();

    // painéis (toggle) — em compacto sempre visíveis como botões
    ImGui::SameLine(0, 20);
    if (ImGui::Button(m_ui.showHierarchy ? "Hierarquia [x]" : "Hierarquia [ ]"))
        m_ui.showHierarchy = !m_ui.showHierarchy;
    ImGui::SameLine();
    if (ImGui::Button(m_ui.showInspector ? "Inspector [x]" : "Inspector [ ]"))
        m_ui.showInspector = !m_ui.showInspector;
    ImGui::SameLine();
    if (ImGui::Button(m_ui.showAssets ? "Assets [x]" : "Assets [ ]"))
        m_ui.showAssets = !m_ui.showAssets;
    ImGui::SameLine();
    if (ImGui::Button(m_ui.showConsole ? "Consola [x]" : "Consola [ ]"))
        m_ui.showConsole = !m_ui.showConsole;
#if defined(VYGO_PLATFORM_SDL3) && !defined(VYGO_DESKTOP_ONLY)
    // 5B FASE 4: projetos na árvore SAF escolhida pelo utilizador
    // (no desktop é no-op transparente; em Android abre o diálogo)
    ImGui::SameLine();
    if (ImGui::Button("Pasta SAF…"))
        vygo::vp::AndroidPickProjectsFolder();
#endif

    // estado à direita
    char info[64];
    std::snprintf(info, sizeof(info), "%u objetos",
                  static_cast<unsigned>(m_scene->ObjectCount()));
    ImGui::SameLine(io.DisplaySize.x - 90);
    ImGui::TextDisabled("%s", info);

    ImGui::End();
    ImGui::PopStyleVar(2);
}

// --------------------------------------------------------------- hierarquia

void EditorUI::DrawObjectNode(VObject* obj, int depth)
{
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow
                             | ImGuiTreeNodeFlags_SpanFullWidth;
    if (obj->Children().empty())
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (m_editor->State().selected == obj->Id())
        flags |= ImGuiTreeNodeFlags_Selected;

    // renomeação ativa neste nó?
    if (m_ui.renameActive && m_ui.renameTarget == obj->Id())
    {
        ImGui::SetNextItemWidth(-30);
        if (ImGui::InputText("##rename", m_ui.renameBuffer,
                             sizeof(m_ui.renameBuffer),
                             ImGuiInputTextFlags_EnterReturnsTrue))
        {
            m_editor->RenameSelected(m_ui.renameBuffer);
            m_ui.renameActive = false;
        }
        if (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape))
            m_ui.renameActive = false;
        ImGui::SameLine();
        if (ImGui::Button("OK")) { m_editor->RenameSelected(m_ui.renameBuffer); m_ui.renameActive = false; }
        return;
    }

    const bool opened = ImGui::TreeNodeEx(
        reinterpret_cast<void*>(static_cast<uintptr_t>(obj->Id().Packed())),
        flags, "%s", obj->Name().c_str());

    // clique => seleciona (não na seta)
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsItemToggledOpen())
    {
        m_editor->Select(obj->Id());
        // duplo clique => renomear
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            std::snprintf(m_ui.renameBuffer, sizeof(m_ui.renameBuffer),
                          "%s", obj->Name().c_str());
            m_ui.renameActive = true;
            m_ui.renameTarget = obj->Id();
        }
    }

    // contexto: criar filho / duplicar / apagar
    if (ImGui::BeginPopupContextItem())
    {
        if (ImGui::MenuItem("Criar filho"))
            m_editor->CreateChild("Filho");
        if (ImGui::MenuItem("Duplicar"))
            m_editor->DuplicateSelected();
        if (ImGui::MenuItem("Renomear"))
        {
            m_editor->Select(obj->Id());
            std::snprintf(m_ui.renameBuffer, sizeof(m_ui.renameBuffer),
                          "%s", obj->Name().c_str());
            m_ui.renameActive = true;
            m_ui.renameTarget = obj->Id();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Apagar", nullptr, false,
                            m_editor->State().selected == obj->Id()))
            m_editor->DeleteSelected();
        ImGui::EndPopup();
    }

    // drag & drop reparenting
    if (ImGui::BeginDragDropSource())
    {
        const u64 packed = obj->Id().Packed();
        ImGui::SetDragDropPayload("VYGO_OBJECT", &packed, sizeof(packed));
        ImGui::TextUnformatted(obj->Name().c_str());
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* payload =
                ImGui::AcceptDragDropPayload("VYGO_OBJECT"))
        {
            const u64 packed = *static_cast<const u64*>(payload->Data);
            const vc::ObjectId dragged{static_cast<u32>(packed & 0xFFFF'FFFFu),
                                       static_cast<u32>(packed >> 32)};
            // tentar reparenting (valida ciclo na cena)
            if (m_editor->State().selected == dragged)
                m_editor->ReparentSelected(obj->Id());
        }
        ImGui::EndDragDropTarget();
    }

    if (opened && (flags & ImGuiTreeNodeFlags_Leaf) == 0)
    {
        for (VObject* child : obj->Children())
            DrawObjectNode(child, depth + 1);
        ImGui::TreePop();
    }
}

void EditorUI::DrawHierarchy()
{
    const bool compact = (m_ui.layout == EditorLayout::Compact);
    ImGuiWindowFlags flags = ImGuiWindowFlags_None;
    if (compact) flags |= ImGuiWindowFlags_NoCollapse;

    if (!ImGui::Begin("Hierarquia", nullptr, flags))
    {
        ImGui::End();
        return;
    }

    // zona de drop => tornar raiz
    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* payload =
                ImGui::AcceptDragDropPayload("VYGO_OBJECT"))
        {
            const u64 packed = *static_cast<const u64*>(payload->Data);
            const vc::ObjectId dragged{static_cast<u32>(packed & 0xFFFF'FFFFu),
                                       static_cast<u32>(packed >> 32)};
            m_editor->ReparentSelected(vc::kInvalidObjectId);
            (void)dragged;
        }
        // drop de ASSET => instanciar como raiz
        if (const ImGuiPayload* assetPayload =
                ImGui::AcceptDragDropPayload("VYGO_ASSET"))
        {
            const char* path = static_cast<const char*>(assetPayload->Data);
            if (m_assets != nullptr)
            {
                va::AssetHandle h = m_assets->Find(path);
                if (std::shared_ptr<va::ImportedModel> mdl = m_assets->Get(h))
                    InstantiateModelToScene(m_scene, m_editor, mdl, path);
            }
        }
        ImGui::EndDragDropTarget();
    }

    if (m_scene->ObjectCount() == 0)
    {
        ImGui::TextDisabled("(cena vazia — cria um objeto na barra superior)");
    }

    for (VObject* root : m_scene->Roots())
        DrawObjectNode(root, 0);

    ImGui::End();
}

// ---------------------------------------------------------------- inspector

namespace
{

// campo XYZ com validação (nan/inf rejeitados via IsNaN)
bool DragVec3(const char* label, Vec3* v, f32 speed, f32 min, f32 max)
{
    f32 vals[3] = {v->x, v->y, v->z};
    const bool changed = ImGui::DragFloat3(label, vals, speed, min, max, "%.2f");
    if (changed)
    {
        const bool valid = std::isfinite(vals[0]) && std::isfinite(vals[1])
                        && std::isfinite(vals[2]);
        if (valid) *v = Vec3(vals[0], vals[1], vals[2]);
        return valid;
    }
    return false;
}

} // namespace

void EditorUI::DrawTransformEditor(VObject* obj)
{
    auto* t = obj->GetTransform();
    if (t == nullptr) return;

    if (!ImGui::CollapsingHeader("VTransform", ImGuiTreeNodeFlags_DefaultOpen))
        return;

    bool changed = false;

    changed |= DragVec3("Posicao", &t->position, 0.05f, -10000.0f, 10000.0f);

    // rotação: edita em graus Euler, converte para quaternion
    Vec3 euler = t->rotation.ToEulerDegrees();
    if (DragVec3("Rotacao (graus)", &euler, 1.0f, -360.0f, 360.0f))
    {
        t->rotation = Quat::FromEulerDegrees(euler);
        changed = true;
    }

    changed |= DragVec3("Escala", &t->scale, 0.02f, 0.01f, 1000.0f);

    if (changed)
    {
        // o gizmo acompanha automaticamente (desenha da WorldMatrix)
    }
}

void EditorUI::DrawComponentList(VObject* obj)
{
    if (!ImGui::CollapsingHeader("Componentes", ImGuiTreeNodeFlags_DefaultOpen))
        return;

    // componentes conhecidos (arquitetura um-por-tipo)
    struct KnownComp { const char* name; bool present; };
    auto* mesh = obj->FindComponent<vygo::vo::VMeshRenderer>();
    auto* cam  = obj->FindComponent<vygo::vo::VCamera>();

    if (mesh != nullptr)
    {
        if (ImGui::TreeNode("VMeshRenderer"))
        {
            char buf[128];
            std::snprintf(buf, sizeof(buf), "%s", mesh->meshName.c_str());
            if (ImGui::InputText("Mesh", buf, sizeof(buf)))
                mesh->meshName = buf;
            bool enabled = mesh->Enabled();
            if (ImGui::Checkbox("Ativo", &enabled))
                mesh->SetEnabled(enabled);
            // nota: Enabled é const getter; toggle via SetEnabled abaixo
            if (ImGui::Button("Remover VMeshRenderer"))
                obj->RemoveComponent<vygo::vo::VMeshRenderer>();
            ImGui::TreePop();
        }
    }
    if (cam != nullptr)
    {
        if (ImGui::TreeNode("VCamera"))
        {
            ImGui::DragFloat("FOV", &cam->fovYDegrees, 0.5f, 10.0f, 170.0f);
            ImGui::DragFloat("Near", &cam->nearPlane, 0.01f, 0.001f, 10.0f);
            ImGui::DragFloat("Far", &cam->farPlane, 0.5f, 1.0f, 10000.0f);
            if (ImGui::Button("Definir como camera ativa"))
                m_scene->SetActiveCamera(obj->Id());
            if (ImGui::Button("Remover VCamera"))
                obj->RemoveComponent<vygo::vo::VCamera>();
            ImGui::TreePop();
        }
    }

    ImGui::Spacing();
    if (ImGui::Button("+ Adicionar Componente"))
        m_ui.showAddComponent = true;
}

void EditorUI::DrawInspector()
{
    const bool compact = (m_ui.layout == EditorLayout::Compact);
    ImGuiWindowFlags flags = ImGuiWindowFlags_None;
    if (compact) flags |= ImGuiWindowFlags_NoCollapse;

    if (!ImGui::Begin("Inspector", nullptr, flags))
    {
        ImGui::End();
        return;
    }

    VObject* sel = m_editor->Selected();
    if (sel == nullptr)
    {
        ImGui::TextDisabled("(nada selecionado)");
        ImGui::End();
        return;
    }

    // nome + id
    char nameBuf[128];
    std::snprintf(nameBuf, sizeof(nameBuf), "%s", sel->Name().c_str());
    ImGui::SetNextItemWidth(-70);
    if (ImGui::InputText("##objname", nameBuf, sizeof(nameBuf),
                         ImGuiInputTextFlags_EnterReturnsTrue))
        m_editor->RenameSelected(nameBuf);
    ImGui::SameLine();
    ImGui::TextDisabled("id %u.%u", sel->Id().index, sel->Id().generation);

    ImGui::Separator();
    DrawTransformEditor(sel);
    ImGui::Separator();
    DrawComponentList(sel);
    DrawMaterialSection(sel);
    ImGui::End();
}

// -------------------------------------------------------- add component

void EditorUI::DrawAddComponentPopup()
{
    if (!m_ui.showAddComponent) return;

    ImGui::SetNextWindowSize(ImVec2(420, 380), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Adicionar Componente", &m_ui.showAddComponent))
    {
        ImGui::End();
        return;
    }

    VObject* sel = m_editor->Selected();
    if (sel == nullptr)
    {
        ImGui::TextDisabled("(seleciona um objeto primeiro)");
        ImGui::End();
        return;
    }

    // barra de pesquisa
    ImGui::InputTextWithHint("##filtro", "pesquisar componentes...",
                             m_ui.addComponentFilter,
                             sizeof(m_ui.addComponentFilter));

    struct CatalogEntry
    {
        const char* name;
        const char* category;
        const char* description;
        bool canAdd; // não presente já
    };

    auto* mesh = sel->FindComponent<vygo::vo::VMeshRenderer>();
    auto* cam  = sel->FindComponent<vygo::vo::VCamera>();
    std::vector<CatalogEntry> catalog = {
        {"VMeshRenderer", "Renderizacao", "Desenha uma mesh no viewport",
         mesh == nullptr},
        {"VCamera", "Renderizacao", "Camara perspetiva (uma ativa por cena)",
         cam == nullptr},
    };

    const std::string filter(m_ui.addComponentFilter);
    for (const auto& e : catalog)
    {
        // filtro por nome ou categoria
        const std::string hay = std::string(e.name) + " " + e.category;
        bool match = filter.empty();
        if (!filter.empty())
        {
            // substring case-insensitive simples
            auto lower = [](std::string s) {
                for (char& ch : s) ch = static_cast<char>(std::tolower(ch));
                return s;
            };
            match = lower(hay).find(lower(filter)) != std::string::npos;
        }
        if (!match) continue;

        ImGui::PushID(e.name);
        ImGui::Bullet();
        ImGui::TextUnformatted(e.name);
        ImGui::SameLine();
        ImGui::TextDisabled("(%s)", e.category);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 110);
        if (!e.canAdd)
        {
            ImGui::TextDisabled("ja presente");
        }
        else if (ImGui::Button("Adicionar"))
        {
            if (std::strcmp(e.name, "VMeshRenderer") == 0)
            {
                auto* m = sel->AddComponent<vygo::vo::VMeshRenderer>();
                if (m != nullptr) m->meshName = "cube";
            }
            else if (std::strcmp(e.name, "VCamera") == 0)
            {
                sel->AddComponent<vygo::vo::VCamera>();
            }
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Categorias futuras: Fisica, Audio, Iluminacao, Animacao, Gameplay");
    ImGui::End();
}

// ================================================ assets do editor (Marco 4)

vc::ObjectId EditorUI::InstantiateModelToScene(
    vs::SceneManager* scene, Editor* editor,
    const std::shared_ptr<va::ImportedModel>& model,
    const std::string& assetPath)
{
    if (scene == nullptr || model == nullptr || editor == nullptr)
        return vc::kInvalidObjectId;

    // cria VObjects por node (preserva a hierarquia do modelo):
    // map índice-modelo -> id na cena
    std::vector<vc::ObjectId> created(model->scene.nodes.size(),
                                      vc::kInvalidObjectId);
    std::vector<bool> hasParent(model->scene.nodes.size(), false);

    // criar todos (pré-ordem garante pais primeiro)
    for (usize ni = 0; ni < model->scene.nodes.size(); ++ni)
    {
        const va::ModelNode& n = model->scene.nodes[ni];
        const vc::ObjectId id = scene->CreateObject(
            n.name.empty() ? "Node" : n.name);
        created[ni] = id;
        if (vo::VObject* obj = scene->Find(id))
        {
            auto* t = obj->GetTransform();
            t->position = n.position;
            t->rotation = n.rotation;
            t->scale = n.scale;
            if (n.meshSubmeshCount > 0)
            {
                auto* mr = obj->AddComponent<vo::VMeshRenderer>();
                if (mr != nullptr) mr->meshName = assetPath;
            }
        }
    }
    // relações pai/filho
    for (usize ni = 0; ni < model->scene.nodes.size(); ++ni)
    {
        for (usize ci : model->scene.nodes[ni].children)
        {
            if (ci < created.size())
            {
                scene->SetParent(created[ci], created[ni]);
                hasParent[ci] = true;
            }
        }
    }
    (void)hasParent;

    // selecionar a primeira raiz
    if (!model->scene.roots.empty() && model->scene.roots[0] < created.size())
        editor->Select(created[model->scene.roots[0]]);
    return (model->scene.roots.empty()) ? vc::kInvalidObjectId
                                        : created[model->scene.roots[0]];
}

void EditorUI::DrawAssetBrowser()
{
    // docked por baixo do ecrã (desktop) — FirstUseEver como os outros
    const bool compact = (m_ui.layout == EditorLayout::Compact);
    if (!compact)
    {
        const ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(
            ImVec2(8, io.DisplaySize.y * 0.5f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(
            ImVec2(280, io.DisplaySize.y * 0.5f - 46), ImGuiCond_FirstUseEver);
    }
    if (!ImGui::Begin("Assets", &m_ui.showAssets))
    {
        ImGui::End();
        return;
    }

    if (m_assets == nullptr)
    {
        ImGui::TextDisabled("(gestor de assets nao ligado)");
        ImGui::End();
        return;
    }

    // importação por caminho (texto + botão; file dialog nativo é M5)
    ImGui::TextUnformatted("Importar GLTF/GLB:");
    ImGui::SetNextItemWidth(-110);
    ImGui::InputText("##import", m_importPath, sizeof(m_importPath));
    ImGui::SameLine();
    const bool imported = ImGui::Button("Importar");
    if (imported && m_importFn != nullptr)
    {
        const std::string p(m_importPath);
        if (!m_importFn(m_importUser, p))
            ImGui::OpenPopup("Erro Import");
    }
    if (ImGui::BeginPopupModal("Erro Import", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("Falhou a importar (ver consola/erros).");
        if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::Separator();

    // listagem das entradas do gestor
    const auto& entries = m_assets->Entries();
    if (entries.empty())
    {
        ImGui::TextDisabled("(nenhum asset importado)");
    }
    for (const va::AssetEntry& e : entries)
    {
        ImGui::PushID(e.path.c_str());
        const char* stateIcon =
            (e.state == va::AssetState::Ready) ? "*"
            : (e.state == va::AssetState::Failed) ? "x" : "~";
        ImGui::Bullet();
        ImGui::Text("%s %s", stateIcon, va::AssetPath::FileName(e.path).c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("(%u verts)",
            e.model ? static_cast<unsigned>(e.model->data.mesh.VertexCount()) : 0u);

        // drag source: caminho do asset
        if (ImGui::BeginDragDropSource())
        {
            ImGui::SetDragDropPayload("VYGO_ASSET", e.path.data(),
                                      e.path.size() + 1);
            ImGui::TextUnformatted(e.path.c_str());
            ImGui::EndDragDropSource();
        }
        // duplo clique: instanciar diretamente
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) &&
            e.state == va::AssetState::Ready)
        {
            InstantiateModelToScene(m_scene, m_editor, e.model, e.path);
        }
        if (e.state == va::AssetState::Failed && !e.error.empty())
        {
            ImGui::Indent();
            ImGui::TextDisabled("erro: %s", e.error.c_str());
            ImGui::Unindent();
        }
        ImGui::PopID();
    }

    ImGui::End();
}

void EditorUI::DrawMaterialSection(vo::VObject* obj)
{
    if (m_assets == nullptr) return;
    auto* mr = obj->FindComponent<vo::VMeshRenderer>();
    if (mr == nullptr || mr->meshName.empty()) return;

    // é um asset importado?
    va::AssetHandle h = m_assets->Find(mr->meshName);
    std::shared_ptr<va::ImportedModel> model =
        (h.IsValid()) ? m_assets->Get(h) : nullptr;
    if (model == nullptr) return; // mesh built-in: secção não se aplica

    if (!ImGui::CollapsingHeader("Material (asset PBR)"))
        return;

    ImGui::TextDisabled("modelo: %s", mr->meshName.c_str());
    ImGui::TextUnformatted("materiais do modelo:");
    for (usize mi = 0; mi < model->data.materials.size(); ++mi)
    {
        va::MaterialData& mm = model->data.materials[mi];
        ImGui::PushID(static_cast<int>(mi));
        if (ImGui::TreeNode(mm.name.c_str()))
        {
            // fatores editáveis ao vivo (modelo em RAM partilhado)
            f32 bc[4] = {mm.baseColorFactor.x, mm.baseColorFactor.y,
                          mm.baseColorFactor.z, mm.baseColorFactor.w};
            ImGui::ColorEdit4("Base Color", bc);
            f32 mr2[2] = {mm.metallicFactor, mm.roughnessFactor};
            ImGui::SliderFloat2("Metallic/Roughness", mr2, 0.0f, 1.0f);
            mm.baseColorFactor = {bc[0], bc[1], bc[2], bc[3]};
            mm.metallicFactor = mr2[0];
            mm.roughnessFactor = mr2[1];
            if (m_sceneRenderer != nullptr)
                m_sceneRenderer->RebindAssetMaterials(mr->meshName);

            for (const va::TextureRef& t : mm.textures)
                ImGui::BulletText("%s: %s",
                    t.slot == va::TextureRef::Slot::BaseColor ? "baseColor"
                    : t.slot == va::TextureRef::Slot::Normal ? "normal"
                    : t.slot == va::TextureRef::Slot::MetallicRoughness ? "metalRough"
                    : "tex", t.path.c_str());

            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}


// ======================================================= consola (5A.6)

void EditorUI::DrawConsole()
{
    // docked baixo-direita (FirstUseEver; 720p-friendly)
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(
        ImVec2(io.DisplaySize.x * 0.5f + 8, io.DisplaySize.y * 0.62f),
        ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(
        ImVec2(io.DisplaySize.x * 0.5f - 16, io.DisplaySize.y * 0.38f - 30),
        ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Consola", &m_ui.showConsole))
    {
        ImGui::End();
        return;
    }

    // filtros: severidade mínima + texto
    static const char* sevNames[] = {"Tudo", "Avisos+", "Erros+"};
    ImGui::SetNextItemWidth(110);
    ImGui::Combo("##sev", &m_consoleMinSeverity, sevNames, 3);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-60);
    ImGui::InputTextWithHint("##filtro", "filtrar (ex.: assets, VRE, luz)",
                             m_consoleFilter, sizeof(m_consoleFilter));
    ImGui::SameLine();
    if (ImGui::Button("Limpar")) m_consoleFilter[0] = '\0';
    ImGui::Separator();

    vd::Severity minSev = (m_consoleMinSeverity == 0)
        ? vd::Severity::Info
        : (m_consoleMinSeverity == 1) ? vd::Severity::Warning
                                     : vd::Severity::Error;
    const char* filter = m_consoleFilter;
    const bool hasFilter = m_consoleFilter[0] != '\0';

    const vd::RingBufferSink* ring =
        (m_diag != nullptr) ? m_diag->Ring() : nullptr;
    if (ring == nullptr)
    {
        ImGui::TextDisabled("(diagnósticos não ligados — BindDiagnostics)");
        ImGui::End();
        return;
    }

    // registos (mais recentes no fim; mostrar fim primeiro)
    const auto& recs = ring->Records();
    if (recs.empty())
    {
        ImGui::TextDisabled("(sem registos)");
    }
    for (const vd::Record& r : recs)
    {
        if (r.severity < minSev) continue;
        if (hasFilter && r.message.find(filter) == std::string::npos &&
            r.detail.find(filter) == std::string::npos) continue;

        ImVec4 col{0.62f, 0.64f, 0.68f, 1.0f};
        const char* tag = "INFO ";
        if (r.severity >= vd::Severity::Error)
        { tag = "ERRO "; col = {0.95f, 0.30f, 0.32f, 1.0f}; }
        else if (r.severity >= vd::Severity::Warning)
        { tag = "AVISO"; col = {0.95f, 0.75f, 0.30f, 1.0f}; }

        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::Text("[%8.3f] %s", r.timestamp, tag);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        // mensagem: código + texto + detalhe
        ImGui::TextWrapped("%s%s%s", r.message.c_str(),
                            r.detail.empty() ? "" : " — ",
                            r.detail.c_str());
        // navegação para ficheiro:linha (se disponível e existente)
        if (r.source.file != nullptr && r.source.line > 0)
        {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, {0.45f, 0.5f, 0.9f, 1.0f});
            ImGui::Text("%s:%d", r.source.file, r.source.line);
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered() &&
                ImGui::IsMouseDoubleClicked(0))
            {
                // abrir no editor de texto do sistema (best effort; xdg-open)
                char cmd[1024];
                std::snprintf(cmd, sizeof(cmd), "xdg-open %s 2>/dev/null &",
                              r.source.file);
                if (std::system(cmd) != 0) {}
            }
        }
    }

    ImGui::End();
}

void EditorUI::DrawSnapSettings()
{
    if (m_editor == nullptr) return;
    ved::Editor::SnapSettings& snap = m_editor->SnapMut();
    ImGui::Checkbox("Snap", &snap.enabled);
    if (snap.enabled)
    {
        ImGui::Indent();
        ImGui::SliderFloat("Posição", &snap.positionStep, 0.1f, 2.0f, "%.2f");
        ImGui::SliderFloat("Rotação", &snap.rotationStepDeg, 1.0f, 45.0f, "%.0f°");
        ImGui::SliderFloat("Escala", &snap.scaleStep, 0.05f, 1.0f, "%.2f");
        ImGui::Unindent();
    }
}

} // namespace vygo::ved
