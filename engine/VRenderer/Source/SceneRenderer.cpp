// VYGO Engine — VRenderer/Source/SceneRenderer.cpp

#include "VRenderer/SceneRenderer.hpp"

#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"
#include "VRenderer/Geometry.hpp"
#include "VAssets/AssetManager.hpp"
#include "VAssets/AssetPath.hpp"

#include <cstdio>

#include <fstream>
#include <sstream>

namespace vygo::vr
{

bool SceneRenderer::Initialize(RenderSystem* rs)
{
    if (rs == nullptr || !rs->IsReady()) return false;
    m_rs = rs;

    // B9: a grelha é DINÂMICA (acompanha a câmara) — construída por
    // frame em CollectFrame com MakeGridInfinite; id estável + update
    // de buffer (sem vazamento, M7 FIX B).
    if (m_rs->MeshId("axes") < 0)
        m_rs->UploadMesh(MakeAxes(2.0f), "axes");

    // ETAPA 3: primitivas do menu "+ Objeto" em MeshPNU — pipeline PBR
    // (iluminação dinâmica dir/point/spot) com material default quando
    // o objecto não tem material próprio. Nomes ESTÁVEIS usados pelo
    // catálogo (EditorCommands) e pela serialização (.vscene "mesh").
    if (m_rs->MeshId("cube") < 0)
        m_rs->UploadMeshPNU(MakeCubePNU(), "cube");
    if (m_rs->MeshId("sphere") < 0)
        m_rs->UploadMeshPNU(MakeSpherePNU(), "sphere");
    if (m_rs->MeshId("capsule") < 0)
        m_rs->UploadMeshPNU(MakeCapsulePNU(), "capsule");
    if (m_rs->MeshId("plane") < 0)
        m_rs->UploadMeshPNU(MakePlanePNU(), "plane");
    if (m_rs->MeshId("cylinder") < 0)
        m_rs->UploadMeshPNU(MakeCylinderPNU(), "cylinder");
    if (m_rs->MeshId("cone") < 0)
        m_rs->UploadMeshPNU(MakeConePNU(), "cone");
    if (m_rs->MeshId("torus") < 0)
        m_rs->UploadMeshPNU(MakeTorusPNU(), "torus");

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

    // ---- B9: grelha "infinita" (linhas) — segue o ALVO da câmara:
    // snap à grelha de 1 unidade, linhas principais a cada 10, desvanece
    // para a cor de fundo nas bordas (pipeline de linhas sem blending).
    if (m_showGrid)
    {
        const vc::math::Vec3 t = camera.Target();
        const GeneratedMesh gridMesh = MakeGridInfinite(
            t.x, t.z, std::min<f32>(600.0f, camera.Distance() * 4.0f + 60.0f));
        int gridId = m_rs->MeshId("__grid_frame");
        if (gridId < 0) gridId = m_rs->UploadMesh(gridMesh, "__grid_frame");
        else m_rs->UpdateDynamicMesh(gridId, gridMesh);
        if (gridId >= 0)
        {
            RenderItem grid;
            grid.model = vc::math::Mat4::Identity();
            grid.meshId = gridId;
            grid.isLine = true;
            grid.color = {1, 1, 1}; // cor já vem por vértice (fade)
            outItems.push_back(grid);
        }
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

    // ---- luzes UBO (partilhado edição/jogo)
    CollectLights(scene, camera.EyePosition());

    // ---- sólidos da cena (VMeshRenderer: builtins + assets PBR)
    CollectSolids(scene, outItems);

    // ---- ETAPA 3: helpers de câmara/luz na viewport (tocáveis).
    // Ícones vectoriais em linhas (sem depth) na posição do objecto:
    // câmara = trapezóide + eixo; luz direccional = sol (círculo +
    // raios); pontual = esfera pequena + raios curtos; spot = cone.
    // O picking destes ícones está em Editor::PickObject (raio vs
    // esfera de raio fixo na posição — sem mesh necessária).
    scene.ForEach([&](vo::VObject* obj)
    {
        const vc::math::Mat4 world = obj->WorldMatrix();
        // ETAPA 4: translação em m[3][0..2] (m[linha][col] — ver Compose)
        const vc::math::Vec3 pos{world.m[3][0], world.m[3][1], world.m[3][2]};
        const vc::math::Vec3 accent{0.85f, 0.22f, 0.26f};
        const vc::math::Vec3 soft{0.55f, 0.57f, 0.62f};

        if (const auto* cam = obj->FindComponent<vo::VCamera>())
        {
            // B3: CONE DE VISÃO (frustum) — antes era uma caixinha
            // genérica (lia-se como "um cubo a mais" da cena). Agora:
            // corpo pequeno + pirâmide de vista na direção -Z local,
            // como os editores 3D (Godot/Unity).
            const f32 s = 0.10f;            // corpo (câmara)
            const f32 len = 0.55f;          // profundidade do cone
            const f32 fovRad =
                vc::math::Radians(cam->fovYDegrees) * 0.5f;
            const f32 halfH = std::tan(fovRad) * len;
            const f32 halfW = halfH * 0.75f; // aprox. 4:3
            const vc::math::Vec3 fwd =
                obj->GetTransform()->rotation.Rotate({0, 0, -1}).Normalized();
            const vc::math::Vec3 right =
                vc::math::Vec3::Cross(fwd, vc::math::Vec3::Up()).Normalized();
            const vc::math::Vec3 up =
                vc::math::Vec3::Cross(right, fwd).Normalized();
            // corpo (caixa compacta na origem do objecto)
            gizmos.AddWireBox(pos - vc::math::Vec3{s, s, s},
                              pos + vc::math::Vec3{s, s, s}, soft);
            // frustum: 4 arestas do ápice (frente da câmara) ao rectângulo
            const vc::math::Vec3 apex = pos + fwd * (s * 1.4f);
            const vc::math::Vec3 farC = pos + fwd * len;
            const vc::math::Vec3 c000 = farC - right * halfW - up * halfH;
            const vc::math::Vec3 c100 = farC + right * halfW - up * halfH;
            const vc::math::Vec3 c110 = farC + right * halfW + up * halfH;
            const vc::math::Vec3 c010 = farC - right * halfW + up * halfH;
            const vc::math::Vec3 col = cam->isActive ? accent : soft;
            gizmos.AddWorldLine(apex, c000, col);
            gizmos.AddWorldLine(apex, c100, col);
            gizmos.AddWorldLine(apex, c110, col);
            gizmos.AddWorldLine(apex, c010, col);
            gizmos.AddWorldLine(c000, c100, col);
            gizmos.AddWorldLine(c100, c110, col);
            gizmos.AddWorldLine(c110, c010, col);
            gizmos.AddWorldLine(c010, c000, col);
        }
        else if (const auto* l = obj->FindComponent<vo::VLight>())
        {
            const vc::math::Vec3 dir =
                obj->GetTransform()->rotation.Rotate(l->localDirection)
                    .Normalized();
            switch (l->type)
            {
            case 0: // direccional: círculo + raios
            {
                const f32 r = 0.14f;
                const vc::math::Vec3 ax =
                    (std::abs(dir.y) < 0.9f) ? vc::math::Vec3::Up()
                                             : vc::math::Vec3::Right();
                const vc::math::Vec3 u =
                    vc::math::Vec3::Cross(dir, ax).Normalized();
                const vc::math::Vec3 v =
                    vc::math::Vec3::Cross(u, dir).Normalized();
                constexpr int kSteps = 12;
                for (int i = 0; i < kSteps; ++i)
                {
                    const f32 a0 = (static_cast<f32>(i) / kSteps) * 6.2831853f;
                    const f32 a1 = (static_cast<f32>(i + 1) / kSteps) * 6.2831853f;
                    gizmos.AddWorldLine(pos + u * (std::cos(a0) * r) + v * (std::sin(a0) * r),
                                        pos + u * (std::cos(a1) * r) + v * (std::sin(a1) * r),
                                        l->enabled ? accent : soft);
                    // raios curtos para fora
                    gizmos.AddWorldLine(pos + u * (std::cos(a0) * r * 1.6f) + v * (std::sin(a0) * r * 1.6f),
                                        pos + u * (std::cos(a0) * r * 2.1f) + v * (std::sin(a0) * r * 2.1f),
                                        l->enabled ? accent : soft);
                }
                break;
            }
            case 1: // pontual: esfera pequena + 3 anéis + ALCANCE (B7)
            {
                // bloco 7: gizmo de ALCANCE — círculo no chão com o raio real
                {
                    constexpr int kR = 48;
                    for (int i = 0; i < kR; ++i)
                    {
                        const f32 a0 = (f32(i) / kR) * 6.2831853f;
                        const f32 a1 = (f32(i + 1) / kR) * 6.2831853f;
                        gizmos.AddWorldLine(
                            pos + vc::math::Vec3(std::cos(a0) * l->range, 0,
                                                 std::sin(a0) * l->range),
                            pos + vc::math::Vec3(std::cos(a1) * l->range, 0,
                                                 std::sin(a1) * l->range),
                            l->enabled ? accent : soft);
                    }
                }
                const f32 r = 0.12f;
                constexpr int kSteps = 10;
                const vc::math::Vec3 axes[3] = {vc::math::Vec3::Right(),
                                                vc::math::Vec3::Up(),
                                                vc::math::Vec3(0, 0, 1)};
                for (const vc::math::Vec3& ax : axes)
                {
                    const vc::math::Vec3 u =
                        vc::math::Vec3::Cross(ax, vc::math::Vec3::Up()).Normalized();
                    const vc::math::Vec3 v =
                        vc::math::Vec3::Cross(u, ax).Normalized();
                    for (int i = 0; i < kSteps; ++i)
                    {
                        const f32 a0 = (static_cast<f32>(i) / kSteps) * 6.2831853f;
                        const f32 a1 = (static_cast<f32>(i + 1) / kSteps) * 6.2831853f;
                        gizmos.AddWorldLine(pos + u * (std::cos(a0) * r) + v * (std::sin(a0) * r),
                                            pos + u * (std::cos(a1) * r) + v * (std::sin(a1) * r),
                                            l->enabled ? accent : soft);
                    }
                }
                break;
            }
            default: // spot: cone REAL (comprimento=alcance, ângulos do
                     // inspector) + cone INTERNO (B7) + seta de direção
            {
                const f32 len = std::max(0.5f, l->range);
                const f32 rad = len * std::tan(vc::math::Radians(
                    std::min(l->outerCutoffDeg, 89.0f)));
                const vc::math::Vec3 ax =
                    (std::abs(dir.y) < 0.9f) ? vc::math::Vec3::Up()
                                             : vc::math::Vec3::Right();
                const vc::math::Vec3 u =
                    vc::math::Vec3::Cross(dir, ax).Normalized();
                const vc::math::Vec3 v =
                    vc::math::Vec3::Cross(u, dir).Normalized();
                const vc::math::Vec3 tip = pos + dir * len;
                // seta de DIREÇÃO (do icon para o centro do alcance)
                gizmos.AddWorldLine(pos, tip, l->enabled ? accent : soft);
                constexpr int kRays = 16;
                for (int i = 0; i < kRays; ++i)
                {
                    const f32 a = (static_cast<f32>(i) / kRays) * 6.2831853f;
                    // cone EXTERNO (arestas) + aro no fim do alcance
                    gizmos.AddWorldLine(
                        tip, tip + u * (std::cos(a) * rad)
                                  + v * (std::sin(a) * rad),
                        l->enabled ? accent : soft);
                }
                for (int i = 0; i < kRays; ++i)
                {
                    const f32 a0 = (static_cast<f32>(i) / kRays) * 6.2831853f;
                    const f32 a1 = (static_cast<f32>(i + 1) / kRays) * 6.2831853f;
                    gizmos.AddWorldLine(
                        tip + u * (std::cos(a0) * rad) + v * (std::sin(a0) * rad),
                        tip + u * (std::cos(a1) * rad) + v * (std::sin(a1) * rad),
                        l->enabled ? accent : soft);
                }
                // cone INTERNO (bloco 7): o mesmo agora afecta a renderização
                const f32 radIn =
                    len * std::tan(vc::math::Radians(
                              std::min(l->innerCutoffDeg, 89.0f)));
                constexpr int kRaysIn = 8;
                for (int i = 0; i < kRaysIn; ++i)
                {
                    const f32 a = (static_cast<f32>(i) / kRaysIn) * 6.2831853f;
                    gizmos.AddWorldLine(
                        tip, tip + u * (std::cos(a) * radIn)
                                  + v * (std::sin(a) * radIn),
                        soft);
                }
                break;
            }
            }
        }
    });

    // ---- gizmos do frame (linhas dinâmicas)
    // M7 FIX B: id ESTÁVEL + UpdateDynamicMesh (reutiliza buffers) —
    // antes: UploadMesh novo por frame = leak de 2 handles/frame
    // (ASan/OOM gradual). Primeira vez: UploadMesh; depois: update.
    if (gizmos.LineCount() > 0 && m_rs != nullptr)
    {
        const GeneratedMesh gm = gizmos.BuildFrameMesh();
        int gizmoId = m_rs->MeshId("__gizmo_frame");
        if (gizmoId < 0)
            gizmoId = m_rs->UploadMesh(gm, "__gizmo_frame");
        else
            m_rs->UpdateDynamicMesh(gizmoId, gm);
        if (gizmoId >= 0)
        {
            RenderItem gi;
            gi.model = vc::math::Mat4::Identity();
            gi.meshId = gizmoId;
            gi.isLine = true;
            // P2 (gizmos tapados): OVERLAY — pipeline de linhas SEM depth
            // test, desenhado DEPOIS de toda a geometria: as alças de
            // Move/Rotate/Scale ficam sempre visíveis por cima dos
            // objetos (a grelha/eixos mantêm o depth test).
            gi.isOverlay = true;
            gi.color = {1, 1, 1};
            outItems.push_back(gi);
        }
    }

    // ---- FASE 4 (bloco 3): wireframes dos colisores (linhas comuns —
    // depth test 2px; o SELECIONADO vai na camada overlay dos gizmos:
    // 3px e sempre visível). Mesma estratégia de mesh dinâmico estável.
    if (colliders.LineCount() > 0 && m_rs != nullptr)
    {
        const GeneratedMesh cm = colliders.BuildFrameMesh();
        int colId = m_rs->MeshId("__collider_frame");
        if (colId < 0)
            colId = m_rs->UploadMesh(cm, "__collider_frame");
        else
            m_rs->UpdateDynamicMesh(colId, cm);
        if (colId >= 0)
        {
            RenderItem ci;
            ci.model = vc::math::Mat4::Identity();
            ci.meshId = colId;
            ci.isLine = true; // com depth test (não é overlay)
            ci.color = {1, 1, 1};
            outItems.push_back(ci);
        }
    }
}

// --------------------------------------------- FASE 4 (bloco 4)
// Luzes UBO — partilhado pela edição (câmara orbital) e pelo jogo
// (câmara da cena). O olho alimenta o UBO do PBR.
void SceneRenderer::CollectLights(vs::SceneManager& scene,
                                  const vc::math::Vec3& eye)
{
    // ---- luzes da cena (5A.4): coletar VLight ativos → UBO global
    if (m_rs != nullptr && m_rs->LightsReady())
    {
        RenderSystem::ShaderLight lights[RenderSystem::kMaxShaderLights];
        u32 nLights = 0;
        vc::math::Vec3 ambient{0.06f, 0.06f, 0.07f};
        scene.ForEach([&](vo::VObject* obj)
        {
            if (nLights >= RenderSystem::kMaxShaderLights) return;
            vo::VLight* l = obj->FindComponent<vo::VLight>();
            if (l == nullptr || !l->enabled || !l->Enabled()) return;

            const vc::math::Mat4 world = obj->WorldMatrix();
            RenderSystem::ShaderLight& sl = lights[nLights];
            // ETAPA 4 (bug de raiz): a convenção da Mat4 é m[LINHA][COL],
            // translação em m[3][0..2] (ver Compose/LookAt). As leituras
            // anteriores m[0][3]..m[2][3] estavam TRANSPOSTAS => as luzes
            // point/spot eram sempre renderizadas NA ORIGEM.
            const vc::math::Vec3 worldPos =
                vc::math::Vec3(world.m[3][0], world.m[3][1], world.m[3][2]);

            switch (l->type)
            {
                case 0: // directional: direção dos raios
                {
                    const vc::math::Quat q = obj->GetTransform()->rotation;
                    const vc::math::Vec3 d =
                        q.Rotate(l->localDirection).Normalized();
                    sl.posDirType = vc::math::Vec4(d, 0.0f);
                    sl.colorRange = vc::math::Vec4(
                        l->color * l->intensity, 0.0f);
                    sl.dirCutoff = vc::math::Vec4(vc::math::Vec3(0, 0, 1), 0.9f);
                    sl.coneInner = vc::math::Vec4(0, 0, 0, 0.9995f);
                    break;
                }
                case 1: // point
                    sl.posDirType = vc::math::Vec4(worldPos, 1.0f);
                    sl.colorRange = vc::math::Vec4(
                        l->color * l->intensity, l->range);
                    sl.dirCutoff = vc::math::Vec4(vc::math::Vec3(0, 0, 1), 0.9f);
                    sl.coneInner = vc::math::Vec4(0, 0, 0, 0.9995f);
                    break;
                default: // spot — bloco 7: o cone INTERNO chega ao shader
                {
                    const vc::math::Quat q = obj->GetTransform()->rotation;
                    const vc::math::Vec3 d =
                        q.Rotate(l->localDirection).Normalized();
                    sl.posDirType = vc::math::Vec4(worldPos, 2.0f);
                    sl.colorRange = vc::math::Vec4(
                        l->color * l->intensity, l->range);
                    const f32 outer =
                        std::cos(vc::math::Radians(l->outerCutoffDeg));
                    const f32 inner =
                        std::cos(vc::math::Radians(l->innerCutoffDeg));
                    sl.dirCutoff = vc::math::Vec4(d, outer);
                    sl.coneInner = vc::math::Vec4(0, 0, 0, inner);
                    break;
                }
            }
            ++nLights;
        });
        // A4: a posição da câmara vai no extra do UBO (V do PBR)
        m_rs->SetLights(lights, nLights, ambient, eye);
    }

}

// Sólidos (VMeshRenderer) — idem, partilhado edição/jogo.
void SceneRenderer::CollectSolids(vs::SceneManager& scene,
                                   std::vector<RenderItem>& outItems)
{
    // ---- sólidos: VObjects com VMeshRenderer
    scene.ForEach([&](vo::VObject* obj)
    {
        vo::VMeshRenderer* mr = obj->FindComponent<vo::VMeshRenderer>();
        if (mr == nullptr || !mr->IsRenderable() || !mr->Enabled()) return;

        // asset importado? (meshName é caminho relativo de asset em cache)
        if (m_assets != nullptr)
        {
            va::AssetHandle ah = m_assets->Find(mr->meshName);
            // B6: import LAZY — ao REABRIR um projecto o cache nasce vazio e
            // os objectos importados desenhavam o mesh fallback ("cube").
            // Caminho de asset não-builtin sem cache => importa agora
            // (uma vez; o cache serve as frames seguintes).
            if (!ah.IsValid())
            {
                const std::string& mn = mr->meshName;
                const bool isAssetPath =
                    mn.size() > 4 && (mn.find(".glb") != std::string::npos ||
                                      mn.find(".gltf") != std::string::npos ||
                                      mn.find(".v3d") != std::string::npos);
                if (isAssetPath)
                {
                    std::printf("[VYGO] B6: import lazy ao reabrir: %s\n",
                                mn.c_str());
                    m_assets->ImportModel(mn);
                    ah = m_assets->Find(mn);
                }
            }
            if (ah.IsValid())
            {
                if (std::shared_ptr<va::ImportedModel> model = m_assets->Get(ah))
                {
                    const int meshId = EnsureAssetUploaded(mr->meshName);
                    if (meshId >= 0)
                    {
                        // uma RenderItem por submesh (material próprio)
                        const va::MeshData& md = model->data.mesh;
                        for (u32 si = 0; si < md.submeshes.size(); ++si)
                        {
                            const va::SubMeshData& sm = md.submeshes[si];
                            RenderItem item;
                            item.model = obj->WorldMatrix();
                            item.meshId = meshId;
                            item.isLine = false;
                            item.color = {1, 1, 1};
                            item.materialId = MaterialIdFor(mr->meshName,
                                                            sm.materialIndex);
                            item.submeshBaseIndex = sm.firstIndex;
                            item.submeshIndexCount = sm.indexCount;
                            outItems.push_back(item);
                        }
                        return; // servido pelo pipeline PBR
                    }
                }
            }
        }

        // clássico: mesh built-in pelo nome
        RenderItem item;
        item.model = obj->WorldMatrix();
        item.meshId = MeshIdFor(mr->meshName);
        item.isLine = false;
        item.color = {1.0f, 1.0f, 1.0f};
        outItems.push_back(item);
    });
}

// FASE 4 (bloco 4): MODO JOGO — SEM grelha/eixos/gizmos/colisores
// (invisíveis no jogo) e SEM helpers de edição; câmara da cena.
void SceneRenderer::CollectFramePlay(vs::SceneManager& scene,
                                     const FrameView& view,
                                     std::vector<RenderItem>& outItems)
{
    outItems.clear();
    CollectLights(scene, view.eye);
    CollectSolids(scene, outItems);
}

// ======================================================== assets (Marco 4)

void SceneRenderer::BindAssets(va::AssetManager* assets)
{
    m_assets = assets;
}

const SceneRenderer::UploadedAsset* SceneRenderer::FindUploaded(const std::string& p) const
{
    for (const UploadedAsset& u : m_uploaded)
        if (u.assetPath == p) return &u;
    return nullptr;
}

SceneRenderer::UploadedAsset* SceneRenderer::FindUploaded(const std::string& p)
{
    for (UploadedAsset& u : m_uploaded)
        if (u.assetPath == p) return &u;
    return nullptr;
}

SceneRenderer::UploadedAsset& SceneRenderer::TouchUploaded(const std::string& p)
{
    if (UploadedAsset* u = FindUploaded(p)) return *u;
    UploadedAsset u;
    u.assetPath = p;
    m_uploaded.push_back(std::move(u));
    return m_uploaded.back();
}

int SceneRenderer::EnsureAssetUploaded(const std::string& assetPath)
{
    if (m_rs == nullptr || m_assets == nullptr || !m_rs->IsReady())
        return -1;

    UploadedAsset& ua = TouchUploaded(assetPath);
    if (ua.meshId >= 0) return ua.meshId; // cache

    va::AssetHandle h = m_assets->Find(assetPath);
    std::shared_ptr<va::ImportedModel> model =
        (h.IsValid()) ? m_assets->Get(h) : nullptr;
    if (model == nullptr) return -1;

    // P3 (import passo-a-passo): 5/5 — envio à GPU. O upload é lazy
    // (primeira frame que desenha o objecto); o registo diz QUANDO e
    // QUANTO foi para a GPU — o último passo visível antes do modelo
    // aparecer.
    std::printf("[VYGO] IMPORT passo 5/5 GPU: %s (upload %zu verts)\n",
                assetPath.c_str(),
                static_cast<usize>(model->data.mesh.VertexCount()));

    const va::MeshData& md = model->data.mesh;

    // MeshData (SoA) → MeshPNUT (AoS p/ upload; tangentes quando há)
    const usize vcount = md.VertexCount();
    const bool hasN = md.HasNormals();
    const bool hasUV = md.HasUVs();
    const bool hasT = md.HasTangents();
    vr::MeshPNUT mesh;
    mesh.vertices.reserve(vcount);
    for (usize v = 0; v < vcount; ++v)
    {
        vr::VertexPNUT vtx(
            md.positions[v * 3], md.positions[v * 3 + 1],
            md.positions[v * 3 + 2],
            hasN ? md.normals[v * 3] : 0.0f,
            hasN ? md.normals[v * 3 + 1] : 1.0f,
            hasN ? md.normals[v * 3 + 2] : 0.0f,
            hasUV ? md.uvs[v * 2] : 0.5f,
            hasUV ? md.uvs[v * 2 + 1] : 0.5f,
            hasT ? md.tangents[v * 4] : 0.0f,
            hasT ? md.tangents[v * 4 + 1] : 0.0f,
            hasT ? md.tangents[v * 4 + 2] : 0.0f,
            hasT ? md.tangents[v * 4 + 3] : 1.0f);
        mesh.vertices.push_back(vtx);
    }
    mesh.indices = md.indices; // já absolutos (submesh base incluída)

    if (!m_rs->IsReady() || !m_rs->PbrReady())
    {
        std::fprintf(stderr, "[assets] upload de %s: renderer PBR nao pronto\n",
                     assetPath.c_str());
        return -1;
    }
    const int meshId = m_rs->UploadMeshPNUT(mesh, "asset:" + assetPath);
    if (meshId < 0)
    {
        std::fprintf(stderr, "[assets] upload de %s falhou (mesh PNUT)\n",
                     assetPath.c_str());
        return -1;
    }
    ua.meshId = meshId;

    // ---- texturas: cada TextureRef do modelo → TexturePool
    // id no pool: "<assetPath>#<slot>#<texIdx>"
    auto texName = [&assetPath](u32 slot, u32 idx) -> std::string
    {
        return assetPath + "#" + std::to_string(slot) + "#" +
               std::to_string(idx);
    };
    auto uploadTex = [&](const va::TextureRef& t, u32 texIdx) -> int
    {
        if (t.path.empty()) return -1;
        const std::string poolName = texName(static_cast<u32>(t.slot), texIdx);
        // já no pool?
        int existing = textures.Find(poolName);
        if (existing >= 0) return existing;

        // embedded:// → procurar no buffer GLTF é trabalho do importador
        // (imagens incorporadas ficam como ficheiros ao lado do fonte na
        // importação em disco; em RAM, embedded não suportado no M4)
        if (t.path.rfind("embedded://", 0) == 0) return -1;

        // ficheiro: resolver RELATIVO AO DIRETORIO DO ASSET (como no GLTF)
        const std::string rel =
            va::AssetPath::Join(va::AssetPath::Parent(assetPath), t.path);
        std::string abs = m_assets->Resolve(rel);
        std::ifstream f(abs, std::ios::binary);
        if (!f.is_open()) return -1;
        std::ostringstream ss;
        ss << f.rdbuf();
        const std::string bytes = ss.str();
        if (bytes.empty()) return -1;

        u32 w = 0, hgt = 0;
        std::string err;
        std::vector<u8> rgba = va::AssetManager::DecodeTexture(
            reinterpret_cast<const u8*>(bytes.data()), bytes.size(),
            &w, &hgt, &err);
        if (rgba.empty()) return -1;
        return textures.Upload(poolName, rgba.data(), w, hgt);
    };

    // por material: slots → índices no pool
    ua.materialIds.clear();
    ua.textureIds.clear();
    for (const va::MaterialData& mm : model->data.materials)
    {
        vr::RenderSystem::GpuMaterial gm;
        gm.baseColor = mm.baseColorFactor;
        gm.emissive = mm.emissiveFactor;
        gm.metallic = mm.metallicFactor;
        gm.roughness = mm.roughnessFactor;
        gm.doubleSided = mm.doubleSided;

        u32 texIdx = 0;
        for (const va::TextureRef& t : mm.textures)
        {
            const int tid = uploadTex(t, texIdx++);
            if (tid >= 0) ua.textureIds.push_back(tid);
            switch (t.slot)
            {
                case va::TextureRef::Slot::BaseColor:
                    gm.texBaseColor = tid; break;
                case va::TextureRef::Slot::Normal:
                    gm.texNormal = tid; break;
                case va::TextureRef::Slot::MetallicRoughness:
                    gm.texMetalRough = tid; break;
                case va::TextureRef::Slot::Emissive:
                    gm.texEmissive = tid; break;
                case va::TextureRef::Slot::Occlusion:
                    gm.texOcclusion = tid; break; // 5A.3
            }
        }

        const int matId = m_rs->CreateMaterial(gm, &textures,
                                               "mat:" + assetPath);
        ua.materialIds.push_back(matId);
    }

    return ua.meshId;
}

int SceneRenderer::MaterialIdFor(const std::string& assetPath,
                                 u32 materialIndex) const
{
    const UploadedAsset* ua = FindUploaded(assetPath);
    if (ua == nullptr) return -1;
    if (materialIndex >= ua->materialIds.size()) return -1;
    return ua->materialIds[materialIndex];
}


bool SceneRenderer::RebindAssetMaterials(const std::string& assetPath)
{
    if (m_rs == nullptr || m_assets == nullptr) return false;
    const UploadedAsset* ua = FindUploaded(assetPath);
    if (ua == nullptr) return false;
    std::shared_ptr<va::ImportedModel> model =
        m_assets->Get(m_assets->Find(assetPath));
    if (model == nullptr) return false;
    if (ua->materialIds.size() != model->data.materials.size())
        return false; // desincronizado: reupload completo na próxima coleta

    bool all = true;
    for (usize mi = 0; mi < model->data.materials.size(); ++mi)
    {
        const va::MaterialData& md = model->data.materials[mi];
        const int matId = ua->materialIds[mi];
        if (matId < 0) { all = false; continue; }

        // rebuild do GpuMaterial com os fatores atuais do modelo
        vr::RenderSystem::GpuMaterial gm;
        gm.baseColor = md.baseColorFactor;
        gm.emissive = md.emissiveFactor;
        gm.metallic = md.metallicFactor;
        gm.roughness = md.roughnessFactor;
        gm.doubleSided = md.doubleSided;
        // fatores atualizados no GpuMaterial + UBO reescrito
        m_rs->UpdateMaterialFactors(matId, gm.baseColor, gm.emissive,
                                    gm.metallic, gm.roughness);
    }
    return all;
}

} // namespace vygo::vr
