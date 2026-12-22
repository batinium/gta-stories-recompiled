// [sa] Device's second output (rhi.h openSecondOutput; docs/ANDROID.md "A second screen"), included inside the Vulkan device class.
// Its own surface, swapchain, command buffers, fences and semaphores on the one device and queue: nothing of the main
// window's swapchain knows about it. It shows a finished texture: after the main picture's present, one small submit that
// blits the texture into the display's image. No wait anywhere - an image not free, or the last blits still running: the
// picture is skipped (the next one comes a frame later). Any error: Lost, and the owner closes it.
//
// Present mode: mailbox (else immediate). With FIFO alone an acquire could block the main picture on the second display's
// refresh (Android's loader ignored the acquire timeout for years): such a surface is refused.
        public:
            bool openSecondOutput(void *nativeWindow, uint32_t width, uint32_t height, std::string &why) override
            {
                closeSecondOutput();
                VkSurfaceKHR surface = makeSecondSurface(nativeWindow, why);
                if (!surface)
                    return false;
                m_second.surface = surface;
                if (makeSecondSwapchain(width, height, why))
                    return true;
                closeSecondOutput();
                return false;
            }

            SecondShow showSecondOutput(Texture &picture) override
            {
                SecondOutput &s = m_second;
                if (!s.swapchain)
                    return SecondShow::Lost;
                SecondSlot &slot = s.slots[s.next];
                if (slot.submitted)
                {
                    const VkResult r = vkGetFenceStatus(m_core->device, slot.fence);
                    if (r == VK_NOT_READY)
                        return SecondShow::Skipped;
                    if (r != VK_SUCCESS)
                        return secondLost(r, "fence");
                }
                uint32_t index = 0;
                const VkResult a = vkAcquireNextImageKHR(m_core->device, s.swapchain, 0, slot.acquired, VK_NULL_HANDLE, &index);
                if (a == VK_NOT_READY || a == VK_TIMEOUT)
                    return SecondShow::Skipped;
                if (a != VK_SUCCESS && a != VK_SUBOPTIMAL_KHR)
                    return secondLost(a, "acquire");
                if (slot.submitted)
                {
                    vkResetFences(m_core->device, 1, &slot.fence);
                    slot.submitted = false;
                }
                vkResetCommandPool(m_core->device, slot.pool, 0);
                VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
                bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                vkBeginCommandBuffer(slot.cmd, &bi);
                // the texture was drawn in the frame just submitted to this queue; no command of the frame now being recorded
                // has touched it (its owner draws it once a frame, before present), so its tracked layout is the queue's too
                auto &tex = static_cast<VkTexture &>(picture);
                barrier(slot.cmd, tex, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                secondBarrier(slot.cmd, s.images[index], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                VkImageBlit b{};
                b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                b.srcOffsets[1] = {static_cast<int32_t>(picture.desc().width), static_cast<int32_t>(picture.desc().height), 1};
                b.dstOffsets[1] = {static_cast<int32_t>(s.extent.width), static_cast<int32_t>(s.extent.height), 1};
                const bool same = picture.desc().width == s.extent.width && picture.desc().height == s.extent.height;
                vkCmdBlitImage(slot.cmd, tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               1, &b, same ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
                secondBarrier(slot.cmd, s.images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
                vkEndCommandBuffer(slot.cmd);
                const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
                VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
                si.waitSemaphoreCount = 1;
                si.pWaitSemaphores = &slot.acquired;
                si.pWaitDstStageMask = &waitStage;
                si.commandBufferCount = 1;
                si.pCommandBuffers = &slot.cmd;
                si.signalSemaphoreCount = 1;
                si.pSignalSemaphores = &s.done[index];
                if (const VkResult r = vkQueueSubmit(m_queue, 1, &si, slot.fence); r != VK_SUCCESS)
                    return secondLost(r, "submit");
                slot.submitted = true;
                s.next = (s.next + 1) % kSecondSlots;
                VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
                pi.waitSemaphoreCount = 1;
                pi.pWaitSemaphores = &s.done[index];
                pi.swapchainCount = 1;
                pi.pSwapchains = &s.swapchain;
                pi.pImageIndices = &index;
                const VkResult p = vkQueuePresentKHR(m_queue, &pi);
                // suboptimal: a turned panel says so every time (identity transform, as the main window's); the owner opens
                // the output again when the display's size changes
                return p == VK_SUCCESS || p == VK_SUBOPTIMAL_KHR ? SecondShow::Shown : secondLost(p, "present");
            }

            void closeSecondOutput() override
            {
                SecondOutput &s = m_second;
                if (!s.surface)
                    return;
                vkQueueWaitIdle(m_queue); // the blits and presents under way: their window goes away
                VkDevice d = m_core->device;
                for (SecondSlot &slot : s.slots)
                {
                    if (slot.pool)
                        vkDestroyCommandPool(d, slot.pool, nullptr);
                    if (slot.fence)
                        vkDestroyFence(d, slot.fence, nullptr);
                    if (slot.acquired)
                        vkDestroySemaphore(d, slot.acquired, nullptr);
                }
                for (VkSemaphore done : s.done)
                    vkDestroySemaphore(d, done, nullptr);
                if (s.swapchain)
                    vkDestroySwapchainKHR(d, s.swapchain, nullptr);
                vkDestroySurfaceKHR(m_core->instance, s.surface, nullptr);
                s = SecondOutput{};
                std::fprintf(stderr, "[rhi] second output closed\n");
            }

        private:
            static constexpr uint32_t kSecondSlots = 3; // blits under way at once, at most
            struct SecondSlot
            {
                VkCommandPool pool = VK_NULL_HANDLE;
                VkCommandBuffer cmd = VK_NULL_HANDLE;
                VkFence fence = VK_NULL_HANDLE;
                VkSemaphore acquired = VK_NULL_HANDLE;
                bool submitted = false;
            };
            struct SecondOutput
            {
                VkSurfaceKHR surface = VK_NULL_HANDLE;
                VkSwapchainKHR swapchain = VK_NULL_HANDLE;
                VkExtent2D extent{};
                std::vector<VkImage> images;
                std::vector<VkSemaphore> done; // per image: its blit, waited on by its present
                SecondSlot slots[kSecondSlots];
                uint32_t next = 0;
            } m_second;

            SecondShow secondLost(VkResult r, const char *what)
            {
                std::fprintf(stderr, "[rhi] second output: %s: %s\n", what, vkResultName(r));
                return SecondShow::Lost;
            }

            void secondBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to)
            {
                const bool first = from == VK_IMAGE_LAYOUT_UNDEFINED;
                VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
                b.srcAccessMask = first ? VK_ACCESS_2_NONE : VK_ACCESS_2_TRANSFER_WRITE_BIT;
                b.dstAccessMask = first ? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_NONE;
                b.oldLayout = from;
                b.newLayout = to;
                b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.image = image;
                b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.imageMemoryBarrierCount = 1;
                di.pImageMemoryBarriers = &b;
                pipelineBarrier(cmd, di);
            }

            VkSurfaceKHR makeSecondSurface(void *nativeWindow, std::string &why)
            {
                VkSurfaceKHR made = VK_NULL_HANDLE;
                // SA_SECOND_HEADLESS=1 (tests): a surface with no window (VK_EXT_headless_surface), so the swapchain's path
                // runs on a computer without a second display (createInstance / createDevice turn the extensions on)
                if (secondHeadless())
                {
                    auto create = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(vkGetInstanceProcAddr(m_core->instance, "vkCreateHeadlessSurfaceEXT"));
                    VkHeadlessSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
                    if (!create || create(m_core->instance, &ci, nullptr, &made) != VK_SUCCESS)
                        why = "no headless surface";
                    return made;
                }
#if defined(__ANDROID__)
                // through this instance's own loader (the system's, or a custom driver's: gpu_driver.h)
                auto create = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(vkGetInstanceProcAddr(m_core->instance, "vkCreateAndroidSurfaceKHR"));
                if (!create || !nativeWindow)
                {
                    why = "no Android surface support";
                    return VK_NULL_HANDLE;
                }
                VkAndroidSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
                ci.window = static_cast<ANativeWindow *>(nativeWindow);
                if (const VkResult r = create(m_core->instance, &ci, nullptr, &made); r != VK_SUCCESS)
                    why = std::string("vkCreateAndroidSurfaceKHR: ") + vkResultName(r);
#else
                (void)nativeWindow;
                why = "no second display on this platform";
#endif
                return made;
            }

            bool makeSecondSwapchain(uint32_t width, uint32_t height, std::string &why)
            {
                SecondOutput &s = m_second;
                VkDevice d = m_core->device;
                VkBool32 can = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(m_core->physical, m_queueFamily, s.surface, &can);
                VkSurfaceCapabilitiesKHR caps{};
                if (!can || vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_core->physical, s.surface, &caps) != VK_SUCCESS)
                    return why = "the GPU cannot show on it", false;
                if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
                    return why = "its images cannot be copied into", false;
                uint32_t n = 0;
                vkGetPhysicalDeviceSurfacePresentModesKHR(m_core->physical, s.surface, &n, nullptr);
                std::vector<VkPresentModeKHR> modes(n);
                vkGetPhysicalDeviceSurfacePresentModesKHR(m_core->physical, s.surface, &n, modes.data());
                auto offered = [&](VkPresentModeKHR m) { return std::find(modes.begin(), modes.end(), m) != modes.end(); };
                VkPresentModeKHR mode = VK_PRESENT_MODE_MAILBOX_KHR;
                if (!offered(mode) && !offered(mode = VK_PRESENT_MODE_IMMEDIATE_KHR))
                    return why = "it has no present mode that does not wait", false;
                vkGetPhysicalDeviceSurfaceFormatsKHR(m_core->physical, s.surface, &n, nullptr);
                std::vector<VkSurfaceFormatKHR> formats(n);
                vkGetPhysicalDeviceSurfaceFormatsKHR(m_core->physical, s.surface, &n, formats.data());
                const VkSurfaceFormatKHR *pick = nullptr;
                for (VkFormat want : {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM})
                    for (const VkSurfaceFormatKHR &f : formats)
                        if (!pick && f.format == want && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                            pick = &f;
                if (!pick)
                    return why = "no 8-bit surface format", false;
                VkExtent2D e = caps.currentExtent;
                if (e.width == 0xFFFFFFFFu)
                    e = {width, height};
                e.width = std::clamp(e.width, caps.minImageExtent.width, std::max(caps.minImageExtent.width, caps.maxImageExtent.width));
                e.height = std::clamp(e.height, caps.minImageExtent.height, std::max(caps.minImageExtent.height, caps.maxImageExtent.height));
                if (!e.width || !e.height)
                    return why = "it has no size", false;
                VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
                ci.surface = s.surface;
                ci.minImageCount = std::max(caps.minImageCount + 1u, 3u); // one more than the display holds: an acquire finds one
                if (caps.maxImageCount)
                    ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
                ci.imageFormat = pick->format;
                ci.imageColorSpace = pick->colorSpace;
                ci.imageExtent = e;
                ci.imageArrayLayers = 1;
                ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
                ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
                ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                                     : caps.currentTransform;
                ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
                for (VkCompositeAlphaFlagBitsKHR a : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR})
                    if (caps.supportedCompositeAlpha & a)
                    {
                        ci.compositeAlpha = a;
                        break;
                    }
                ci.presentMode = mode;
                ci.clipped = VK_TRUE;
                if (const VkResult r = vkCreateSwapchainKHR(d, &ci, nullptr, &s.swapchain); r != VK_SUCCESS)
                {
                    s.swapchain = VK_NULL_HANDLE;
                    return why = std::string("vkCreateSwapchainKHR: ") + vkResultName(r), false;
                }
                s.extent = e;
                vkGetSwapchainImagesKHR(d, s.swapchain, &n, nullptr);
                s.images.resize(n);
                vkGetSwapchainImagesKHR(d, s.swapchain, &n, s.images.data());
                VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
                bool ok = true;
                for (uint32_t i = 0; i < n; ++i)
                {
                    VkSemaphore done = VK_NULL_HANDLE;
                    ok = ok && vkCreateSemaphore(d, &sem, nullptr, &done) == VK_SUCCESS;
                    s.done.push_back(done);
                }
                for (SecondSlot &slot : s.slots)
                {
                    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
                    pi.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
                    pi.queueFamilyIndex = m_queueFamily;
                    ok = ok && vkCreateCommandPool(d, &pi, nullptr, &slot.pool) == VK_SUCCESS;
                    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
                    ai.commandPool = slot.pool;
                    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
                    ai.commandBufferCount = 1;
                    ok = ok && vkAllocateCommandBuffers(d, &ai, &slot.cmd) == VK_SUCCESS;
                    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
                    ok = ok && vkCreateFence(d, &fi, nullptr, &slot.fence) == VK_SUCCESS;
                    ok = ok && vkCreateSemaphore(d, &sem, nullptr, &slot.acquired) == VK_SUCCESS;
                }
                if (!ok)
                    return why = "out of memory for its semaphores", false;
                std::fprintf(stderr, "[rhi] second output: swapchain %ux%u, %u images, %s\n", e.width, e.height, n,
                             mode == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" : "immediate");
                return true;
            }

            static bool secondHeadless()
            {
                static const bool on = sa_env::is1("SA_SECOND_HEADLESS");
                return on;
            }
