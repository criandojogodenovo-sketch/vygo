// VYGO — tools/viewport_screenshot.cpp (não instalado no CI)
// Gera screenshot PNG do viewport (validação visual do Marco 2).
// Uso: vygo-viewport-shot [saida.png] [largura] [altura]

#include "VDiagnostics/Diagnostics.hpp"
#include "VRenderer/Renderer.hpp"
#include "VRenderer/RenderSystem.hpp"
#include "VRenderer/SceneRenderer.hpp"
#include "VRenderer/Geometry.hpp"
#include "VScene/Scene.hpp"
#include "VObjects/Object.hpp"
#include "VObjects/CameraController.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace vygo;

// PNG minimal writer (sem dependências): PNG grayscale+RGBA via zlib não
// disponível — gravamos PPM (P6) e convertemos com Python/PIL no script.
static bool WritePPM(const std::string& path, u32 w, u32 h, const std::vector<u8>& rgba)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) return false;
    std::fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (u32 y = 0; y < h; ++y)
        for (u32 x = 0; x < w; ++x)
        {
            const usize i = (static_cast<usize>(y) * w + x) * 4;
            std::fputc(rgba[i], f);
            std::fputc(rgba[i + 1], f);
            std::fputc(rgba[i + 2], f);
        }
    std::fclose(f);
    return true;
}

int main(int argc, char** argv)
{
    const std::string out = (argc > 1) ? argv[1] : "viewport.ppm";
    const u32 w = (argc > 2) ? static_cast<u32>(std::atoi(argv[2])) : 1280;
    const u32 h = (argc > 3) ? static_cast<u32>(std::atoi(argv[3])) : 720;

    auto hub = vd::DiagnosticsHub::CreateDefault(true);
    vd::DiagnosticsHub* hp = hub.get();
    vr::SetDiagnostics(hp);
    vr::SetSwapchainDiagnostics(hp);
    vr::SetRenderSystemDiagnostics(hp);

    vr::RendererContext ctx;
    if (ctx.Initialize({}) != vr::RendererState::DeviceReady)
    {
        std::fprintf(stderr, "sem Vulkan — nao e possivel gerar screenshot\n");
        return 1;
    }

    vr::RenderSystemDesc d;
    d.offscreen = true;
    d.offscreenWidth = w;
    d.offscreenHeight = h;
    vr::RenderSystem rs;
    if (!rs.Initialize(&ctx, nullptr, w, h, d))
    {
        std::fprintf(stderr, "render system offscreen falhou\n");
        return 1;
    }

    // cena igual ao viewport: cubo + grelha + eixos
    vs::SceneManager scene("ViewportShot");
    const vc::ObjectId cubeId = scene.CreateObject("Cube");
    if (vo::VObject* cube = scene.Find(cubeId))
    {
        auto* mr = cube->AddComponent<vo::VMeshRenderer>();
        mr->meshName = "cube";
        cube->GetTransform()->position = {0.0f, 0.5f, 0.0f};
    }

    vr::SceneRenderer sr;
    if (!sr.Initialize(&rs))
    {
        std::fprintf(stderr, "scene renderer falhou\n");
        return 1;
    }

    vo::CameraController cam;
    cam.PresetEditor();

    std::vector<vr::RenderItem> items;
    sr.CollectFrame(scene, cam, items);
    const vc::math::Mat4 vp = cam.ProjectionMatrix(rs.Aspect()) * cam.ViewMatrix();

    if (rs.RenderFrame(items, vp) != vr::FrameResult::Ok)
    {
        std::fprintf(stderr, "frame falhou\n");
        return 1;
    }

    const std::vector<u8> px = rs.ReadbackPixels();
    if (px.empty())
    {
        std::fprintf(stderr, "readback vazio\n");
        return 1;
    }

    if (!WritePPM(out, w, h, px))
    {
        std::fprintf(stderr, "falha ao gravar %s\n", out.c_str());
        return 1;
    }

    std::printf("screenshot gravado: %s (%ux%u, %zu bytes)\n",
                out.c_str(), w, h, px.size());

    rs.Shutdown();
    ctx.Shutdown();
    return 0;
}
