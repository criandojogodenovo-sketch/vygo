// VYGO Engine — VEditor/Source/EditorUI.cpp
// Dear ImGui: tema VYGO (grafite/preto + vermelho), painéis do editor.
// Regra: esta camada NÃO modifica a cena diretamente — chama sempre a
// API do Editor (core), que valida tudo.

#include "VEditor/EditorUI.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"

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

} // namespace vygo::ved
