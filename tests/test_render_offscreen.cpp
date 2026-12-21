// VYGO — tests/test_render_offscreen.cpp
// Teste de integração de renderização: RenderSystem offscreen com lavapipe.
// Renderiza cubo+grelha+eixos e valida pixels (fundo escuro, pixels claros
// do cubo). Este teste só passa com ICD Vulkan disponível.

#include "vtest.hpp"

#include "VDiagnostics/Diagnostics.hpp"
#include "VRenderer/Renderer.hpp"
#include "VRenderer/RenderSystem.hpp"
#include "VRenderer/SceneRenderer.hpp"
#include "VRenderer/Geometry.hpp"
#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"

#include <cstdio>

using namespace vygo;

// ---------------------------------------------------------------- helpers

static bool HasVulkan()
{
    vr::RendererContext ctx;
    return ctx.Initialize({}) == vr::RendererState::DeviceReady;
}

// ------------------------------------------------------------ render offscreen

VTEST(offscreen_render_cena_completa)
{
    if (!HasVulkan())
    {
        std::printf("    (sem ICD Vulkan — teste ignorado)\n");
        return;
    }

    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vr::SetDiagnostics(hub.get());
    vr::SetSwapchainDiagnostics(hub.get());
    vr::SetRenderSystemDiagnostics(hub.get());

    // contexto
    vr::RendererContext ctx;
    VTEST_CHECK(ctx.Initialize({}) == vr::RendererState::DeviceReady);

    // render system offscreen 256x256
    vr::RenderSystemDesc rsDesc;
    rsDesc.offscreen = true;
    rsDesc.offscreenWidth = 256;
    rsDesc.offscreenHeight = 256;

    vr::RenderSystem rs;
    VTEST_CHECK(rs.Initialize(&ctx, nullptr, 256, 256, rsDesc));
    VTEST_CHECK(rs.IsReady());

    // cena com cubo
    vs::SceneManager scene("RenderTest");
    const vc::ObjectId cubeId = scene.CreateObject("Cube");
    scene.Find(cubeId)->AddComponent<vo::VMeshRenderer>()->meshName = "cube";

    // scene renderer + câmara
    vr::SceneRenderer sr;
    VTEST_CHECK(sr.Initialize(&rs));
    vo::CameraController cam;
    cam.PresetEditor();

    // frame
    std::vector<vr::RenderItem> items;
    sr.CollectFrame(scene, cam, items);
    VTEST_CHECK(items.size() >= 3); // grelha + eixos + cubo

    const vc::math::Mat4 viewProj = cam.ProjectionMatrix(rs.Aspect()) * cam.ViewMatrix();
    const vr::FrameResult fr = rs.RenderFrame(items, viewProj);
    VTEST_CHECK(fr == vr::FrameResult::Ok);

    // validação de pixels
    const std::vector<u8> px = rs.ReadbackPixels();
    VTEST_CHECK_EQ(px.size(), static_cast<usize>(256 * 256 * 4));

    if (px.size() == 256 * 256 * 4)
    {
        // fundo escuro VYGO (#12131D ≈ 18,19,29) — cantos
        const auto pxAt = [&](u32 x, u32 y)
        {
            const usize i = (static_cast<usize>(y) * 256 + x) * 4;
            return std::pair<int, int>(px[i], px[i + 1]);
        };
        auto [bgR, bgG] = pxAt(2, 2);
        VTEST_CHECK(bgR < 40 && bgG < 40); // canto escuro

        // centro da imagem: cubo (cor clara ~ 0.85*illuminated)
        auto [cR, cG] = pxAt(128, 128);
        std::printf("    centro=(%d,%d) canto=(%d,%d)\n", cR, cG, bgR, bgG);
        VTEST_CHECK(cR > 25 || cG > 25); // algo de conteúdo no centro
    }

    rs.Shutdown();
    ctx.Shutdown();
}

VTEST(offscreen_multiplos_frames_estaveis)
{
    if (!HasVulkan())
    {
        std::printf("    (sem ICD Vulkan — teste ignorado)\n");
        return;
    }

    auto hub = vd::DiagnosticsHub::CreateDefault(false);
    vr::SetDiagnostics(hub.get());

    vr::RendererContext ctx;
    VTEST_CHECK(ctx.Initialize({}) == vr::RendererState::DeviceReady);

    vr::RenderSystemDesc rsDesc;
    rsDesc.offscreen = true;
    rsDesc.offscreenWidth = 128;
    rsDesc.offscreenHeight = 128;

    vr::RenderSystem rs;
    VTEST_CHECK(rs.Initialize(&ctx, nullptr, 128, 128, rsDesc));

    vr::SceneRenderer sr;
    VTEST_CHECK(sr.Initialize(&rs));
    vo::CameraController cam;
    cam.PresetEditor();

    vs::SceneManager scene;
    scene.Find(scene.CreateObject("Cube"))
        ->AddComponent<vo::VMeshRenderer>()->meshName = "cube";

    std::vector<vr::RenderItem> items;
    for (int i = 0; i < 5; ++i)
    {
        sr.gizmos.Clear();
        sr.CollectFrame(scene, cam, items);
        const vc::math::Mat4 vp = cam.ProjectionMatrix(rs.Aspect()) * cam.ViewMatrix();
        VTEST_CHECK(rs.RenderFrame(items, vp) == vr::FrameResult::Ok);
    }
    VTEST_CHECK(rs.Stats().framesRendered >= 5);

    rs.Shutdown();
    ctx.Shutdown();
}

// --------------------------------------------------------- câmara e resize

VTEST(camera_orbital_controlo)
{
    vo::CameraController cam;
    cam.PresetEditor();
    const vc::math::Vec3 eye0 = cam.EyePosition();

    // órbita 90° em yaw: posição do olho muda
    vo::CameraInput in;
    in.orbitDX = 100.0f; // ~0.8 rad
    cam.Update(in, 1.0f / 60.0f);
    const vc::math::Vec3 eye1 = cam.EyePosition();
    VTEST_CHECK(!(eye1 == eye0));

    // zoom aproxima (distância diminui)
    vo::CameraInput zin;
    zin.zoomDelta = 5.0f;
    cam.Update(zin, 1.0f / 60.0f);
    VTEST_CHECK(cam.Distance() < 6.0f);

    // pan move o alvo
    const vc::math::Vec3 t0 = cam.Target();
    vo::CameraInput pin;
    pin.panDX = 50.0f;
    cam.Update(pin, 1.0f / 60.0f);
    VTEST_CHECK(!(cam.Target() == t0));

    // WASD move alvo para frente
    const vc::math::Vec3 t1 = cam.Target();
    vo::CameraInput fin;
    fin.freeForward = true;
    cam.Update(fin, 0.5f);
    VTEST_CHECK(!(cam.Target() == t1));

    // pitch limitado (sem gimbal lock)
    cam.SetPitch(3.0f); // tentar passar 89°
    VTEST_CHECK(cam.Pitch() < 1.56f);
}

VTEST(camera_projecao_vulkan_valida)
{
    vo::CameraController cam;
    cam.PresetEditor();
    const vc::math::Mat4 proj = cam.ProjectionMatrix(16.0f / 9.0f);

    // ponto no centro do frustum, à distância da câmara: NDC (0,0)
    const vc::math::Vec3 eye = cam.EyePosition();
    const vc::math::Vec3 fwd = (cam.Target() - eye).Normalized();
    const vc::math::Vec3 mid = eye + fwd * (cam.Distance() * 0.5f);
    const vc::math::Mat4 view = cam.ViewMatrix();
    const vc::math::Vec4 clip = proj * (view * vc::math::Vec4(mid, 1.0f));
    VTEST_CHECK(clip.x > -0.01f && clip.x < 0.01f);
    VTEST_CHECK(clip.y > -0.01f && clip.y < 0.01f);

    // Y flip: ponto acima do centro mapeia para Y negativo em clip space
    const vc::math::Vec4 upClip = proj * (view * vc::math::Vec4(mid + vc::math::Vec3::Up(), 1.0f));
    VTEST_CHECK(upClip.y < clip.y);

    // profundidade dentro de [0, w] (Vulkan 0..1)
    VTEST_CHECK(clip.z >= 0.0f && clip.z <= clip.w);
}

VTEST(transform_hierarquia_world_matrix)
{
    vs::SceneManager scene;
    const vc::ObjectId parent = scene.CreateObject("P");
    const vc::ObjectId child = scene.CreateChild(parent, "C");

    scene.Find(parent)->GetTransform()->position = {10, 0, 0};
    scene.Find(child)->GetTransform()->position = {1, 0, 0};

    // mundo do filho = pai (10) + local (1) = 11
    const vc::math::Mat4 w = scene.Find(child)->WorldMatrix();
    const vc::math::Vec4 origin = w * vc::math::Vec4(0, 0, 0, 1);
    VTEST_CHECK(origin.x > 10.9f && origin.x < 11.1f);
    VTEST_CHECK(origin.y == 0.0f);
}

VTEST(geometria_gerada_consistente)
{
    const vr::GeneratedMesh cube = vr::MakeCube();
    VTEST_CHECK_EQ(cube.vertices.size(), static_cast<usize>(24)); // 6 faces * 4
    VTEST_CHECK_EQ(cube.indices.size(), static_cast<usize>(36));  // 6 faces * 6

    // normais unitárias por face
    for (const auto& v : cube.vertices)
    {
        const vc::math::Vec3 n{v.nx, v.ny, v.nz};
        VTEST_CHECK(n.Length() > 0.99f && n.Length() < 1.01f);
    }

    // vértices dentro do cubo unitário
    for (const auto& v : cube.vertices)
    {
        VTEST_CHECK(v.x >= -0.5f && v.x <= 0.5f);
        VTEST_CHECK(v.y >= -0.5f && v.y <= 0.5f);
        VTEST_CHECK(v.z >= -0.5f && v.z <= 0.5f);
    }

    const vr::GeneratedMesh grid = vr::MakeGrid(10);
    VTEST_CHECK_EQ(grid.vertices.size(), static_cast<usize>(21 * 4)); // (2*10+1) linhas * 2 direções * 2 pts

    const vr::GeneratedMesh axes = vr::MakeAxes(2.0f);
    VTEST_CHECK_EQ(axes.vertices.size(), static_cast<usize>(6)); // 3 eixos * 2 pontos
}

int main()
{
    return vtest::RunAll("RenderOffscreen");
}
