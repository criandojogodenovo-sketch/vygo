// VYGO Engine — VRenderer/SceneRenderer.hpp
// Ponte VScene/VObjects → RenderSystem: percorre a hierarquia e emite
// RenderItems a partir dos componentes (VTransform/VMeshRenderer).
// A câmara ativa da cena fornece view; o RenderSystem fornece aspect.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Math.hpp"
#include "VRenderer/RenderSystem.hpp"
#include "VRenderer/TexturePool.hpp"
#include "VRenderer/Gizmos.hpp"

#include <memory>
#include <string>
#include <vector>

namespace vygo::vs { class SceneManager; }
namespace vygo::vo { class VObject; class CameraController; }
namespace vygo::va { class AssetManager; struct ImportedModel; }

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

    /// FASE 4 (bloco 4): vista do MODO JOGO — câmara VIVIDA da cena
    /// (matriz já pronta), SEM grelha/eixos/gizmos/colisores (o jogo
    /// não mostra ferramentas de edição).
    struct FrameView
    {
        vc::math::Mat4 viewProj;
        vc::math::Vec3 eye;
    };
    void CollectFramePlay(vs::SceneManager& scene, const FrameView& view,
                          std::vector<RenderItem>& outItems);

    /// Mesh registry: nomes lógicos → meshes geradas.
    /// ("cube" built-in; assets entram por EnsureAssetUploaded)
    [[nodiscard]] int MeshIdFor(const std::string& name) const;

    /// Gizmos do frame (adicionar antes de CollectFrame).
    GizmoLayer gizmos;

    /// FASE 4 (bloco 3): wireframes dos colisores (linhas comuns, 2px
    /// com depth test). O colisor SELECIONADO vai nos `gizmos`
    /// (overlay 3px grosso, roxo claro, sempre por cima).
    GizmoLayer colliders;

    /// Referência da cena para o futuro (.vscene com meshes externas).
    void SetFallbackMesh(const std::string& name) { m_fallbackMesh = name; }

    // ------------------------------------------------ B4: grelha/eixos
    /// Mostra/esconde a grelha do chão (definições do editor).
    void SetGridVisible(bool on) { m_showGrid = on; }
    [[nodiscard]] bool GridVisible() const { return m_showGrid; }
    /// Mostra/esconde os eixos XYZ da origem.
    void SetAxesVisible(bool on) { m_showAxes = on; }
    [[nodiscard]] bool AxesVisible() const { return m_showAxes; }

    // ----------------------------------------------------- assets (M4)
    /// Liga o pipeline de assets: texturas + asset manager.
    /// A partir daqui, CollectFrame emite items PBR para VMeshRenderers
    /// cujo meshName existe no AssetManager (mesh importada).
    void BindAssets(va::AssetManager* assets);

    /// Pool de texturas usado pelo renderer (o caller é o dono).
    TexturePool textures;

    /// Garante que um modelo importado tem meshes + materiais em GPU.
    /// Devolve o meshId (>=0) ou -1. Cacheado por caminho do asset.
    [[nodiscard]] int EnsureAssetUploaded(const std::string& assetPath);

    /// MaterialId em GPU para o índice de material de um modelo (-1 se falha).
    [[nodiscard]] int MaterialIdFor(const std::string& assetPath,
                                    u32 materialIndex) const;

    /// Reescreve os UBOs/descriptors de todos os materiais de um asset
    /// (após editar fatores do modelo em RAM). Recria GpuMaterial dos dados.
    bool RebindAssetMaterials(const std::string& assetPath);

private:
    /// FASE 4: partes partilhadas edição/jogo (luzes UBO + sólidos)
    void CollectLights(vs::SceneManager& scene, const vc::math::Vec3& eye);
    void CollectSolids(vs::SceneManager& scene,
                       std::vector<RenderItem>& outItems);

    RenderSystem* m_rs = nullptr;
public:
    /// bloco 3: acesso ao RenderSystem (prévia de imagens no ImGui)
    [[nodiscard]] RenderSystem* RS() const { return m_rs; }
private:
    std::string   m_fallbackMesh = "cube";
    bool          m_showGrid = true;
    bool          m_showAxes = true;

    // ---- pipeline de assets (M4)
    va::AssetManager* m_assets = nullptr;
    struct UploadedAsset
    {
        std::string assetPath;
        int meshId = -1;
        // materiais por índice do modelo → id no RenderSystem
        std::vector<int> materialIds;
        // texturas do modelo (nome do pool = assetPath + slot + idx)
        std::vector<int> textureIds;
    };
    std::vector<UploadedAsset> m_uploaded;
    [[nodiscard]] const UploadedAsset* FindUploaded(const std::string& p) const;
    [[nodiscard]] UploadedAsset* FindUploaded(const std::string& p);
    [[nodiscard]] UploadedAsset& TouchUploaded(const std::string& p);
};

} // namespace vygo::vr
