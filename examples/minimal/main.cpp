// VYGO Engine — examples/minimal/main.cpp
// Exemplo mínimo: cena com cubo rotativo controlado por Lua.

#include "VRuntime/Runtime.hpp"

#include <cstdio>
#include <cstring>

int main(int argc, char** argv)
{
    vygo::vrt::RuntimeDesc desc;
    desc.platform.appName    = "VYGO Exemplo Mínimo";
    desc.platform.wantWindow = false;
    desc.startupScript       = "rotating_cube.lua";
    desc.maxFrames           = (argc > 1) ? std::atoi(argv[1]) : 60;

    vygo::vrt::Runtime runtime;
    if (!runtime.Initialize(desc))
    {
        std::fprintf(stderr, "falha na inicializacao\n");
        return 1;
    }

    std::printf("%s", runtime.StatusReport().c_str());
    const int code = runtime.Run();
    runtime.Shutdown();
    return code;
}
