// VYGO Engine — VRenderer/Swapchain.hpp
// Swapchain Vulkan com RAII: imagens, views, depth buffer, framebuffers,
// recriação em resize (out-of-date / suboptimal).

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"

#include <volk.h>

#include <vector>

namespace vygo::vr
{

/// Estrutura de suporte de apresentação de um dispositivo.
struct SwapchainSupport
{
    VkSurfaceCapabilitiesKHR        caps{};
    std::vector<VkSurfaceFormatKHR> formats;
    std::vector<VkPresentModeKHR>   presentModes;

    [[nodiscard]] bool Adequate() const
    {
        return !formats.empty() && !presentModes.empty();
    }
};

/// Swapchain completa (imagens + views + depth + framebuffers).
class Swapchain
{
public:
    Swapchain() = default;
    ~Swapchain() { Destroy(); }

    VYGO_NON_COPYABLE(Swapchain);

    /// Cria a swapchain. Devolve false com motivo em outError.
    bool Create(VkPhysicalDevice physicalDevice, VkDevice device,
                VkSurfaceKHR surface, u32 graphicsFamily, u32 presentFamily,
                u32 width, u32 height, bool vsync,
                VkRenderPass renderPass, std::string* outError = nullptr);

    /// Recria (resize ou out-of-date). Preserva device/surface/famílias.
    bool Recreate(u32 width, u32 height, std::string* outError = nullptr);

    void Destroy();

    // ------------------------------------------------------------- estado
    [[nodiscard]] bool IsValid() const { return m_swapchain != VK_NULL_HANDLE; }
    [[nodiscard]] u32  ImageCount() const { return static_cast<u32>(m_images.size()); }
    [[nodiscard]] VkImage Image(u32 index) const
    {
        return (index < m_images.size()) ? m_images[index] : VK_NULL_HANDLE;
    }
    [[nodiscard]] u32  Width() const { return m_extent.width; }
    [[nodiscard]] u32  Height() const { return m_extent.height; }
    /// T3: transform ativo da swapchain (IDENTITY = sem pré-rotação).
    [[nodiscard]] VkSurfaceTransformFlagBitsKHR Transform() const { return m_preTransform; }
    /// T3: true se o renderer tem de PRÉ-RODAR o conteúdo (fallback:
    /// surface sem IDENTITY — o engine de display aplica 90/180/270).
    [[nodiscard]] bool NeedsContentRotation() const
    {
        return m_preTransform == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ||
               m_preTransform == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR ||
               m_preTransform == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR;
    }
    /// T3: true se o transform roda 90°/270° (extent "trocado" face ao
    /// ecrã): o renderer tem de pré-rodar o conteúdo.
    [[nodiscard]] bool IsRotated90() const
    {
        return m_preTransform == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ||
               m_preTransform == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR;
    }
    /// T3: aspecto LÓGICO (o do conteúdo visto pelo utilizador). Com
    /// pré-rotação 90/270 o extent do buffer está trocado — a câmara
    /// compõe para o aspecto lógico, não para o do buffer.
    [[nodiscard]] f32 LogicalAspect() const
    {
        if (m_extent.height == 0) return 1.0f;
        const f32 a = static_cast<f32>(m_extent.width) /
                      static_cast<f32>(m_extent.height);
        return IsRotated90() ? 1.0f / a : a;
    }
    [[nodiscard]] f32  Aspect() const
    {
        return (m_extent.height > 0) ? static_cast<f32>(m_extent.width) / static_cast<f32>(m_extent.height) : 1.0f;
    }
    [[nodiscard]] VkFormat ColorFormat() const { return m_format; }
    [[nodiscard]] VkSwapchainKHR Handle() const { return m_swapchain; }
    [[nodiscard]] VkFramebuffer Framebuffer(u32 imageIndex) const
    {
        return (imageIndex < m_framebuffers.size()) ? m_framebuffers[imageIndex] : VK_NULL_HANDLE;
    }

    /// Adquire próxima imagem; devolve false se for preciso recriar.
    /// outRecreate=true => chamar Recreate e tentar de novo.
    /// P5: outSurfaceLost (opcional) — true quando o VkResult foi
    /// SURFACE_LOST/EXCLUSIVE_LOST: a VkSurfaceKHR morreu e recriar SÓ a
    /// swapchain não chega (o RenderFrame recria a superfície pela
    /// plataforma UMA vez e espera por uma janela válida).
    bool AcquireNext(VkSemaphore imageAvailable, u32* outIndex,
                     bool* outRecreate, bool* outSurfaceLost = nullptr);

    /// Apresenta; devolve false se for preciso recriar.
    bool Present(VkQueue queue, u32 imageIndex, VkSemaphore renderFinished,
                 bool* outRecreate);

    // formato de depth escolhido (determinístico: preferir D32, fallback D24)
    [[nodiscard]] static VkFormat PickDepthFormat(VkPhysicalDevice pd);

    /// Melhor formato de superfície (query antes de criar swapchain/render pass).
    /// Devolve VK_FORMAT_UNDEFINED se a superfície não for utilizável.
    [[nodiscard]] static VkFormat QuerySurfaceFormat(VkPhysicalDevice pd, VkSurfaceKHR surface);

private:
    bool CreateInternal(u32 width, u32 height, std::string* outError);

    VkPhysicalDevice m_physical = VK_NULL_HANDLE;
    VkDevice         m_device = VK_NULL_HANDLE;
    VkSurfaceKHR     m_surface = VK_NULL_HANDLE;
    u32              m_graphicsFamily = VK_QUEUE_FAMILY_IGNORED;
    u32              m_presentFamily = VK_QUEUE_FAMILY_IGNORED;
    bool             m_vsync = true;
    VkRenderPass     m_renderPass = VK_NULL_HANDLE; // não é dono

    VkSwapchainKHR   m_swapchain = VK_NULL_HANDLE;
    VkFormat         m_format = VK_FORMAT_B8G8R8A8_UNORM;
    VkFormat         m_depthFormat = VK_FORMAT_D32_SFLOAT;
    VkExtent2D       m_extent{0, 0};
    // T3: transform escolhido (IDENTITY quando suportado); 90/180/270
    // implica PRÉ-ROTAÇÃO no RenderSystem (viewport/scissor/aspecto).
    VkSurfaceTransformFlagBitsKHR m_preTransform =
        VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;

    std::vector<VkImage>       m_images;
    std::vector<VkImageView>   m_views;
    VkImage                    m_depthImage = VK_NULL_HANDLE;
    VkDeviceMemory             m_depthMemory = VK_NULL_HANDLE;
    VkImageView                m_depthView = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> m_framebuffers;
};

} // namespace vygo::vr

namespace vygo::vd { class DiagnosticsHub; } // fwd

namespace vygo::vr
{
/// Injeta diagnóstico no swapchain (chamar antes de Create).
void SetSwapchainDiagnostics(vd::DiagnosticsHub* hub);
} // namespace vygo::vr
