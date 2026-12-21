// VYGO Engine — VRenderer/Source/TexturePool.cpp

#include "VRenderer/TexturePool.hpp"
#include "VRenderer/RenderSystem.hpp"

#include <cstring>

namespace vygo::vr
{

bool TexturePool::Initialize(RenderSystem* rs)
{
    if (rs == nullptr || !rs->IsReady()) return false;
    m_rs = rs;
    VkDevice dev = rs->Device();

    // ---- capacidades reais do dispositivo (5A.3): aniso + limits
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(rs->PhysicalDeviceVk(), &props);
    m_maxAnisotropy = (props.limits.maxSamplerAnisotropy > 1.0f)
        ? props.limits.maxSamplerAnisotropy : 0.0f;
    m_maxImageDimension = props.limits.maxImageDimension2D;

    // samplers partilhados: linear com mips + aniso (se suportado)
    VkSamplerCreateInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    si.magFilter = VK_FILTER_LINEAR;
    si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    si.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    if (m_maxAnisotropy > 0.0f)
    {
        si.anisotropyEnable = VK_TRUE;
        si.maxAnisotropy = m_maxAnisotropy;
    }
    si.maxLod = VK_LOD_CLAMP_NONE;
    if (vkCreateSampler(dev, &si, nullptr, &m_samplerLinear) != VK_SUCCESS)
        return false;

    VkSamplerCreateInfo sn = si;
    sn.magFilter = VK_FILTER_NEAREST;
    sn.minFilter = VK_FILTER_NEAREST;
    sn.anisotropyEnable = VK_FALSE;
    if (vkCreateSampler(dev, &sn, nullptr, &m_samplerNearest) != VK_SUCCESS)
        return false;

    // dummy 1x1 branco: binds de materiais sem textura nunca ficam invalidos
    const u8 white[4] = {255, 255, 255, 255};
    if (Upload("__dummy", white, 1, 1) < 0) return false;

    return true;
}

int TexturePool::Upload(const std::string& name, const u8* rgba,
                        u32 width, u32 height)
{
    if (m_rs == nullptr) return -1;
    if (name.empty() || rgba == nullptr || width == 0 || height == 0)
        return -1;
    if (width > 16384 || height > 16384) return -1; // limite hostil

    // já existe com o mesmo nome? substituir (evita duplicados)
    for (usize i = 0; i < m_textures.size(); ++i)
    {
        if (m_textures[i].name == name)
        {
            // libertar a antiga e reutilizar o slot
            GpuTexture& old = m_textures[i].tex;
            VkDevice dev = m_rs->Device();
            if (old.valid)
            {
                vkDestroyImageView(dev, old.view, nullptr);
                vkDestroyImage(dev, old.image, nullptr);
                vkFreeMemory(dev, old.memory, nullptr);
                old = GpuTexture{};
            }
            break;
        }
    }

    VkDevice dev = m_rs->Device();
    // limite real da GPU verificado no Initialize (nunca presumir)
    if (width > m_maxImageDimension || height > m_maxImageDimension)
        return -1;

    // ---- mips: full chain até 1x1 (5A.3)
    u32 mipLevels = 1;
    {
        u32 w2 = width, h2 = height;
        while (w2 > 1 || h2 > 1)
        {
            w2 /= 2; h2 /= 2;
            ++mipLevels;
        }
    }
    const VkDeviceSize imgSize = VkDeviceSize(width) * height * 4;

    // staging buffer
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMem = VK_NULL_HANDLE;
    {
        VkBufferCreateInfo bi{};
        bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bi.size = imgSize;
        bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (vkCreateBuffer(dev, &bi, nullptr, &staging) != VK_SUCCESS)
            return -1;

        VkMemoryRequirements mr{};
        vkGetBufferMemoryRequirements(dev, staging, &mr);
        VkMemoryAllocateInfo ai{};
        ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        ai.allocationSize = mr.size;
        // host visible (simplificação M4: sem heap dedicada)
        VkPhysicalDeviceMemoryProperties props{};
        vkGetPhysicalDeviceMemoryProperties(m_rs->PhysicalDeviceVk(), &props);
        u32 typeIdx = VK_MAX_MEMORY_TYPES;
        for (u32 h = 0; h < props.memoryHeapCount; ++h)
            for (u32 t = 0; t < props.memoryTypeCount; ++t)
            {
                if ((props.memoryTypes[t].propertyFlags &
                     (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
                    (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                     VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
                {
                    typeIdx = t;
                    break;
                }
            }
        if (typeIdx == VK_MAX_MEMORY_TYPES ||
            vkAllocateMemory(dev, &ai, nullptr, &stagingMem) != VK_SUCCESS)
        {
            vkDestroyBuffer(dev, staging, nullptr);
            return -1;
        }
        vkBindBufferMemory(dev, staging, stagingMem, 0);
        void* mapped = nullptr;
        if (vkMapMemory(dev, stagingMem, 0, imgSize, 0, &mapped) != VK_SUCCESS)
        {
            vkDestroyBuffer(dev, staging, nullptr);
            vkFreeMemory(dev, stagingMem, nullptr);
            return -1;
        }
        std::memcpy(mapped, rgba, static_cast<usize>(imgSize));
        vkUnmapMemory(dev, stagingMem);
    }

    // image
    GpuTexture tex;
    {
        VkImageCreateInfo ii{};
        ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = VK_FORMAT_R8G8B8A8_UNORM;
        ii.extent = {width, height, 1};
        ii.mipLevels = mipLevels;
        ii.arrayLayers = 1;
        ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                    VK_IMAGE_USAGE_SAMPLED_BIT;
        ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(dev, &ii, nullptr, &tex.image) != VK_SUCCESS)
        {
            vkDestroyBuffer(dev, staging, nullptr);
            vkFreeMemory(dev, stagingMem, nullptr);
            return -1;
        }
        VkMemoryRequirements imr{};
        vkGetImageMemoryRequirements(dev, tex.image, &imr);
        VkPhysicalDeviceMemoryProperties props{};
        vkGetPhysicalDeviceMemoryProperties(m_rs->PhysicalDeviceVk(), &props);
        u32 imgType = VK_MAX_MEMORY_TYPES;
        for (u32 t = 0; t < props.memoryTypeCount; ++t)
            if (props.memoryTypes[t].propertyFlags &
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
            { imgType = t; break; }
        if (imgType == VK_MAX_MEMORY_TYPES)
            for (u32 t = 0; t < props.memoryTypeCount; ++t)
                if (props.memoryTypes[t].propertyFlags &
                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
                { imgType = t; break; }
        if (imgType == VK_MAX_MEMORY_TYPES)
        {
            vkDestroyImage(dev, tex.image, nullptr);
            vkDestroyBuffer(dev, staging, nullptr);
            vkFreeMemory(dev, stagingMem, nullptr);
            return -1;
        }
        VkMemoryAllocateInfo iai{};
        iai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        iai.allocationSize = imr.size;
        if (vkAllocateMemory(dev, &iai, nullptr, &tex.memory) != VK_SUCCESS)
        {
            vkDestroyImage(dev, tex.image, nullptr);
            vkDestroyBuffer(dev, staging, nullptr);
            vkFreeMemory(dev, stagingMem, nullptr);
            return -1;
        }
        vkBindImageMemory(dev, tex.image, tex.memory, 0);
    }

    // comandos: barrier + copy + barrier
    VkCommandBuffer cmd = m_rs->BeginOneTimeCommands();
    if (cmd == VK_NULL_HANDLE)
    {
        vkDestroyImage(dev, tex.image, nullptr);
        vkFreeMemory(dev, tex.memory, nullptr);
        vkDestroyBuffer(dev, staging, nullptr);
        vkFreeMemory(dev, stagingMem, nullptr);
        return -1;
    }

    VkImageMemoryBarrier toDst{};
    toDst.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toDst.srcAccessMask = 0;
    toDst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toDst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toDst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toDst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toDst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toDst.image = tex.image;
    toDst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                          0, nullptr, 1, &toDst);

    VkBufferImageCopy copy{};
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = {width, height, 1};
    vkCmdCopyBufferToImage(cmd, staging, tex.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    // ---- geração de mipmaps por blits encadeados (5A.3)
    if (mipLevels > 1)
    {
        i32 mipW = i32(width);
        i32 mipH = i32(height);
        for (u32 mip = 1; mip < mipLevels; ++mip)
        {
            VkImageMemoryBarrier bar = toDst;
            bar.subresourceRange.baseMipLevel = mip - 1;
            bar.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            bar.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            bar.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                  VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                                  nullptr, 0, nullptr, 1, &bar);

            VkImageBlit blit{};
            blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            blit.srcSubresource.mipLevel = mip - 1;
            blit.srcSubresource.layerCount = 1;
            blit.srcOffsets[1] = {mipW, mipH, 1};
            blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            blit.dstSubresource.mipLevel = mip;
            blit.dstSubresource.layerCount = 1;
            blit.dstOffsets[1] = {mipW > 1 ? mipW / 2 : 1,
                                  mipH > 1 ? mipH / 2 : 1, 1};
            vkCmdBlitImage(cmd, tex.image,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           tex.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           1, &blit, VK_FILTER_LINEAR);

            mipW = mipW > 1 ? mipW / 2 : 1;
            mipH = mipH > 1 ? mipH / 2 : 1;
        }
    }

    VkImageMemoryBarrier toRead = toDst;
    toRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toRead.subresourceRange.levelCount = mipLevels; // TODOS os mips
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
                          nullptr, 0, nullptr, 1, &toRead);
    m_rs->EndOneTimeCommands(cmd);

    vkDestroyBuffer(dev, staging, nullptr);
    vkFreeMemory(dev, stagingMem, nullptr);

    // view
    VkImageViewCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = tex.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1};
    if (vkCreateImageView(dev, &vi, nullptr, &tex.view) != VK_SUCCESS)
    {
        vkDestroyImage(dev, tex.image, nullptr);
        vkFreeMemory(dev, tex.memory, nullptr);
        return -1;
    }

    tex.width = width;
    tex.height = height;
    tex.valid = true;

    // reutilizar slot ou adicionar
    for (usize i = 0; i < m_textures.size(); ++i)
    {
        if (m_textures[i].name == name)
        {
            m_textures[i].tex = tex;
            return static_cast<int>(i);
        }
    }
    m_textures.push_back({name, tex});
    return static_cast<int>(m_textures.size() - 1);
}

int TexturePool::Find(const std::string& name) const
{
    for (usize i = 0; i < m_textures.size(); ++i)
        if (m_textures[i].name == name) return static_cast<int>(i);
    return -1;
}

const GpuTexture& TexturePool::Get(int index) const
{
    static const GpuTexture kInvalid{};
    if (index < 0 || index >= static_cast<int>(m_textures.size()))
        return kInvalid;
    return m_textures[index].tex;
}

usize TexturePool::GpuMemoryBytes() const
{
    usize total = 0;
    for (const Entry& e : m_textures)
        if (e.tex.valid)
            total += usize(e.tex.width) * e.tex.height * 4;
    return total;
}

void TexturePool::Shutdown()
{
    if (m_rs == nullptr) return;
    VkDevice dev = m_rs->Device();
    for (Entry& e : m_textures)
    {
        if (e.tex.valid)
        {
            vkDestroyImageView(dev, e.tex.view, nullptr);
            vkDestroyImage(dev, e.tex.image, nullptr);
            vkFreeMemory(dev, e.tex.memory, nullptr);
            e.tex = GpuTexture{};
        }
    }
    m_textures.clear();
    if (m_samplerLinear != VK_NULL_HANDLE)
        vkDestroySampler(dev, m_samplerLinear, nullptr);
    if (m_samplerNearest != VK_NULL_HANDLE)
        vkDestroySampler(dev, m_samplerNearest, nullptr);
    m_samplerLinear = VK_NULL_HANDLE;
    m_samplerNearest = VK_NULL_HANDLE;
    m_rs = nullptr;
}

} // namespace vygo::vr
