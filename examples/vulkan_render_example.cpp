#include <array>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <imgui.h>

#include "epsilon/core/module/module_manager.h"
#include "epsilon/render/gui/click_gui.h"
#include "epsilon/render/vulkan_renderer.h"

namespace {

constexpr VkExtent2D kExtent{656, 432};
constexpr auto kFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkDeviceSize kReadbackSize = kExtent.width * kExtent.height * 4;

class PreviewModule final : public epsilon::Module {
public:
    PreviewModule() : Module("preview", "diagnostics")
    {
        RegisterSetting("Show frame time", true);
        RegisterSetting("Sample interval", 2, 1, 60, 1);
        RegisterSetting("Opacity", 0.75f, 0.0f, 1.0f, 0.05f);
        RegisterSetting("Label", "Preview");
    }
};

void Check(VkResult result, const char* operation)
{
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string(operation) + " failed (Vulkan result " + std::to_string(result) + ")");
    }
}

struct Host {
    epsilon::render::VulkanDeviceDesc device;
    VkQueue queue = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDeviceMemory image_memory = VK_NULL_HANDLE;
    VkBuffer readback = VK_NULL_HANDLE;
    VkDeviceMemory readback_memory = VK_NULL_HANDLE;

    ~Host()
    {
        if (device.device) {
            vkDestroyBuffer(device.device, readback, nullptr);
            vkFreeMemory(device.device, readback_memory, nullptr);
            vkDestroyImageView(device.device, view, nullptr);
            vkDestroyImage(device.device, image, nullptr);
            vkFreeMemory(device.device, image_memory, nullptr);
            vkDestroyFence(device.device, fence, nullptr);
            vkDestroyCommandPool(device.device, pool, nullptr);
            vkDestroyDevice(device.device, nullptr);
        }
        if (device.instance) {
            vkDestroyInstance(device.instance, nullptr);
        }
    }

    void CreateDevice()
    {
        VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        application.pApplicationName = "Epsilon Vulkan example";
        application.apiVersion = device.api_version;
        const VkInstanceCreateInfo instance_info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &application};
        Check(vkCreateInstance(&instance_info, nullptr, &device.instance), "Creating the Vulkan instance");

        uint32_t gpu_count = 0;
        Check(vkEnumeratePhysicalDevices(device.instance, &gpu_count, nullptr), "Counting Vulkan devices");
        std::vector<VkPhysicalDevice> gpus(gpu_count);
        Check(vkEnumeratePhysicalDevices(device.instance, &gpu_count, gpus.data()), "Enumerating Vulkan devices");
        for (const auto gpu : gpus) {
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(gpu, &properties);
            if (properties.apiVersion < device.api_version) {
                continue;
            }
            VkPhysicalDeviceVulkan13Features features13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            VkPhysicalDeviceVulkan12Features features12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &features13};
            VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features12};
            vkGetPhysicalDeviceFeatures2(gpu, &features);
            if (!features13.synchronization2 || !features13.dynamicRendering ||
                !features12.descriptorBindingSampledImageUpdateAfterBind) {
                continue;
            }

            uint32_t family_count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(gpu, &family_count, nullptr);
            std::vector<VkQueueFamilyProperties> families(family_count);
            vkGetPhysicalDeviceQueueFamilyProperties(gpu, &family_count, families.data());
            for (uint32_t index = 0; index < family_count; ++index) {
                if (families[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                    device.graphics_queue_family = index;
                    break;
                }
            }
            if (device.graphics_queue_family == VK_QUEUE_FAMILY_IGNORED) {
                continue;
            }

            device.physical_device = gpu;
            device.synchronization2 = true;
            device.dynamic_rendering = true;
            device.sampled_image_update_after_bind = true;
            device.buffer_device_address = features12.bufferDeviceAddress;
            device.maintenance4 = features13.maintenance4;

            VkPhysicalDeviceVulkan13Features enabled13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            enabled13.synchronization2 = device.synchronization2;
            enabled13.dynamicRendering = device.dynamic_rendering;
            enabled13.maintenance4 = device.maintenance4;
            VkPhysicalDeviceVulkan12Features enabled12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &enabled13};
            enabled12.descriptorBindingSampledImageUpdateAfterBind = device.sampled_image_update_after_bind;
            enabled12.bufferDeviceAddress = device.buffer_device_address;

            const float priority = 1.0f;
            const VkDeviceQueueCreateInfo queue_info{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0,
                                                     device.graphics_queue_family, 1, &priority};
            VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &enabled12};
            info.queueCreateInfoCount = 1;
            info.pQueueCreateInfos = &queue_info;
            Check(vkCreateDevice(gpu, &info, nullptr, &device.device), "Creating the host's Vulkan device");
            vkGetDeviceQueue(device.device, device.graphics_queue_family, 0, &queue);
            return;
        }
        throw std::runtime_error("No graphics device supports the Vulkan features needed by the example");
    }

    void Allocate(VkMemoryRequirements requirements, VkMemoryPropertyFlags flags, VkDeviceMemory& memory) const
    {
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(device.physical_device, &properties);
        for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
            if ((requirements.memoryTypeBits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & flags) == flags) {
                const VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size, i};
                Check(vkAllocateMemory(device.device, &info, nullptr, &memory), "Allocating Vulkan memory");
                return;
            }
        }
        throw std::runtime_error("No suitable Vulkan memory type");
    }

    void CreateResources()
    {
        const VkCommandPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, device.graphics_queue_family};
        Check(vkCreateCommandPool(device.device, &pool_info, nullptr, &pool), "Creating a command pool");
        const VkCommandBufferAllocateInfo commands_info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                                         VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        Check(vkAllocateCommandBuffers(device.device, &commands_info, &commands), "Allocating a command buffer");
        const VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        Check(vkCreateFence(device.device, &fence_info, nullptr, &fence), "Creating a fence");

        VkImageCreateInfo image_info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image_info.imageType = VK_IMAGE_TYPE_2D;
        image_info.format = kFormat;
        image_info.extent = {kExtent.width, kExtent.height, 1};
        image_info.mipLevels = 1;
        image_info.arrayLayers = 1;
        image_info.samples = VK_SAMPLE_COUNT_1_BIT;
        image_info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        Check(vkCreateImage(device.device, &image_info, nullptr, &image), "Creating the color image");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device.device, image, &requirements);
        Allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, image_memory);
        Check(vkBindImageMemory(device.device, image, image_memory, 0), "Binding the color image");

        VkImageViewCreateInfo view_info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view_info.image = image;
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = kFormat;
        view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        Check(vkCreateImageView(device.device, &view_info, nullptr, &view), "Creating the color view");

        const VkBufferCreateInfo buffer_info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, kReadbackSize,
                                              VK_BUFFER_USAGE_TRANSFER_DST_BIT};
        Check(vkCreateBuffer(device.device, &buffer_info, nullptr, &readback), "Creating the readback buffer");
        vkGetBufferMemoryRequirements(device.device, readback, &requirements);
        Allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, readback_memory);
        Check(vkBindBufferMemory(device.device, readback, readback_memory, 0), "Binding the readback buffer");
    }

    void Transition(VkImageLayout before, VkImageLayout after, VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                    VkPipelineStageFlags2 dest_stage, VkAccessFlags2 dest_access) const
    {
        const VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, nullptr, src_stage, src_access,
            dest_stage, dest_access, before, after, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image,
            {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(commands, &dependency);
    }

    uint64_t RecordAndCheck(epsilon::render::VulkanRenderer& renderer, uint64_t completed) const
    {
        Check(vkResetCommandPool(device.device, pool, 0), "Resetting the command pool");
        Check(vkResetFences(device.device, 1, &fence), "Resetting the fence");
        const VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        Check(vkBeginCommandBuffer(commands, &begin), "Beginning command recording");
        Transition(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                   VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        const VkClearColorValue blue{{0.0f, 0.0f, 1.0f, 1.0f}};
        const VkImageSubresourceRange color{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &blue, 1, &color);
        Transition(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

        const auto recorded = renderer.Record({commands, view, kFormat, kExtent, completed});
        if (recorded != completed + 1) {
            throw std::runtime_error("The renderer did not record the expected frame");
        }

        Transition(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {kExtent.width, kExtent.height, 1};
        vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1, &region);
        Check(vkEndCommandBuffer(commands), "Ending command recording");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commands;
        Check(vkQueueSubmit(queue, 1, &submit, fence), "Submitting the host frame");
        Check(vkWaitForFences(device.device, 1, &fence, VK_TRUE, std::numeric_limits<uint64_t>::max()), "Waiting for readback");

        void* mapped = nullptr;
        Check(vkMapMemory(device.device, readback_memory, 0, kReadbackSize, 0, &mapped), "Mapping readback memory");
        const auto* bytes = static_cast<const unsigned char*>(mapped);
        std::array<uint8_t, 4> background{};
        std::array<uint8_t, 4> foreground{};
        std::array<uint8_t, 4> gui{};
        std::memcpy(background.data(), bytes, background.size());
        std::memcpy(foreground.data(), bytes + (20 * kExtent.width + 20) * 4, foreground.size());
        std::memcpy(gui.data(), bytes + (36 * kExtent.width + 600) * 4, gui.size());
        vkUnmapMemory(device.device, readback_memory);
        if (background != std::array<uint8_t, 4>{0, 0, 255, 255} ||
            foreground != std::array<uint8_t, 4>{255, 0, 0, 255} || gui == background) {
            throw std::runtime_error("Readback did not contain the preserved background, ImGui rectangle and ClickGUI");
        }
        return recorded;
    }
};

}  // namespace

int main()
{
    try {
        Host host;
        host.CreateDevice();
        host.CreateResources();
        epsilon::render::VulkanRenderer renderer(host.device);
        ImGui::SetCurrentContext(renderer.GetImGuiContext());
        ImGui::GetIO().DisplaySize = {static_cast<float>(kExtent.width), static_cast<float>(kExtent.height)};
        epsilon::ModuleManager modules;
        modules.Add<PreviewModule>();
        epsilon::render::gui::ClickGui click_gui(modules);
        uint64_t completed = 0;
        for (int frame = 0; frame < 4; ++frame) {
            ImGui::NewFrame();
            ImGui::GetBackgroundDrawList()->AddRectFilled({8, 8}, {32, 32}, IM_COL32(255, 0, 0, 255));
            ImGui::SetNextWindowPos({64, 8}, ImGuiCond_Once);
            click_gui.Draw();
            ImGui::Render();
            completed = host.RecordAndCheck(renderer, completed);
        }
        std::cout << "Vulkan readback verified " << completed << " frames\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
