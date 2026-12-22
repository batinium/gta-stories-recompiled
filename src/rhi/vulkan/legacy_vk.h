// What the Vulkan backend needs on a device below 1.3 (rhi_vulkan.cpp m_legacy): render pass and framebuffer objects
// in place of dynamic rendering, and the Vulkan 1.0 form of the synchronization2 barriers it records.
#pragma once

#include <volk.h>

#include <map>
#include <tuple>

namespace rhi::legacy
{
    // One colour and / or one depth attachment, one subpass. Images are in their attachment layouts when it begins and
    // stay there: the backend's own barriers move them, as around dynamic rendering.
    class RenderPasses
    {
    public:
        VkRenderPass renderPass(VkDevice device, VkFormat color, VkFormat depth, VkSampleCountFlagBits samples, bool clearColor,
                                bool clearDepth)
        {
            VkRenderPass &made = m_passes[{color, depth, samples, clearColor, clearDepth}];
            if (made)
                return made;
            VkAttachmentDescription attachments[2]{};
            VkAttachmentReference colorRef{}, depthRef{};
            VkSubpassDescription subpass{};
            subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            uint32_t count = 0;
            auto add = [&](VkFormat format, VkImageLayout layout, bool clear) {
                VkAttachmentDescription &a = attachments[count];
                a.format = format;
                a.samples = samples;
                a.loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
                a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
                a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
                a.initialLayout = a.finalLayout = layout;
                return VkAttachmentReference{count++, layout};
            };
            if (color != VK_FORMAT_UNDEFINED)
            {
                colorRef = add(color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, clearColor);
                subpass.colorAttachmentCount = 1;
                subpass.pColorAttachments = &colorRef;
            }
            if (depth != VK_FORMAT_UNDEFINED)
            {
                depthRef = add(depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, clearDepth);
                subpass.pDepthStencilAttachment = &depthRef;
            }
            // a pass that loads what the one before it wrote, with no barrier between them
            constexpr VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                                    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                                    VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            constexpr VkAccessFlags writes = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            constexpr VkAccessFlags reads = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
            const VkSubpassDependency before{VK_SUBPASS_EXTERNAL, 0, stages, stages, writes, writes | reads, 0};
            VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
            ci.attachmentCount = count;
            ci.pAttachments = attachments;
            ci.subpassCount = 1;
            ci.pSubpasses = &subpass;
            ci.dependencyCount = 1;
            ci.pDependencies = &before;
            if (vkCreateRenderPass(device, &ci, nullptr, &made) != VK_SUCCESS)
                made = VK_NULL_HANDLE;
            return made;
        }

        // `pass`: any render pass of these formats (load ops don't matter for a framebuffer)
        VkFramebuffer framebuffer(VkDevice device, VkRenderPass pass, VkImageView color, VkImageView depth, VkExtent2D extent)
        {
            VkFramebuffer &made = m_framebuffers[{color, depth, extent.width, extent.height}];
            if (made)
                return made;
            VkImageView views[2];
            uint32_t count = 0;
            if (color)
                views[count++] = color;
            if (depth)
                views[count++] = depth;
            VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            ci.renderPass = pass;
            ci.attachmentCount = count;
            ci.pAttachments = views;
            ci.width = extent.width;
            ci.height = extent.height;
            ci.layers = 1;
            if (vkCreateFramebuffer(device, &ci, nullptr, &made) != VK_SUCCESS)
                made = VK_NULL_HANDLE;
            return made;
        }

        // before `view` is destroyed (the GPU is done with it)
        void dropView(VkDevice device, VkImageView view)
        {
            for (auto it = m_framebuffers.begin(); it != m_framebuffers.end();)
                if (std::get<0>(it->first) == view || std::get<1>(it->first) == view)
                {
                    vkDestroyFramebuffer(device, it->second, nullptr);
                    it = m_framebuffers.erase(it);
                }
                else
                    ++it;
        }

        void destroy(VkDevice device)
        {
            for (auto &f : m_framebuffers)
                vkDestroyFramebuffer(device, f.second, nullptr);
            for (auto &p : m_passes)
                vkDestroyRenderPass(device, p.second, nullptr);
            m_framebuffers.clear();
            m_passes.clear();
        }

    private:
        std::map<std::tuple<VkFormat, VkFormat, VkSampleCountFlagBits, bool, bool>, VkRenderPass> m_passes;
        std::map<std::tuple<VkImageView, VkImageView, uint32_t, uint32_t>, VkFramebuffer> m_framebuffers;
    };

    // The bits the backend uses have the same values in both APIs; only shader-sampled reads are 1.3's own
    inline VkAccessFlags access(VkAccessFlags2 a)
    {
        VkAccessFlags out = static_cast<VkAccessFlags>(a & 0xFFFFFFFFull);
        if (a & VK_ACCESS_2_SHADER_SAMPLED_READ_BIT)
            out |= VK_ACCESS_SHADER_READ_BIT;
        return out;
    }

    inline void pipelineBarrier(VkCommandBuffer cmd, const VkDependencyInfo &info)
    {
        VkPipelineStageFlags src = 0, dst = 0;
        VkMemoryBarrier memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        VkImageMemoryBarrier image{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        if (info.memoryBarrierCount) // one barrier of either kind a call
        {
            const VkMemoryBarrier2 &b = info.pMemoryBarriers[0];
            src = static_cast<VkPipelineStageFlags>(b.srcStageMask);
            dst = static_cast<VkPipelineStageFlags>(b.dstStageMask);
            memory.srcAccessMask = access(b.srcAccessMask);
            memory.dstAccessMask = access(b.dstAccessMask);
        }
        if (info.imageMemoryBarrierCount)
        {
            const VkImageMemoryBarrier2 &b = info.pImageMemoryBarriers[0];
            src = static_cast<VkPipelineStageFlags>(b.srcStageMask);
            dst = static_cast<VkPipelineStageFlags>(b.dstStageMask);
            image.srcAccessMask = access(b.srcAccessMask);
            image.dstAccessMask = access(b.dstAccessMask);
            image.oldLayout = b.oldLayout;
            image.newLayout = b.newLayout;
            image.srcQueueFamilyIndex = b.srcQueueFamilyIndex;
            image.dstQueueFamilyIndex = b.dstQueueFamilyIndex;
            image.image = b.image;
            image.subresourceRange = b.subresourceRange;
        }
        vkCmdPipelineBarrier(cmd, src ? src : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, dst ? dst : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                             info.memoryBarrierCount, &memory, 0, nullptr, info.imageMemoryBarrierCount, &image);
    }
}
