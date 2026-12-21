// VYGO Engine — VRenderer/SceneRenderer.hpp
// Ponte VScene/VObjects → RenderSystem: percorre a hierarquia e emite
// RenderItems a partir dos componentes (VTransform/VMeshRenderer).
// A câmara ativa da cena fornece view; o RenderSystem fornece aspect.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"
#include "VRenderer/RenderSystem.hpp"
#include "VRenderer/Gizmos.hpp"

#include <memory>
#include <string>
#include <vector>

namespace vygo::vs { class SceneManager; }
namespace vygo::vo { class VObject; class CameraController; }

namespace vygo::vr
{

/// Coleta os itens renderizáveis de uma cena para um frame.
class SceneRenderer
{
public:
    SceneRenderer() = default;

    /// Inicializa meshes built-in no RenderSystem (cube/grid/axes).
    /// Devolve false se o renderer não estiver pronto.
    bool Initialize(RenderSystem* rs);

    /// Coleta RenderItems da cena (sólidos com VMeshRenderer + overlay
    /// grelha/eixos + gizmos). viewProj calculado com a câmara dada.
    /// Controller é a câmara orbital do editor (fallback: VCamera da cena).
    void CollectFrame(vs::SceneManager& scene,
                      vo::CameraController& camera,
                      std::vector<RenderItem>& outItems);

    /// Mesh registry: nomes lógicos → meshes geradas.
    /// ("cube" built-in; GLTF entra aqui no futuro sem mudar o renderer)
    [[nodiscard]] int MeshIdFor(const std::string& name) const;

    /// Gizmos do frame (adicionar antes de CollectFrame).
    GizmoLayer gizmos;

    /// Referência da cena para o futuro (.vscene com meshes externas).
    void SetFallbackMesh(const std::string& name) { m_fallbackMesh = name; }

private:
    RenderSystem* m_rs = nullptr;
    std::string   m_fallbackMesh = "cube";
    bool          m_showGrid = true;
    bool          m_showAxes = true;
};

} // namespace vygo::vr
