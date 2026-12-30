// VYGO Engine — VRenderer/TexturePool.hpp
// Gestão de texturas Vulkan: descodificação → staging → image GPU.
// Cache por caminho; samplers partilhados (linear/nearest).
// RAII: Shutdown liberta tudo; nenhuma textura sobrevive ao device.

#pragma once

#include "VCore/Fundamental.hpp"
#include "VCore/Macros.hpp"

#include <volk.h>

#include <string>
#include <vector>

namespace vygo::vr
{

class RenderSystem;

/// Uma textura em GPU (com cadeia completa de mipmaps).
struct GpuTexture
{
    VkImage        image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView    view = VK_NULL_HANDLE;
    u32            width = 0;
    u32            height = 0;
    u32            mipLevels = 1;
    bool           valid = false;
};

/// Pool de texturas (uma por caminho lógico; reutilização entre materiais).
class TexturePool
{
public:
    TexturePool() = default;
    ~TexturePool() { Shutdown(); }

    VYGO_NON_COPYABLE(TexturePool);

    /// Inicializa samplers + descriptor pool. Chamar depois do RenderSystem.
    bool Initialize(RenderSystem* rs);

    /// Faz upload de RGBA8 (w×h, 4 bytes/pixel). name único por textura.
    /// Devolve índice >= 0 ou -1 (erro Vulkan reportado ao diagnóstico).
    [[nodiscard]] int Upload(const std::string& name, const u8* rgba,
                             u32 width, u32 height);

    /// Índice de textura por nome (-1 se ausente).
    [[nodiscard]] int Find(const std::string& name) const;

    /// Acesso (para bind no pipeline de materiais).
    [[nodiscard]] const GpuTexture& Get(int index) const;

    [[nodiscard]] VkSampler LinearSampler() const { return m_samplerLinear; }
    [[nodiscard]] VkSampler NearestSampler() const { return m_samplerNearest; }

    /// Total de memória GPU aproximada (bytes).
    [[nodiscard]] usize GpuMemoryBytes() const;

    void Shutdown();

    /// Anisotropia máxima suportada (0 = sem suporte; verificado da GPU).
    [[nodiscard]] f32 MaxAnisotropy() const { return m_maxAnisotropy; }
    /// Maior dimensão 2D que a GPU aceita (verificado).
    [[nodiscard]] u32 MaxImageDimension() const { return m_maxImageDimension; }
    /// Número de texturas no pool (validação de índices — bloco 3).
    [[nodiscard]] usize Count() const { return m_textures.size(); }

private:
    RenderSystem* m_rs = nullptr;
    VkSampler m_samplerLinear = VK_NULL_HANDLE;
    VkSampler m_samplerNearest = VK_NULL_HANDLE;
    f32 m_maxAnisotropy = 0.0f;
    u32 m_maxImageDimension = 16384;

    struct Entry
    {
        std::string name;
        GpuTexture  tex;
    };
    std::vector<Entry> m_textures;
};

} // namespace vygo::vr
