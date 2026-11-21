#pragma once

#include <cstdint>
#include <memory>
#include <span>

#include <vulkan/vulkan.h>

struct ImGuiContext;

namespace epsilon::render {

struct VulkanDeviceDesc {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    uint32_t api_version = VK_API_VERSION_1_3;
    uint32_t graphics_queue_family = VK_QUEUE_FAMILY_IGNORED;
    std::span<const char* const> instance_extensions;
    std::span<const char* const> device_extensions;

    // The features enabled when the logical device was created.
    bool synchronization2 = false;
    bool dynamic_rendering = false;
    bool sampled_image_update_after_bind = false;
    bool buffer_device_address = false;
    bool maintenance4 = false;
    bool maintenance5 = false;
};

struct VulkanRendererOptions {
    uint32_t frames_in_flight = 2;
    uint32_t max_draw_commands_per_frame = 256;
};

struct VulkanFrame {
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkImageView color_view = VK_NULL_HANDLE;
    VkFormat color_format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent = {};
    // Highest consecutive renderer frame confirmed complete by the host. Initially zero.
    uint64_t completed_through = 0;
};

class VulkanRenderer {
public:
    explicit VulkanRenderer(const VulkanDeviceDesc& device, VulkanRendererOptions options = {});
    // Destroy after all recorded frames finish, while the host device is still alive.
    ~VulkanRenderer();
    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    [[nodiscard]] ImGuiContext* GetImGuiContext() const noexcept;

    // Call after ImGui::Render() in this renderer's context. Commands must already be recording
    // outside a render pass. The host synchronizes the single-sample view and transitions it to
    // COLOR_ATTACHMENT_OPTIMAL before calling. Submit recorded frames in order on one queue.
    // Returns zero when there is nothing to draw, otherwise the frame number to track.
    [[nodiscard]] uint64_t Record(const VulkanFrame& frame);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace epsilon::render
