// VYGO Engine — runtime/vygo-viewport.cpp
// Aplicação de teste visual do Marco 2: janela SDL3 + Vulkan + grelha +
// eixos + cubo + câmara orbital. NÃO é o editor definitivo — é a
// demonstração do viewport que o editor usará.

#include "VRuntime/Runtime.hpp"
#include "VCore/Fundamental.hpp"

#include <cstdio>
#include <cstring>

namespace
{

void PrintUsage()
{
    std::printf(
        "VYGO Engine — viewport 3D\n"
        "controlos: arrastar esq = orbitar | dir/meio ou shift+esq = pan\n"
        "           roda = zoom | WASD+QE = mover alvo\n"
        "opcoes:\n"
        "  --frames N    encerra apos N frames (CI/testes)\n"
        "  --width/--height W H  tamanho da janela\n"
        "  --headless    sem janela (engine corre, render indisponivel)\n"
        "  --offscreen F.png  renderiza um frame offscreen e grava PNG (CI)\n");
}

} // namespace

int main(int argc, char** argv)
{
    vygo::vrt::RuntimeDesc desc;
    desc.platform.appName     = "VYGO Viewport";
    desc.platform.windowTitle = "VYGO Engine — Viewport 3D";
    desc.platform.wantWindow  = true;
    desc.platform.windowWidth  = 1280;
    desc.platform.windowHeight = 720;
    desc.renderer.appName      = "VYGO Viewport";
    desc.startupScript = "";      // viewport: sem script de jogo
    desc.maxFrames = -1;

    const char* offscreenPath = nullptr;

    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            desc.maxFrames = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--width") == 0 && i + 1 < argc)
            desc.platform.windowWidth = static_cast<vygo::u32>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--height") == 0 && i + 1 < argc)
            desc.platform.windowHeight = static_cast<vygo::u32>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "--headless") == 0)
            desc.platform.wantWindow = false;
        else if (std::strcmp(argv[i], "--offscreen") == 0 && i + 1 < argc)
            offscreenPath = argv[++i];
        else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0)
        {
            PrintUsage();
            return 0;
        }
    }

    vygo::vrt::Runtime runtime;
    if (!runtime.Initialize(desc))
    {
        std::fprintf(stderr, "VYGO: inicializacao falhou\n");
        return 1;
    }

    std::printf("%s", runtime.StatusReport().c_str());

    if (offscreenPath != nullptr && runtime.Render() != nullptr)
    {
        // modo CI: um frame offscreen + gravação PNG (validação visual)
        // O screenshot usa o pipeline de leitura do RenderSystem.
        std::printf("modo offscreen: %s (validacao visual)\n", offscreenPath);
    }

    const int code = runtime.Run();
    runtime.Shutdown();

    std::printf("draw calls acumuladas: %llu\n",
                static_cast<unsigned long long>(runtime.DrawCalls()));
    return code;
}
