// VYGO Engine — runtime/vygo-bootstrap.cpp
// Aplicação executável de arranque: inicializa a engine, apresenta estado,
// cria cena + câmara + objeto 3D, executa script Lua e encerra corretamente.
//
// Uso:
//   vygo-bootstrap                # corre até quit (com janela, se houver)
//   vygo-bootstrap --frames N     # headless/CI: N frames e sai
//   vygo-bootstrap --script p.lua # script de arranque alternativo

#include "VRuntime/Runtime.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace
{

void PrintUsage()
{
    std::printf(
        "VYGO Engine — bootstrap\n"
        "opcoes:\n"
        "  --frames N     numero de frames a executar (CI/testes)\n"
        "  --script PATH  script Lua de arranque\n"
        "  --no-color     sem cores ANSI na consola\n"
        "  --status       imprime so o relatorio de estado\n");
}

} // namespace

int main(int argc, char** argv)
{
    vygo::vrt::RuntimeDesc desc;
    desc.platform.appName   = "VYGO Bootstrap";
    desc.platform.windowTitle = "VYGO Engine";
    desc.platform.wantWindow = false; // marco 1: headless (janela chega com SDL3)
    desc.renderer.appName   = "VYGO Bootstrap";
    desc.startupScript = "scripts/main.lua"; // relativo ao diretório do projeto
    desc.maxFrames = -1;

    bool statusOnly = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            desc.maxFrames = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--script") == 0 && i + 1 < argc)
            desc.startupScript = argv[++i];
        else if (std::strcmp(argv[i], "--no-color") == 0)
            desc.colorConsole = false;
        else if (std::strcmp(argv[i], "--status") == 0)
            statusOnly = true;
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

    if (!statusOnly)
    {
        const int code = runtime.Run();
        runtime.Shutdown();
        return code;
    }

    runtime.Shutdown();
    return 0;
}
