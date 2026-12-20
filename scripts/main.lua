-- VYGO Engine — scripts/main.lua
-- Script de arranque da aplicação bootstrap.
-- Sintaxe 100% Lua 5.4; API própria VYGO exposta pelo C++ (ver docs/SCRIPTING_API.md).

local spin = 0.0

function VYGO_Start()
    VYGO.Diagnostics.Info("script main.lua arrancou")

    -- câmara principal da cena padrão
    VYGO.Scene.SetMainCamera("MainCamera")

    -- objeto criado dinamicamente pelo script
    spinnerId = VYGO.Objects.Create("ScriptSpinner")
    if spinnerId then
        VYGO.Objects.SetPosition(spinnerId, 2.0, 0.0, 0.0)
        VYGO.Objects.SetScale(spinnerId, 0.5)
        VYGO.Diagnostics.Info("ScriptSpinner criado pelo script")
    end
end

function VYGO_Update(deltaTime)
    -- roda o cubo e o spinner
    local cube = VYGO.Objects.Find("Cube")
    if cube then
        VYGO.Objects.Rotate(cube, 0.0, 90.0 * deltaTime, 0.0)
    end

    if spinnerId then
        spin = spin + deltaTime
        VYGO.Objects.SetPosition(spinnerId, math.sin(spin) * 2.0, 0.5, math.cos(spin) * 2.0)
    end
end

function VYGO_OnCollision(otherName)
    -- física chega num marco posterior; interface já reservada
    VYGO.Diagnostics.Warning("colisao com " .. tostring(otherName))
end

function VYGO_OnDestroy()
    VYGO.Diagnostics.Info("script main.lua destruido")
end
