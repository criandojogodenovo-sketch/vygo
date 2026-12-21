-- VYGO Engine — examples/minimal/rotating_cube.lua
-- Exemplo mínimo: cubo a rodar + órbita de um segundo objeto.

local t = 0.0

function VYGO_Start()
    VYGO.Diagnostics.Info("exemplo rotating_cube arrancou")
    VYGO.Scene.SetMainCamera("MainCamera")

    orbiterId = VYGO.Objects.Create("Orbiter")
    VYGO.Objects.SetPosition(orbiterId, 3.0, 0.0, 0.0)
    VYGO.Objects.SetScale(orbiterId, 0.25)
end

function VYGO_Update(deltaTime)
    t = t + deltaTime

    local cube = VYGO.Objects.Find("Cube")
    if cube then
        VYGO.Objects.Rotate(cube, 15.0 * deltaTime, 25.0 * deltaTime, 0.0)
    end

    if orbiterId then
        VYGO.Objects.SetPosition(orbiterId,
                                 math.cos(t) * 3.0,
                                 math.sin(t * 2.0) * 0.5,
                                 math.sin(t) * 3.0)
    end
end

function VYGO_OnDestroy()
    VYGO.Diagnostics.Info("exemplo terminado")
end
