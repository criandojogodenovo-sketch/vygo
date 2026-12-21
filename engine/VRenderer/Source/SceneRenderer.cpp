// VYGO Engine — VRenderer/Source/SceneRenderer.cpp

#include "VRenderer/SceneRenderer.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"
#include "VRenderer/Geometry.hpp"

namespace vygo::vr
{

bool SceneRenderer::Initialize(RenderSystem* rs)
{
    if (rs == nullptr || !rs->IsReady()) return false;
    m_rs = rs;

    // meshes built-in do viewport
    if (m_rs->MeshId("cube") < 0)
        m_rs->UploadMesh(MakeCube(), "cube");
    if (m_rs->MeshId("grid") < 0)
        m_rs->UploadMesh(MakeGrid(10), "grid");
    if (m_rs->MeshId("axes") < 0)
        m_rs->UploadMesh(MakeAxes(2.0f), "axes");

    return true;
}

int SceneRenderer::MeshIdFor(const std::string& name) const
{
    if (m_rs == nullptr) return -1;
    int id = m_rs->MeshId(name);
    if (id < 0) id = m_rs->MeshId(m_fallbackMesh);
    return id;
}

void SceneRenderer::CollectFrame(vs::SceneManager& scene,
                                 vo::CameraController& camera,
                                 std::vector<RenderItem>& outItems)
{
    outItems.clear();

    // ---- overlay de referência: grelha + eixos (linhas)
    if (m_showGrid)
    {
        RenderItem grid;
        grid.model = vc::math::Mat4::Identity();
        grid.meshId = MeshIdFor("grid");
        grid.isLine = true;
        grid.color = {0.28f, 0.28f, 0.32f};
        outItems.push_back(grid);
    }
    if (m_showAxes)
    {
        RenderItem axes;
        axes.model = vc::math::Mat4::Identity();
        axes.meshId = MeshIdFor("axes");
        axes.isLine = true;
        axes.color = {1, 1, 1};
        outItems.push_back(axes);
    }

    // ---- sólidos: VObjects com VMeshRenderer
    scene.ForEach([&](vo::VObject* obj)
    {
        vo::VMeshRenderer* mr = obj->FindComponent<vo::VMeshRenderer>();
        if (mr == nullptr || !mr->IsRenderable() || !mr->Enabled()) return;

        RenderItem item;
        item.model = obj->WorldMatrix();
        item.meshId = MeshIdFor(mr->meshName);
        item.isLine = false;
        item.color = {1.0f, 1.0f, 1.0f};
        outItems.push_back(item);
    });

    // ---- gizmos do frame (linhas dinâmicas)
    if (gizmos.LineCount() > 0 && m_rs != nullptr)
    {
        const GeneratedMesh gm = gizmos.BuildFrameMesh();
        const int gizmoId = m_rs->UploadMesh(gm, "__gizmo_frame");
        if (gizmoId >= 0)
        {
            RenderItem gi;
            gi.model = vc::math::Mat4::Identity();
            gi.meshId = gizmoId;
            gi.isLine = true;
            gi.color = {1, 1, 1};
            outItems.push_back(gi);
        }
    }
}

} // namespace vygo::vr
