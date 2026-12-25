// A4(evidência local): valida que as cenas do gen_light_shots.sh
// carregam no SceneSerializer (sem GPU — a CI faz as capturas reais).
#include "VEditor/SceneSerializer.hpp"
#include "VScene/Scene.hpp"
#include <cstdio>
#include <string>

using namespace vygo;

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("uso: %s <pasta-do-out>\n", argv[0]); return 2; }
    const std::string base = argv[1];
    int fail = 0;
    for (const char* p : {"dir", "point", "spot"})
    {
        vs::SceneManager scene;
        const std::string path = base + "/" + std::string(p) +
                                 "_proj/Scenes/Main.vscene";
        ved::SerializeStats stats;
        const ved::SerializeError err = ved::SceneSerializer::Load(
            scene, path, &stats);
        if (err.ok && stats.objectCount == 6)
            std::printf("OK %s: 5 objetos carregados\n", p);
        else
        {
            std::printf("FALHA %s: %s (%u objetos)\n", p,
                        err.message.c_str(), stats.objectCount);
            ++fail;
        }
        // valida a LUZ: tipo certo presente
        // B7: o chão existe (captura "sobre um chão")
        if (err.ok)
        {
            bool hasGround = false;
            scene.ForEach([&](vo::VObject* o)
            { if (o->Name() == "Chao") hasGround = true; });
            if (!hasGround)
            {
                std::printf("FALHA %s: sem chão\n", p);
                ++fail;
            }
        }
        if (err.ok)
        {
            bool lightOk = false;
            scene.ForEach([&](vo::VObject* o)
            {
                if (auto* l = o->FindComponent<vo::VLight>())
                {
                    const int expected = (std::string(p) == "dir") ? 0
                                       : (std::string(p) == "point") ? 1 : 2;
                    lightOk = (static_cast<int>(l->type) == expected &&
                               l->enabled);
                }
            });
            if (!lightOk) { std::printf("FALHA %s: luz errada/desligada\n", p); ++fail; }
        }
    }
    return fail == 0 ? 0 : 1;
}
