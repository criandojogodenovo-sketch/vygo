// VYGO Engine — VEditor/Source/EditorUI.cpp
// Dear ImGui: tema VYGO (grafite/preto + vermelho), painéis do editor.
// Regra: esta camada NÃO modifica a cena diretamente — chama sempre a
// API do Editor (core), que valida tudo.

#include "VEditor/EditorUI.hpp"
#include "VEditor/EditorCommands.hpp" // ETAPA 1: ações via camada de comandos
#include "VPlatform/PlatformAndroid.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp" // M6: Foco/ResetView (uso por valor)
#include "VAssets/AssetManager.hpp"
#include "VAssets/AudioPreview.hpp"
#include "VAssets/AssetPath.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <system_error>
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

// M6: margem das safe areas (em unidades de estilo). O backend SDL3 já
// expõe o interior utilizável via viewport->WorkPos/WorkSize (Android:
// bares/notch), que o ImGui respeita para a janela principal — os
// painéis dockados ancoram nele, ficando fora de bares e notch.
namespace
{
ImVec2 SafeOrigin()
{
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    return vp->WorkPos;
}
ImVec2 SafeSize()
{
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    return vp->WorkSize;
}
} // namespace

void EditorUI::PlacePanel(const char* name, bool left, f32 w, f32 h)
{
    // docka um painel lateral respeitando a safe area e a toolbar REAL
    // (M7 FIX D: antes y+56 fixo — a toolbar mobile tinha 96 e os painéis
    // nasciam POR DENTRO dela)
    const ImVec2 org = SafeOrigin();
    const ImVec2 sz = SafeSize();
    const f32 tb = ToolbarHeight();
    const f32 x = left ? org.x + 4.0f : org.x + sz.x - w - 4.0f;
    const f32 y = org.y + tb + 4.0f; // abaixo da toolbar medida
    const f32 hh = (h > 0.0f) ? h : (sz.y - tb - 8.0f);
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, hh), ImGuiCond_Always);
    (void)name;
}

/// FASE1/P1.7: como PlacePanel mas RESIZABLE (arrastar a borda) —
/// o ImGui redimensiona a janela e copiamos a largura de volta para o
/// estado persistente (clamp 200..520; o texto nunca fica cortado).
void EditorUI::PlacePanelResizable(const char* name, bool left,
                                   f32 storedW, f32 h, f32* outW)
{
    const ImVec2 org = SafeOrigin();
    const ImVec2 sz = SafeSize();
    const f32 tb = ToolbarHeight();
    const f32 w = std::clamp(storedW, 200.0f, 520.0f);
    const f32 x = left ? org.x + 4.0f : org.x + sz.x - w - 4.0f;
    const f32 y = org.y + tb + 4.0f;
    const f32 hh = (h > 0.0f) ? h : (sz.y - tb - 8.0f);
    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(w, hh), ImGuiCond_FirstUseEver);
    // após o Draw do painel o caller consulta a largura atual via
    // UpdatePanelWidth(name, outW) — ver Draw()
    (void)name; (void)outW;
}

// FASE1/P1.7: true quando um widget NUMÉRICO (DragFloat/Vec3) está
// ativo neste frame — o runtime pede o teclado NUMÉRICO ao SDL/Android.
namespace { bool g_numericFieldActive = false; }

bool EditorUI::NumericFieldActive() { return g_numericFieldActive; }
void EditorUI::ResetNumericField() { g_numericFieldActive = false; }

void EditorUI::Draw()
{
    if (m_editor == nullptr || m_scene == nullptr) return;
    ResetNumericField(); // P1.7: widgets marcam durante o Draw

    // FASE 4 (bloco 4): MODO JOGO — o separador Jogo esconde TODOS os
    // painéis; a viewport ocupa o ecrã inteiro pela CÂMARA DA CENA e
    // só fica o overlay de controlos (Pausar/Parar + estatísticas).
    if (m_commands != nullptr && m_commands->IsPlaying())
    {
        DrawPlayOverlay();
        return;
    }

    DrawToolbar(); // atualiza ToolbarHeight() (M7 FIX D)

    const ImVec2 sz = SafeSize();
    const ImVec2 org = SafeOrigin();
    const f32 tb = ToolbarHeight();

    switch (m_ui.layout)
    {
    case EditorLayout::Desktop:
        // painéis dockados laterais, comportamento clássico preservado
        // FASE1/P1.7: larguras REDIMENSIONÁVEIS (SetNextWindowSize com
        // FirstUseEver + flags de resize) e persistidas em layout.json
        if (m_ui.showHierarchy)
        {
            PlacePanelResizable("Hierarquia", true, m_desktopHierW,
                                sz.y - tb - 8.0f, &m_desktopHierW);
            DrawHierarchy();
        }
        if (m_ui.showInspector)
        {
            PlacePanelResizable("Inspector", false, m_desktopInspW,
                                sz.y - tb - 8.0f, &m_desktopInspW);
            DrawInspector();
        }
        if (m_ui.showHierarchy)
            DrawHierarchy(); // largura capturada internamente (P1.7)
        if (m_ui.showAssets)
        {
            ImGui::SetNextWindowPos(ImVec2(org.x + 4.0f, org.y + sz.y * 0.55f));
            ImGui::SetNextWindowSize(ImVec2(290.0f, sz.y * 0.45f - tb));
            DrawAssetBrowser();
        }
        if (m_ui.showConsole)
        {
            ImGui::SetNextWindowPos(ImVec2(org.x + 320.0f, org.y + sz.y * 0.55f));
            ImGui::SetNextWindowSize(ImVec2(sz.x * 0.5f - 330.0f, sz.y * 0.45f - tb));
            DrawConsole();
        }
        break;

    case EditorLayout::MobileLandscape:
        // M9/FASE B: reorganização REAL (não painéis esticados).
        //  - Toolbar compacta no topo (DrawToolbar mede a altura real).
        //  - Hierarquia recolhível à ESQUERDA e Inspector recolhível à
        //    DIREITA: quando abertos, são janelas dockadas; quando
        //    fechados, ficam botões-finos (44px) nas bordas — a viewport
        //    ganha TODO o espaço central.
        //  - Assets | Terminal numa faixa inferior com TABS (recolhível):
        //    barra de 44px com os separadores; conteúdo acima dela.
        //  - Sem sobreposição: painéis laterais e inferior partilham o
        //    ecrã sem se sobreporem (zona central reservada à viewport).
        DrawLandscapeMobile(); // implementado abaixo (M9)
        break;

    case EditorLayout::MobilePortrait:
        // um painel de cada vez (separador em baixo); a viewport ocupa
        // o ecrã inteiro atrás — nenhum painel a tapa permanentemente
        DrawPortraitTabs();
        if (m_ui.showConsole)
        {
            ImGui::SetNextWindowPos(ImVec2(org.x + 4.0f, org.y + sz.y - 190.0f));
            ImGui::SetNextWindowSize(ImVec2(sz.x - 8.0f, 184.0f));
            DrawConsole();
        }
        break;
    }

    DrawSnapSettings();
    DrawAddComponentPopup();
}

void EditorUI::DrawPortraitTabs()
{
    // barra inferior fixa com separadores Hierarquia/Inspector + toggles
    const ImVec2 org = SafeOrigin();
    const ImVec2 sz = SafeSize();
    const f32 barH = 44.0f;
    ImGui::SetNextWindowPos(ImVec2(org.x, org.y + sz.y - barH));
    ImGui::SetNextWindowSize(ImVec2(sz.x, barH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
                         | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar
                         | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##vygo-portrait-tabs", nullptr, fl))
    {
        if (ImGui::BeginTabBar("##ptabs", ImGuiTabBarFlags_None))
        {
            if (ImGui::BeginTabItem("Hierarquia"))
            {
                m_ui.portraitTab = 0;
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Inspector"))
            {
                m_ui.portraitTab = 1;
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Assets"))
            {
                m_ui.portraitTab = 2;
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);

    // o painel ativo ocupa a parte de baixo (acima da barra de separadores)
    const f32 panelH = sz.y * 0.42f;
    const f32 y = org.y + sz.y - barH - panelH;
    if (m_ui.portraitTab == 0 && m_ui.showHierarchy)
    {
        ImGui::SetNextWindowPos(ImVec2(org.x, y));
        ImGui::SetNextWindowSize(ImVec2(sz.x, panelH));
        DrawHierarchy();
    }
    else if (m_ui.portraitTab == 1 && m_ui.showInspector)
    {
        ImGui::SetNextWindowPos(ImVec2(org.x, y));
        ImGui::SetNextWindowSize(ImVec2(sz.x, panelH));
        DrawInspector();
    }
    else if (m_ui.portraitTab == 2 && m_ui.showAssets)
    {
        ImGui::SetNextWindowPos(ImVec2(org.x, y));
        ImGui::SetNextWindowSize(ImVec2(sz.x, panelH));
        DrawAssetBrowser();
    }
}

// ------------------------------------------------- M9/FASE B: landscape real
// Reorganização do MobileLandscape: toolbar compacta, painéis laterais
// RECOLHÍVEIS (quando fechados ficam botões-finos nas bordas), faixa
// inferior com tabs Assets|Terminal. A viewport recebe o espaço central
// inteiro; nenhum painel tapa permanentemente.
void EditorUI::DrawLandscapeMobile()
{
    const ImVec2 org = SafeOrigin();
    const ImVec2 sz = SafeSize();
    const f32 tb = ToolbarHeight();

    // toque: alvos >= 44px (guia Android); texto legível
    const f32 railW = 46.0f;             // barra-fina por painel lateral
    const f32 bottomBarH = 46.0f;        // barra de tabs inferior
    // FASE1/P1.7: larguras/alturas REDIMENSIONÁVEIS por arrasto (frações
    // persistidas; clamp evita texto cortado e painéis fora do ecrã)
    const f32 sideW = sz.x * m_sidePanelFrac;
    const f32 bottomH = sz.y * m_bottomPanelFrac;

    // ---------------- painel inferior: barra de tabs (Assets|Terminal)
    // estado aberto/fechado partilhado: m_bottomTab (-1 = fechado)
    const f32 by = org.y + sz.y - bottomBarH;
    ImGui::SetNextWindowPos(ImVec2(org.x, by));
    ImGui::SetNextWindowSize(ImVec2(sz.x, bottomBarH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGuiWindowFlags barFlags = ImGuiWindowFlags_NoTitleBar
        | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##vygo-bottom-tabs", nullptr, barFlags))
    {
        if (ImGui::BeginTabBar("##btabs", ImGuiTabBarFlags_None))
        {
            const bool assetsOn = (m_bottomTab == 0);
            const bool termOn = (m_bottomTab == 1);
            if (ImGui::BeginTabItem("Assets", nullptr,
                assetsOn ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None))
            { m_bottomTab = 0; ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Terminal", nullptr,
                termOn ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None))
            { m_bottomTab = 1; ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8.0f);
        if (ImGui::Button(m_bottomTab < 0 ? "Fechar ##bottom" : "Abrir ##bottom"))
            m_bottomTab = (m_bottomTab < 0) ? 0 : -1;
    }
    ImGui::End();
    ImGui::PopStyleVar(2);

    // conteúdo do painel inferior (quando aberto)
    if (m_bottomTab >= 0)
    {
        const f32 ch = bottomH - bottomBarH;
        if (ch > 60.0f)
        {
            ImGui::SetNextWindowPos(ImVec2(org.x + 4.0f, by - ch));
            ImGui::SetNextWindowSize(ImVec2(sz.x - 8.0f, ch));
            if (m_bottomTab == 0) DrawAssetBrowser();
            else DrawConsole();
        }
    }

    // ---------------- painéis laterais recolhíveis
    // Hierarquia (esquerda): fechada => botão vertical fino
    if (m_ui.showHierarchy)
    {
        const f32 y = org.y + tb + 4.0f;
        const f32 h = sz.y - tb - bottomBarH - 12.0f;
        ImGui::SetNextWindowPos(ImVec2(org.x + railW + 4.0f, y));
        ImGui::SetNextWindowSize(ImVec2(sideW, h));
        DrawHierarchy();
        // botão de fechar da própria janela (rail)
        ImGui::SetNextWindowPos(ImVec2(org.x, y));
        ImGui::SetNextWindowSize(ImVec2(railW, h));
        if (ImGui::Begin("##vygo-rail-hier", nullptr, barFlags))
        {
            if (ImGui::Button("<", ImVec2(railW - 8, 44))) m_ui.showHierarchy = false;
        }
        ImGui::End();
    }
    else // recolhido: rail com botão para abrir
    {
        const f32 y = org.y + tb + 4.0f;
        const f32 h = sz.y - tb - bottomBarH - 12.0f;
        ImGui::SetNextWindowPos(ImVec2(org.x, y));
        ImGui::SetNextWindowSize(ImVec2(railW, h));
        if (ImGui::Begin("##vygo-rail-hier", nullptr, barFlags))
        {
            if (ImGui::Button("H", ImVec2(railW - 8, 44))) m_ui.showHierarchy = true;
        }
        ImGui::End();
    }

    // Inspector (direita)
    if (m_ui.showInspector)
    {
        const f32 y = org.y + tb + 4.0f;
        const f32 h = sz.y - tb - bottomBarH - 12.0f;
        ImGui::SetNextWindowPos(ImVec2(org.x + sz.x - railW - sideW - 4.0f, y));
        ImGui::SetNextWindowSize(ImVec2(sideW, h));
        DrawInspector();
        ImGui::SetNextWindowPos(ImVec2(org.x + sz.x - railW, y));
        ImGui::SetNextWindowSize(ImVec2(railW, h));
        if (ImGui::Begin("##vygo-rail-insp", nullptr, barFlags))
        {
            if (ImGui::Button(">", ImVec2(railW - 8, 44))) m_ui.showInspector = false;
        }
        ImGui::End();
    }
    else
    {
        const f32 y = org.y + tb + 4.0f;
        const f32 h = sz.y - tb - bottomBarH - 12.0f;
        ImGui::SetNextWindowPos(ImVec2(org.x + sz.x - railW, y));
        ImGui::SetNextWindowSize(ImVec2(railW, h));
        if (ImGui::Begin("##vygo-rail-insp", nullptr, barFlags))
        {
            if (ImGui::Button("I", ImVec2(railW - 8, 44))) m_ui.showInspector = true;
        }
        ImGui::End();
    }

    // FASE1/P1.7: DIVISORES de redimensionamento (arrasto). Faixa de 12px
    // centrada na borda do painel — alvo de toque >= 44px de altura
    // (usamos a altura toda do painel). Frações com clamp (texto nunca
    // cortado: mínimo garante ~5 colunas de texto; máximo deixa viewport
    // usável). Estado gravado via m_layoutDirty => SavePanelLayout.
    ImGuiWindowFlags divFlags = ImGuiWindowFlags_NoTitleBar
        | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDecoration;
    const f32 panelTop = org.y + tb + 4.0f;
    const f32 panelH = sz.y - tb - bottomBarH - 12.0f;
    auto dragDividerX = [&](const char* id, f32 edgeX, f32* frac,
                            f32 sign, f32 minFrac, f32 maxFrac)
    {
        ImGui::SetNextWindowPos(ImVec2(edgeX - 6.0f, panelTop));
        ImGui::SetNextWindowSize(ImVec2(12.0f, panelH));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.35f);
        if (ImGui::Begin(id, nullptr, divFlags))
        {
            ImGui::InvisibleButton("##div", ImVec2(12.0f, panelH));
            ImGui::PopStyleVar(); ImGui::PopStyleColor();
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
            {
                const f32 dx = ImGui::GetIO().MouseDelta.x * sign;
                *frac = std::clamp(*frac + dx / sz.x, minFrac, maxFrac);
                m_layoutDirty = true;
            }
        }
        else { ImGui::PopStyleVar(); ImGui::PopStyleColor(); }
        ImGui::End();
    };
    if (m_ui.showHierarchy)
        dragDividerX("##vygo-div-left", org.x + railW + 4.0f + sideW,
                     &m_sidePanelFrac, +1.0f, 0.18f, 0.45f);
    if (m_ui.showInspector)
        dragDividerX("##vygo-div-right", org.x + sz.x - railW - sideW,
                     &m_sidePanelFrac, -1.0f, 0.18f, 0.45f);
    // divisor horizontal do painel inferior
    if (m_bottomTab >= 0)
    {
        const f32 edgeY = org.y + sz.y - bottomBarH
                        - (bottomH - bottomBarH);
        ImGui::SetNextWindowPos(ImVec2(org.x, edgeY - 6.0f));
        ImGui::SetNextWindowSize(ImVec2(sz.x, 12.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.35f);
        if (ImGui::Begin("##vygo-div-bottom", nullptr, divFlags))
        {
            ImGui::InvisibleButton("##divh", ImVec2(sz.x, 12.0f));
            ImGui::PopStyleVar(); ImGui::PopStyleColor();
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
            {
                const f32 dy = -ImGui::GetIO().MouseDelta.y;
                m_bottomPanelFrac = std::clamp(
                    m_bottomPanelFrac + dy / sz.y, 0.18f, 0.55f);
                m_layoutDirty = true;
            }
        }
        else { ImGui::PopStyleVar(); ImGui::PopStyleColor(); }
        ImGui::End();
    }
}

// ------------------------------------------- FASE1/P1.7: layout persistente

void EditorUI::SavePanelLayout(const std::string& projectRoot)
{
    if (projectRoot.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(projectRoot + "/Settings", ec);
    std::FILE* f = std::fopen((projectRoot + "/Settings/layout.json").c_str(),
                              "w");
    if (f == nullptr) return;
    std::fprintf(f,
        "{\n"
        "  \"sidePanelFrac\": %.4f,\n"
        "  \"bottomPanelFrac\": %.4f,\n"
        "  \"desktopHierW\": %.1f,\n"
        "  \"desktopInspW\": %.1f\n"
        "}\n",
        m_sidePanelFrac, m_bottomPanelFrac, m_desktopHierW, m_desktopInspW);
    std::fclose(f);
    m_layoutDirty = false;
}

void EditorUI::LoadPanelLayout(const std::string& projectRoot)
{
    if (projectRoot.empty()) return;
    std::FILE* f = std::fopen((projectRoot + "/Settings/layout.json").c_str(),
                              "r");
    if (f == nullptr) return; // 1ª execução: defaults
    char buf[512] = {};
    const usize n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    buf[n] = '\0';
    float side = 0, bottom = 0, hierW = 0, inspW = 0;
    if (std::sscanf(buf,
                    " { \"sidePanelFrac\" : %f , \"bottomPanelFrac\" : %f ,"
                    " \"desktopHierW\" : %f , \"desktopInspW\" : %f }",
                    &side, &bottom, &hierW, &inspW) >= 2)
    {
        // valores do arquivo com clamp (defesa contra edição manual)
        if (side >= 0.18f && side <= 0.45f) m_sidePanelFrac = side;
        if (bottom >= 0.18f && bottom <= 0.55f) m_bottomPanelFrac = bottom;
        if (hierW >= 200.0f && hierW <= 520.0f) m_desktopHierW = hierW;
        if (inspW >= 200.0f && inspW <= 520.0f) m_desktopInspW = inspW;
    }
    m_layoutDirty = false;
}

void EditorUI::FocusSelected()
{
    if (m_camera == nullptr || m_editor == nullptr) return;
    vo::VObject* sel = m_editor->Selected();
    if (sel == nullptr) return;
    // FASE1/P1.5: raio REAL do objeto — AABB local (provider de bounds,
    // fallback builtin 0.5) transformada pela world matrix; antes era
    // um fixo 0.9 (modelos grandes ficavam de fora, pequenos demais).
    const auto& m = sel->WorldMatrix();
    const vc::math::Vec4 c4 = m * vc::math::Vec4(0, 0, 0, 1);
    const vc::math::Vec3 c{c4.x, c4.y, c4.z};
    vc::math::Vec3 half{0.5f, 0.5f, 0.5f};
    if (const auto* mr = sel->FindComponent<vo::VMeshRenderer>())
    {
        const vc::math::Vec3 he =
            m_editor->MeshHalfExtentsFor(mr->meshName);
        if (he.x > 0.0f && he.y > 0.0f && he.z > 0.0f) half = he;
    }
    vc::math::Vec3 mn{1e9f, 1e9f, 1e9f}, mx{-1e9f, -1e9f, -1e9f};
    for (int corner = 0; corner < 8; ++corner)
    {
        const vc::math::Vec4 p = m * vc::math::Vec4(
            (corner & 1) ? half.x : -half.x,
            (corner & 2) ? half.y : -half.y,
            (corner & 4) ? half.z : -half.z, 1.0f);
        mn.x = std::min(mn.x, p.x); mx.x = std::max(mx.x, p.x);
        mn.y = std::min(mn.y, p.y); mx.y = std::max(mx.y, p.y);
        mn.z = std::min(mn.z, p.z); mx.z = std::max(mx.z, p.z);
    }
    const vc::math::Vec3 ext = (mx - mn) * 0.5f;
    const f32 radius = std::max({ext.x, ext.y, ext.z, 0.1f});
    m_camera->FocusOn(c, radius * 1.4f); // margem de enquadramento
}

void EditorUI::ResetView()
{
    if (m_camera == nullptr) return;
    m_camera->ResetView();
}

// M7 FIX D: largura de um botão (antes de o desenhar) — usada pelo wrap
f32 ButtonWidth(const char* label)
{
    const ImVec2 fp = ImGui::GetStyle().FramePadding;
    return ImGui::CalcTextSize(label).x + fp.x * 2.0f;
}

void EditorUI::SameLineWrap(f32 nextW)
{
    // M7 FIX D: fica na linha se o próximo item couber; senão muda de
    // linha (wrap). Base: último item + espaçamento vs margem direita.
    const ImGuiStyle& st = ImGui::GetStyle();
    const f32 lastRight = ImGui::GetItemRectMax().x;
    const f32 right = ImGui::GetWindowWidth() - st.WindowPadding.x;
    if (lastRight + st.ItemSpacing.x + nextW <= right)
        ImGui::SameLine();
    // else: sem SameLine => próximo item desce para a linha seguinte
}

// ------------------------------------------------- FASE 4 (bloco 4)
// Overlay do MODO JOGO (desktop): substitui toolbar + painéis — a
// viewport ocupa o ecrã inteiro pela câmara da cena. Play/Pausa/Parar
// + estatísticas. O Stop (botão ou Esc) repõe a cena exacta e volta ao
// separador Edição.
void EditorUI::DrawPlayOverlay()
{
    const ImVec2 org = SafeOrigin();
    ImGui::SetNextWindowPos(ImVec2(org.x + 8.0f, org.y + 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
      | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse
      | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;
    if (ImGui::Begin("##vygo-jogo", nullptr, flags))
    {
        const bool paused = (m_commands->PlayStateNow()
                             == ved::PlayState::Paused);
        ImGui::PushStyleColor(ImGuiCol_Text,
                              ImVec4(kRed[0], kRed[1], kRed[2], 1.0f));
        ImGui::TextUnformatted("JOGO");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextDisabled(paused ? "(pausado)" : "(a jogar)");
        ImGui::Separator();

        if (ImGui::Button(paused ? "Continuar (F6)" : "Pausar (F6)"))
        {
            if (paused) m_commands->ResumePlay();
            else m_commands->PausePlay();
        }
        ImGui::SameLine();
        if (ImGui::Button("Parar (Esc)"))
            m_commands->StopPlay();

        const ved::PlayStats& ps = m_commands->CorePlayMode().Stats();
        ImGui::TextDisabled("passos %u | %.1f s | triggers %u",
                            static_cast<unsigned>(ps.physicsSteps),
                            static_cast<double>(ps.simSeconds),
                            static_cast<unsigned>(ps.triggerEvents));
        ImGui::TextDisabled("camera da cena | Esc volta a Edicao");
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void EditorUI::DrawToolbar()
{
    const EditorState& st = m_editor->State();

    // toolbar no topo da área utilizável (safe area): M6 usa WorkPos/
    // WorkSize; M7: altura MEDIDA do frame anterior (converge no frame 2;
    // o conteúdo é idêntico por frame) — antes era fixa e cortava em DPI
    // alto ou deixava painéis a nascer por dentro dela.
    const ImVec2 org = SafeOrigin();
    const ImVec2 sz = SafeSize();
    const bool mobile = (m_ui.layout != EditorLayout::Desktop);
    ImGui::SetNextWindowPos(org);
    ImGui::SetNextWindowSize(ImVec2(sz.x, m_toolbarHeight));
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
    (void)mobile; // M7: mesmas linhas em ambas; wrap decide a quebra

    // ---- FASE 4 (bloco 4): separador Edição | Jogo -------------------
    // Edição está activa aqui (a jogar a toolbar não se desenha; o Jogo
    // desenha o overlay). Jogo => EnterPlay (câmara da cena, física on).
    {
        // separadores com estilo de "tab" activa/inactiva
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(kRed[0], kRed[1], kRed[2], 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        if (ImGui::Button("Edicao")) {} // já estamos na Edição
        ImGui::PopStyleColor(2);
        SameLineWrap(ButtonWidth("Jogo"));
        if (ImGui::Button("Jogo"))
        {
            if (m_commands != nullptr) m_commands->EnterPlay();
        }
        SameLineWrap(8.0f);
        ImGui::Separator();
    }

    // ---- linha(s) 1: ferramentas de edição (Q/W/E/R intactos)
    struct ToolBtn { Tool tool; const char* label; };
    const ToolBtn tools[] = {
        {Tool::Select, "Selecionar (Q)"},
        {Tool::Move,   "Mover (W)"},
        {Tool::Rotate, "Rodar (E)"},
        {Tool::Scale,  "Escalar (R)"},
    };
    for (int i = 0; i < 4; ++i)
    {
        if (i > 0) SameLineWrap(ButtonWidth(tools[i].label));
        const bool active = (st.tool == tools[i].tool);
        if (active)
        {
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImVec4(kRed[0], kRed[1], kRed[2], 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        }
        if (ImGui::Button(tools[i].label))
            m_editor->SetTool(tools[i].tool);
        if (active) ImGui::PopStyleColor(2);
    }

    SameLineWrap(ButtonWidth(st.space == GizmoSpace::Global ? "Global" : "Local"));
    if (ImGui::Button(st.space == GizmoSpace::Global ? "Global" : "Local"))
        m_editor->SetSpace(st.space == GizmoSpace::Global ? GizmoSpace::Local
                                                          : GizmoSpace::Global);
    SameLineWrap(ButtonWidth("+ Objeto"));
    if (ImGui::Button("+ Objeto"))
        ImGui::OpenPopup("+objeto");
    if (ImGui::BeginPopup("+objeto"))
    {
        // ETAPA 3: catálogo por categorias (Vazio / 3D / Câmara / Luzes)
        // partilhado com o Android — ObjectTypeCatalog() é a única fonte.
        const char* lastCategory = nullptr;
        for (const ObjectTypeDesc& t : ObjectTypeCatalog())
        {
            if (lastCategory != nullptr && std::strcmp(t.category,
                                                       lastCategory) != 0)
                ImGui::Separator();
            lastCategory = t.category;
            if (ImGui::MenuItem(t.name))
            {
                if (m_commands != nullptr)
                    m_commands->CreateObjectByType(t.id);
                else
                    m_editor->CreateObjectWithMesh(t.name, t.mesh);
            }
        }
        ImGui::EndPopup();
    }
    SameLineWrap(ButtonWidth("+ Filho"));
    if (ImGui::Button("+ Filho"))
        m_editor->CreateChild("Filho");
    SameLineWrap(ButtonWidth("Duplicar"));
    if (ImGui::Button("Duplicar"))
        m_editor->DuplicateSelected();
    SameLineWrap(ButtonWidth("Apagar"));
    if (ImGui::Button("Apagar"))
        m_editor->DeleteSelected();
    SameLineWrap(ButtonWidth("Desfazer"));
    if (ImGui::Button("Desfazer"))
    {
        // ETAPA 1: undo via camada de comandos (mesma política Android);
        // fallback: núcleo direto (compatibilidade de testes sem bind)
        if (m_commands != nullptr) m_commands->Undo();
        else if (m_editor->UndoStruct() == 0) m_editor->Undo();
    }
    SameLineWrap(ButtonWidth("Refazer"));
    if (ImGui::Button("Refazer"))
    {
        if (m_commands != nullptr) m_commands->Redo();
        else if (m_editor->RedoStruct() == 0) m_editor->Redo();
    }
    // ETAPA 1: estado "por guardar" (mesma marca do Android) quando a
    // camada de comandos está ligada
    if (m_commands != nullptr && m_commands->Dirty())
    {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text,
                              ImVec4(kRed[0], kRed[1], kRed[2], 1.0f));
        ImGui::TextUnformatted("*");
        ImGui::PopStyleColor();
    }

    // ---- navegação da câmara (M6): mesmas linhas com wrap
    SameLineWrap(ButtonWidth("Orbitar") + 8.0f); // separador visual extra
    struct NavBtn { NavTool t; const char* label; };
    const NavBtn navs[] = {{NavTool::Orbit, "Orbitar"},
                            {NavTool::Pan,   "Pan"},
                            {NavTool::Zoom,  "Zoom"}};
    for (int i = 0; i < 3; ++i)
    {
        if (i > 0) SameLineWrap(ButtonWidth(navs[i].label));
        const bool active = (m_nav == navs[i].t);
        if (active)
        {
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImVec4(0.20f, 0.42f, 0.85f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        }
        if (ImGui::Button(navs[i].label))
            m_nav = navs[i].t;
        if (active) ImGui::PopStyleColor(2);
    }
    SameLineWrap(ButtonWidth("Foco (F)"));
    if (ImGui::Button("Foco (F)"))
        FocusSelected();
    SameLineWrap(ButtonWidth("Vista (Home)"));
    if (ImGui::Button("Vista (Home)"))
        ResetView();

    // ---- toggles de painéis
    SameLineWrap(ButtonWidth("Hierarquia [x]") + 8.0f);
    if (ImGui::Button(m_ui.showHierarchy ? "Hierarquia [x]" : "Hierarquia [ ]"))
        m_ui.showHierarchy = !m_ui.showHierarchy;
    SameLineWrap(ButtonWidth("Inspector [x]"));
    if (ImGui::Button(m_ui.showInspector ? "Inspector [x]" : "Inspector [ ]"))
        m_ui.showInspector = !m_ui.showInspector;
    SameLineWrap(ButtonWidth("Assets [x]"));
    if (ImGui::Button(m_ui.showAssets ? "Assets [x]" : "Assets [ ]"))
        m_ui.showAssets = !m_ui.showAssets;
    SameLineWrap(ButtonWidth("Terminal [x]"));
    if (ImGui::Button(m_ui.showConsole ? "Terminal [x]" : "Terminal [ ]"))
        m_ui.showConsole = !m_ui.showConsole;
    // FASE 4 (bloco 3): mostrar/esconder os wireframes dos colisores
    SameLineWrap(ButtonWidth("Colisores [x]"));
    if (ImGui::Button(m_editor->CollidersVisible() ? "Colisores [x]"
                                                   : "Colisores [ ]"))
        m_editor->SetCollidersVisible(!m_editor->CollidersVisible());
    // M9/A5: Foco e vista inicial por TOQUE (sem teclado F/Home; A5).
    // Também em desktop (atalhos F/Home mantêm-se).
    SameLineWrap(ButtonWidth("Foco"));
    if (ImGui::Button("Foco"))
        FocusSelected();
    SameLineWrap(ButtonWidth("Vista"));
    if (ImGui::Button("Vista"))
        ResetView();
#if defined(VYGO_PLATFORM_SDL3) && !defined(VYGO_DESKTOP_ONLY)
    SameLineWrap(ButtonWidth("Pasta SAF…"));
    if (ImGui::Button("Pasta SAF…"))
        vygo::vp::AndroidPickProjectsFolder();
#endif

    // estado à direita
    SameLineWrap(120.0f);
    {
        char info[64];
        std::snprintf(info, sizeof(info), "%u objetos",
                      static_cast<unsigned>(m_scene->ObjectCount()));
        ImGui::TextDisabled("%s", info);
    }

    // M7 FIX D: ALTURA REAL do conteúdo -> próxima frame (e PlacePanel/
    // Snap ancoram nela). CursorPosY inclui tudo o que foi desenhado.
    const ImVec2 pad = ImGui::GetStyle().WindowPadding;
    m_toolbarHeight = ImGui::GetCursorPosY() + pad.y + 2.0f;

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

    // ETAPA 3: ícone por tipo na hierarquia. A fonte embutida cobre os
    // glifos latinos + símbolos básicos; usamos marcas textuais curtas
    // coloridas (mesma semântica dos ícones vectoriais do Android).
    const char* typeMark = "[ ]";
    ImVec4 markColor(0.55f, 0.57f, 0.62f, 1.0f);
    if (obj->FindComponent<vygo::vo::VCamera>() != nullptr)
    {
        typeMark = "[C]"; markColor = ImVec4(0.35f, 0.62f, 0.95f, 1.0f);
    }
    else if (const auto* l = obj->FindComponent<vygo::vo::VLight>())
    {
        typeMark = "[L]"; markColor = ImVec4(0.96f, 0.78f, 0.30f, 1.0f);
        if (!l->enabled) markColor.w = 0.5f;
    }
    else if (obj->FindComponent<vygo::vo::VMeshRenderer>() != nullptr)
    {
        typeMark = "[M]"; markColor = ImVec4(0.62f, 0.78f, 0.62f, 1.0f);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, markColor);
    ImGui::TextUnformatted(typeMark);
    ImGui::PopStyleColor();
    ImGui::SameLine();

    const bool opened = ImGui::TreeNodeEx(
        reinterpret_cast<void*>(static_cast<uintptr_t>(obj->Id().Packed())),
        flags, "%s", obj->Name().c_str());

    // FASE1/P0.3: a seleção chegou por TOQUE no viewport — centrar o nó
    // na janela da hierarquia (o painel pode estar scrolled fora do ecrã)
    if (m_scrollHierarchyToSelection &&
        m_editor->State().selected == obj->Id())
    {
        ImGui::SetItemDefaultFocus(); // scroll até ao item
        m_scrollHierarchyToSelection = false;
    }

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
    // M6: painéis dockados não colapsam (a posição é gerida pelo layout,
    // não pelo utilizador) e sem título arrastável em mobile
    const bool mobile = (m_ui.layout != EditorLayout::Desktop);
    ImGuiWindowFlags flags = ImGuiWindowFlags_None;
    if (mobile) flags |= ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove;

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

    // FASE1/P0.3: seleção MUDOU desde o último frame (toque no viewport,
    // clique na hierarquia, undo, apagar…) => centrar o novo item no
    // painel. m_lastSeenSelection distinto de "sem seleção anterior".
    {
        const vc::ObjectId cur = m_editor->State().selected;
        if (cur.Packed() != m_lastSeenSelection.Packed())
        {
            // scroll apenas quando JÁ havia estado observado antes (não
            // no arranque) e a nova seleção é válida (toque/clique)
            m_scrollHierarchyToSelection =
                m_lastSeenValid && (cur != vc::kInvalidObjectId);
            m_lastSeenSelection = cur;
            m_lastSeenValid = true;
        }
    }

    if (m_scene->ObjectCount() == 0)
    {
        ImGui::TextDisabled("(cena vazia — cria um objeto na barra superior)");
    }

    for (VObject* root : m_scene->Roots())
        DrawObjectNode(root, 0);

    // FASE1/P1.7: capturar a largura ATUAL (o utilizador pode ter
    // redimensionado a janela) para o estado persistente (só desktop).
    if (m_ui.layout == EditorLayout::Desktop)
    {
        const f32 w = std::clamp(ImGui::GetWindowWidth(), 200.0f, 520.0f);
        if (std::abs(w - m_desktopHierW) > 1.0f) { m_desktopHierW = w; m_layoutDirty = true; }
    }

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
    if (ImGui::IsItemActive()) g_numericFieldActive = true;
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

    // B9: SEM limites artificiais de posição (antes ±10000)
    changed |= DragVec3("Posicao", &t->position, 0.05f,
                        -3.0e38f, 3.0e38f);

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
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            ImGui::DragFloat("Near", &cam->nearPlane, 0.01f, 0.001f, 10.0f);
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            ImGui::DragFloat("Far", &cam->farPlane, 0.5f, 1.0f, 10000.0f);
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            if (ImGui::Button("Definir como camera ativa"))
                m_scene->SetActiveCamera(obj->Id());
            if (ImGui::Button("Remover VCamera"))
                obj->RemoveComponent<vygo::vo::VCamera>();
            ImGui::TreePop();
        }
    }
    // ETAPA 3: inspector da luz — cor, intensidade, alcance, ângulo
    // (spot) e activa. Os 3 tipos (dir/point/spot) já eram suportados
    // pelo renderer (auditoria: shader PBR + SceneRenderer OK).
    if (auto* light = obj->FindComponent<vygo::vo::VLight>())
    {
        if (ImGui::TreeNode("VLight"))
        {
            const char* typeNames[3] = {"Direccional", "Pontual", "Foco (spot)"};
            ImGui::Text("Tipo: %s", typeNames[std::min<int>(light->type, 2)]);
            f32 col[3] = {light->color.x, light->color.y, light->color.z};
            if (ImGui::ColorEdit3("Cor", col))
                light->color = {col[0], col[1], col[2]};
            ImGui::DragFloat("Intensidade", &light->intensity, 0.05f,
                             0.0f, 100.0f, "%.2f");
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            if (light->type != 0) // alcance: point/spot
            {
                ImGui::DragFloat("Alcance", &light->range, 0.1f, 0.1f,
                                 200.0f, "%.1f");
                if (ImGui::IsItemActive()) g_numericFieldActive = true;
            }
            if (light->type == 2) // ângulos: spot
            {
                ImGui::DragFloat("Angulo interno", &light->innerCutoffDeg,
                                 0.5f, 1.0f, 89.0f, "%.1f");
                if (ImGui::IsItemActive()) g_numericFieldActive = true;
                ImGui::DragFloat("Angulo externo", &light->outerCutoffDeg,
                                 0.5f, 2.0f, 90.0f, "%.1f");
                if (ImGui::IsItemActive()) g_numericFieldActive = true;
                if (light->outerCutoffDeg < light->innerCutoffDeg + 0.5f)
                    light->outerCutoffDeg = light->innerCutoffDeg + 0.5f;
            }
            ImGui::Checkbox("Ativa", &light->enabled);
            if (ImGui::Button("Remover VLight"))
                obj->RemoveComponent<vygo::vo::VLight>();
            ImGui::TreePop();
        }
    }

    // FASE 4 (bloco 3): colisor — forma, tamanho, offset/rotação LOCAL
    // e trigger. Roxo no viewport (amarelo em trigger; seleccionado
    // roxo claro e grosso). A escala do objecto mexe o colisor: caixa/
    // plano/malha por eixo; esfera/cápsula uniforme (maior eixo).
    if (auto* col = obj->FindComponent<vygo::vo::VCollider>())
    {
        if (ImGui::TreeNode("VCollider (colisor)"))
        {
            const char* shapes[5] = {"Caixa", "Esfera", "Capsula",
                                     "Plano", "Malha (so estatica)"};
            int sh = std::min<int>(col->shape, 4);
            if (ImGui::Combo("Forma", &sh, shapes, 5))
                col->shape = static_cast<vygo::u8>(sh);
            switch (col->shape)
            {
            case 1: // esfera
                ImGui::DragFloat("Raio", &col->size.x, 0.02f, 0.01f,
                                 1000.0f, "%.2f");
                if (ImGui::IsItemActive()) g_numericFieldActive = true;
                break;
            case 2: // cápsula
                ImGui::DragFloat("Raio", &col->size.x, 0.02f, 0.01f,
                                 1000.0f, "%.2f");
                if (ImGui::IsItemActive()) g_numericFieldActive = true;
                ImGui::DragFloat("Meia-altura cilindro", &col->size.y,
                                 0.02f, 0.0f, 1000.0f, "%.2f");
                if (ImGui::IsItemActive()) g_numericFieldActive = true;
                break;
            case 3: // plano
                ImGui::DragFloat("Meio-lado", &col->size.x, 0.05f, 0.1f,
                                 10000.0f, "%.1f");
                if (ImGui::IsItemActive()) g_numericFieldActive = true;
                break;
            case 4: // malha
            {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "%s",
                              col->meshName.c_str());
                if (ImGui::InputText("Malha", buf, sizeof(buf)))
                    col->meshName = buf;
                ImGui::TextDisabled("(estatica apenas no Play)");
                break;
            }
            default: // caixa
                ImGui::DragFloat3("Meia-largura (x,y,z)", &col->size.x,
                                  0.02f, 0.01f, 1000.0f, "%.2f");
                if (ImGui::IsItemActive()) g_numericFieldActive = true;
                break;
            }
            ImGui::DragFloat3("Offset local", &col->offset.x, 0.02f,
                              -1000.0f, 1000.0f, "%.2f");
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            ImGui::DragFloat3("Rotacao local (graus)", &col->offsetEulerDeg.x,
                              1.0f, -360.0f, 360.0f, "%.0f");
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            ImGui::Checkbox("Trigger (nao bloqueia)", &col->trigger);
            if (ImGui::Button("Remover VCollider"))
                obj->RemoveComponent<vygo::vo::VCollider>();
            ImGui::TreePop();
        }
    }

    // FASE 4 (bloco 2): corpo físico — tipo de movimento, massa, atrito,
    // ressalto e gravidade por corpo (os campos fazem efeito no Play)
    if (auto* body = obj->FindComponent<vygo::vo::VBody>())
    {
        if (ImGui::TreeNode("VBody (corpo fisico)"))
        {
            const char* typeNames[3] = {"Estatico", "Rigido",
                                       "Cinematico"};
            int bt = std::min<int>(body->type, 2);
            if (ImGui::Combo("Tipo", &bt, typeNames, 3))
                body->type = static_cast<vygo::u8>(bt);
            const bool rigid = (body->type == 1);
            if (!rigid) ImGui::BeginDisabled();
            ImGui::DragFloat("Massa", &body->mass, 0.05f, 0.01f,
                             10000.0f, "%.2f");
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            if (!rigid) ImGui::EndDisabled();
            ImGui::DragFloat("Atrito", &body->friction, 0.02f, 0.0f,
                             1.0f, "%.2f");
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            ImGui::DragFloat("Ressalto", &body->restitution, 0.02f, 0.0f,
                             1.0f, "%.2f");
            if (ImGui::IsItemActive()) g_numericFieldActive = true;
            if (!rigid) ImGui::BeginDisabled();
            ImGui::Checkbox("Gravidade", &body->gravityOn);
            if (!rigid) ImGui::EndDisabled();
            if (ImGui::Button("Remover VBody"))
                obj->RemoveComponent<vygo::vo::VBody>();
            ImGui::TreePop();
        }
    }

    ImGui::Spacing();
    if (ImGui::Button("+ Adicionar Componente"))
        m_ui.showAddComponent = true;
}

void EditorUI::DrawInspector()
{
    // M6: idem DrawHierarchy (dock gerido pelo layout)
    const bool mobile = (m_ui.layout != EditorLayout::Desktop);
    ImGuiWindowFlags flags = ImGuiWindowFlags_None;
    if (mobile) flags |= ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove;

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

    // FASE1/P1.7: capturar largura atual (resize do utilizador) — persiste
    if (m_ui.layout == EditorLayout::Desktop)
    {
        const f32 w = std::clamp(ImGui::GetWindowWidth(), 200.0f, 520.0f);
        if (std::abs(w - m_desktopInspW) > 1.0f) { m_desktopInspW = w; m_layoutDirty = true; }
    }
    ImGui::End();
}

// -------------------------------------------------------- add component

void EditorUI::DrawAddComponentPopup()
{
    if (!m_ui.showAddComponent) return;

    // M6: popup SEMPRE dentro da área utilizável — nunca pode ficar
    // parcialmente fora do ecrã (era o caso em portrait: 420px > 360pt)
    const ImVec2 org = SafeOrigin();
    const ImVec2 sz = SafeSize();
    const f32 w = (sz.x < 440.0f) ? sz.x - 8.0f : 420.0f;
    const f32 h = (sz.y < 400.0f) ? sz.y - 8.0f : 380.0f;
    ImGui::SetNextWindowPos(ImVec2(org.x + (sz.x - w) * 0.5f,
                                   org.y + (sz.y - h) * 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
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
    auto* body = sel->FindComponent<vygo::vo::VBody>();
    auto* col  = sel->FindComponent<vygo::vo::VCollider>();
    std::vector<CatalogEntry> catalog = {
        {"VMeshRenderer", "Renderizacao", "Desenha uma mesh no viewport",
         mesh == nullptr},
        {"VCamera", "Renderizacao", "Camara perspetiva (uma ativa por cena)",
         cam == nullptr},
        {"VBody", "Fisica", "Corpo fisico: estatico, rigido ou cinematico",
         body == nullptr},
        {"VCollider", "Fisica", "Colisor: caixa/esfera/capsula/plano/malha",
         col == nullptr},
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
            else if (std::strcmp(e.name, "VBody") == 0)
            {
                // FASE 4 (bloco 2): corpo físico — camada partilhada
                // (o Android usa a MESMA via Editor::AddComponent)
                m_editor->AddComponent(sel->Id(), "body");
            }
            else if (std::strcmp(e.name, "VCollider") == 0)
            {
                // FASE 4 (bloco 3): colisor caixa (a forma muda-se no
                // inspector) — mesma via partilhada do Android
                m_editor->AddComponent(sel->Id(), "collider_box");
            }
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Categorias futuras: Audio, Iluminacao, Animacao, Gameplay");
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
    // M6: sem posicionamento interno — o layout (Draw) é quem docka a
    // janela (desktop: baixo-esq; portrait: separador; a versão anterior
    // usava FirstUseEver com tamanhos fixos que ficavam fora do ecrã
    // após rotação em telemóveis)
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
#if defined(VYGO_PLATFORM_SDL3) && defined(__ANDROID__)
    // M7 FIX H: em Android o caminho do campo é FS desktop-like — o
    // seletor SAF copia para Assets/Imported e o import corre no próximo
    // frame (consumo do pendente no hook do editor).
    ImGui::SameLine();
    if (ImGui::Button("Escolher ficheiro…"))
        vygo::vp::AndroidPickModelFile();
#endif
    if (ImGui::BeginPopupModal("Erro Import", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("Falhou a importar (ver Terminal).");
        if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::Separator();

    // ------------------------------------------------ bloco 3: lista do projecto
    // (varrimento Assets/ com cache ~1.5 s — modelos, imagens e áudio;
    // imagem mostra PRÉVIA real (descriptor do ImGui), áudio reproduz no
    // NÚCLEO (AudioPreview, SDL audio nas 3 plataformas))
    if (ImGui::GetTime() - m_assetListTime > 1.5)
    {
        m_assetListTime = ImGui::GetTime();
        m_assetList.clear();
        if (m_assets != nullptr)
            for (const va::AssetInfo& a : m_assets->ProjectAssets())
                m_assetList.push_back({a.path, a.kind, a.meta, a.cached});
    }
    if (m_assetList.empty())
        ImGui::TextDisabled("(sem assets — importa modelos/imagens/áudio)");
    for (const auto& a : m_assetList)
    {
        ImGui::PushID(a.path.c_str());
        const char* kindMark = a.kind == va::AssetKind::Model ? "[M]"
                             : a.kind == va::AssetKind::Texture ? "[I]"
                             : "[A]";
        const bool isModel = a.kind == va::AssetKind::Model;
        ImGui::Bullet();
        ImGui::TextUnformatted(kindMark);
        ImGui::SameLine();
        ImGui::Text("%s", va::AssetPath::FileName(a.path).c_str());
        if (!a.meta.empty())
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", a.meta.c_str());
        }

        if (isModel)
        {
            // drag source: caminho do asset (instanciar na hierarquia)
            if (ImGui::BeginDragDropSource())
            {
                ImGui::SetDragDropPayload("VYGO_ASSET", a.path.data(),
                                          a.path.size() + 1);
                ImGui::TextUnformatted(a.path.c_str());
                ImGui::EndDragDropSource();
            }
            // duplo clique: instanciar
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
            {
                if (std::shared_ptr<va::ImportedModel> mdl =
                        m_assets->Get(m_assets->Find(a.path)))
                    InstantiateModelToScene(m_scene, m_editor, mdl, a.path);
            }
        }
        else if (a.kind == va::AssetKind::Texture && m_sceneRenderer != nullptr)
        {
            ImGui::SameLine();
            const bool open = (m_previewKey == a.path);
            if (ImGui::Button(open ? "Fechar prévia" : "Prévia"))
                m_previewKey = open ? std::string() : a.path;
            if (open)
            {
                // upload para o pool (cache por nome) + descriptor ImGui
                const std::string poolName = "preview:" + a.path;
                int texId = m_sceneRenderer->textures.Find(poolName);
                if (texId < 0)
                {
                    std::string err;
                    u32 w = 0, h = 0;
                    std::vector<u8> rgba;
                    std::ifstream f(m_assets->Resolve(a.path),
                                    std::ios::binary);
                    if (f.is_open())
                    {
                        std::ostringstream ss;
                        ss << f.rdbuf();
                        const std::string bytes = ss.str();
                        rgba = va::AssetManager::DecodeTexture(
                            reinterpret_cast<const u8*>(bytes.data()),
                            bytes.size(), &w, &h, &err);
                    }
                    if (!rgba.empty())
                        texId = m_sceneRenderer->textures.Upload(
                            poolName, rgba.data(), w, h);
                    else
                        ImGui::TextDisabled("prévia falhou: %s", err.c_str());
                }
                if (texId >= 0 && m_sceneRenderer->RS() != nullptr)
                {
                    const VkDescriptorSet set = m_sceneRenderer->RS()
                        ->PreviewDescriptor(poolName, texId,
                                           &m_sceneRenderer->textures);
                    if (set != VK_NULL_HANDLE)
                        ImGui::Image(reinterpret_cast<ImTextureID>(set),
                                     ImVec2(160, 160 * 0.62f), ImVec2(0, 0),
                                     ImVec2(1, 1));
                }
            }
        }
        else if (a.kind == va::AssetKind::Audio)
        {
            ImGui::SameLine();
            va::AudioPreview& player = va::AudioPreview::Instance();
            if (player.Playing() && player.Name() == a.path)
            {
                if (ImGui::Button("Parar")) player.Stop();
            }
            else if (ImGui::Button("Reproduzir"))
            {
                if (!player.Play(m_assets->Resolve(a.path)))
                    ImGui::TextDisabled("%s", player.LastError().c_str());
            }
        }
        ImGui::PopID();
    }

    // ---- cache RAM (estado das importações desta sessão)
    ImGui::Separator();
    const auto& entries = m_assets->Entries();
    if (entries.empty())
    {
        ImGui::TextDisabled("(nenhum asset importado nesta sessão)");
    }
    for (const va::AssetEntry& e : entries)
    {
        ImGui::PushID(e.path.c_str());
        const char* stateIcon =
            (e.state == va::AssetState::Ready) ? "*"
            : (e.state == va::AssetState::Failed) ? "x" : "~";
        ImGui::Bullet();
        ImGui::Text("%s %s", stateIcon, va::AssetPath::FileName(e.path).c_str());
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
    // M7 FIX G: TERMINAL de diagnóstico. Título "Terminal" (o "Debug"
    // visto no device era a fallback window do ImGui — eliminada em
    // FIX A). Autoscroll configurável + Limpar REAL (limpa o ring) +
    // origem (canal/código) + timestamps + níveis.
    if (!ImGui::Begin("Terminal", &m_ui.showConsole))
    {
        ImGui::End();
        return;
    }

    // filtros: severidade mínima + texto
    static const char* sevNames[] = {"Tudo", "Avisos+", "Erros+"};
    ImGui::SetNextItemWidth(110);
    ImGui::Combo("##sev", &m_consoleMinSeverity, sevNames, 3);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-160);
    ImGui::InputTextWithHint("##filtro", "filtrar (ex.: assets, VRT, luz)",
                             m_consoleFilter, sizeof(m_consoleFilter));
    ImGui::SameLine();
    ImGui::Checkbox("Auto", &m_consoleAutoScroll);
    ImGui::SameLine();
    if (ImGui::Button("Copiar")) // B10: terminal (filtro aplicado)
    {
        if (m_diag != nullptr && m_diag->Ring() != nullptr)
        {
            const vd::Severity cpMin = (m_consoleMinSeverity == 0)
                ? vd::Severity::Info
                : (m_consoleMinSeverity == 1) ? vd::Severity::Warning
                                              : vd::Severity::Error;
            const char* cpFil = m_consoleFilter;
            const bool cpHas = m_consoleFilter[0] != '\0';
            ImGui::LogToClipboard();
            for (const vd::Record& r : m_diag->Ring()->Records())
            {
                if (r.severity < cpMin) continue;
                if (cpHas && r.message.find(cpFil) == std::string::npos &&
                    r.detail.find(cpFil) == std::string::npos) continue;
                ImGui::LogText("[%8.3f] %s %s: %s%s%s", r.timestamp,
                               vd::ToString(r.severity),
                               r.code.ToString().c_str(),
                               r.message.c_str(),
                               r.detail.empty() ? "" : " | ",
                               r.detail.c_str());
            }
            ImGui::LogFinish();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Limpar"))
    {
        m_consoleFilter[0] = '\0';
        if (m_diag != nullptr) m_diag->ClearRing(); // M7: limpa o ring REAL
    }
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

    // contagem visível (para autoscroll correto)
    int visibleCount = 0;
    const auto& recs = ring->Records();
    if (recs.empty())
    {
        ImGui::TextDisabled("(sem registos)");
    }

    ImGui::BeginChild("##term", ImVec2(0, 0), ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar);
    for (const vd::Record& r : recs)
    {
        if (r.severity < minSev) continue;
        if (hasFilter && r.message.find(filter) == std::string::npos &&
            r.detail.find(filter) == std::string::npos) continue;
        ++visibleCount;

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
        // origem (ficheiro:linha) quando disponível
        if (r.source.file != nullptr && r.source.line > 0)
        {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, {0.45f, 0.5f, 0.9f, 1.0f});
            ImGui::Text("%s:%d", r.source.file, r.source.line);
            ImGui::PopStyleColor();
        }
    }
    // autoscroll para o fim (default ligado)
    if (m_consoleAutoScroll && ImGui::GetScrollY() >=
        ImGui::GetScrollMaxY() - 40.0f)
        ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();

    (void)visibleCount;
    ImGui::End();
}

void EditorUI::DrawSnapSettings()
{
    // M7 FIX A: janela PRÓPRIA. Antes: widgets sem Begin/End caíam na
    // fallback "Debug##Default" do ImGui (imgui.cpp NewFrame: 400x400,
    // quase o ecrã lógico de um telemóvel) — engolia WantCaptureMouse e
    // matava seleção/gizmos/câmara ("painel Debug" reportado no device).
    if (m_editor == nullptr) return;

    const ImVec2 org = SafeOrigin();
    const ImVec2 sz = SafeSize();
    const bool mobile = (m_ui.layout != EditorLayout::Desktop);
    const f32 w = mobile ? 240.0f : 260.0f;
    const f32 h = 150.0f;
    ImGui::SetNextWindowPos(
        ImVec2(org.x + sz.x - w - 8.0f, org.y + ToolbarHeight() + 8.0f));
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
    if (!ImGui::Begin("Snap", nullptr, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::End();
        return;
    }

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
    ImGui::End();
}

} // namespace vygo::ved
