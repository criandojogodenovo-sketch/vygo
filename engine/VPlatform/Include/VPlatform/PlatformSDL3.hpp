// VYGO Engine — VPlatform/PlatformSDL3.hpp
// Backend SDL3 da abstração de plataforma (Windows/Linux/macOS).
// Janela, eventos, input, resize, ciclo de vida e criação de VkSurfaceKHR
// via SDL_Vulkan_CreateSurface — sem chamadas SDL fora da VPlatform.

#pragma once

#include "VPlatform/Platform.hpp"
#include "VDiagnostics/Diagnostics.hpp"

#include <volk.h>

#include <vector>

namespace vygo::vp
{

/// Superfície Vulkan exposta pelo backend SDL3 (sem vazar SDL para fora).
class ISDL3Surface
{
public:
    virtual ~ISDL3Surface() = default;
    /// Extensões de instância Vulkan pedidas pelo SDL para a superfície.
    [[nodiscard]] virtual std::vector<const char*> VulkanInstanceExtensions() const = 0;
    /// Cria a VkSurfaceKHR para a instância dada.
    virtual bool CreateVulkanSurface(VkInstance instance, VkSurfaceKHR* outSurface) const = 0;
};

/// Cria o backend SDL3 (janela + input + superfície Vulkan).
/// Devolve nullptr se o SDL não inicializar (ex.: sem display).
std::unique_ptr<IPlatform> CreateSDL3Platform();

/// Devolve a interface de superfície do backend (dynamic_cast seguro).
[[nodiscard]] ISDL3Surface* AsSDL3Surface(IPlatform* platform);

/// Injeta o hub de diagnóstico no backend (erros de janela/SDL reportados
/// em VPL-xxx). Sem isto, falhas da SDL ficam apenas no logcat.
void SetSDL3Diagnostics(vd::DiagnosticsHub* hub);

} // namespace vygo::vp
