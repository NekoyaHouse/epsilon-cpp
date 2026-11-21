#include "epsilon/render/vulkan_renderer.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <NRI.h>
#include <Extensions/NRIHelper.h>
#include <Extensions/NRIImgui.h>
#include <Extensions/NRIStreamer.h>
#include <Extensions/NRIWrapperVK.h>

namespace epsilon::render {
namespace {

static_assert(IMGUI_VERSION_NUM == 19291, "NRI v192 is paired with Dear ImGui v1.92.9b");
static_assert(sizeof(ImDrawVert) == 20 && sizeof(ImDrawIdx) == 2 && sizeof(ImTextureData) == 96);
static_assert(ImTextureID_Invalid == 0);

void Check(nri::Result result, const char* operation)
{
    if (result != nri::Result::SUCCESS) {
        throw std::runtime_error(std::string(operation) + " failed (NRI result " +
                                 std::to_string(static_cast<int>(result)) + ")");
    }
}

void ValidateDevice(const VulkanDeviceDesc& desc)
{
    if (!desc.instance || !desc.physical_device || !desc.device ||
        desc.graphics_queue_family == VK_QUEUE_FAMILY_IGNORED) {
        throw std::invalid_argument("A Vulkan instance, physical device, device and graphics queue family are required");
    }
    if (VK_API_VERSION_VARIANT(desc.api_version) != 0 || VK_API_VERSION_MAJOR(desc.api_version) != 1 ||
        VK_API_VERSION_MINOR(desc.api_version) < 3 || VK_API_VERSION_MINOR(desc.api_version) > 4) {
        throw std::invalid_argument("Epsilon requires Vulkan 1.3 or 1.4");
    }
    if (!desc.synchronization2 || !desc.dynamic_rendering || !desc.sampled_image_update_after_bind) {
        throw std::invalid_argument("Enable synchronization2, dynamicRendering and descriptorBindingSampledImageUpdateAfterBind");
    }

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(desc.physical_device, &properties);
    if (VK_API_VERSION_MINOR(properties.apiVersion) < VK_API_VERSION_MINOR(desc.api_version)) {
        throw std::invalid_argument("The requested Vulkan version exceeds the physical device version");
    }

    // NRI v192 derives these VMA capabilities from the physical device. Verify the logical device agrees.
    VkPhysicalDeviceVulkan13Features supported13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features supported12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &supported13};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &supported12};
    vkGetPhysicalDeviceFeatures2(desc.physical_device, &features);
    if (!supported13.synchronization2 || !supported13.dynamicRendering ||
        !supported12.descriptorBindingSampledImageUpdateAfterBind) {
        throw std::invalid_argument("The physical device does not support the required Vulkan features");
    }
    if ((supported12.bufferDeviceAddress && !desc.buffer_device_address) ||
        (supported13.maintenance4 && !desc.maintenance4)) {
        throw std::invalid_argument("NRI requires enabled bufferDeviceAddress and maintenance4 when the physical device supports them");
    }

    const bool uses_maintenance5 = VK_API_VERSION_MINOR(desc.api_version) >= 4 ||
        std::ranges::any_of(desc.device_extensions, [](std::string_view extension) {
            return extension == "VK_KHR_maintenance5";
        });
    if (uses_maintenance5 && !desc.maintenance5) {
        throw std::invalid_argument("Enable maintenance5 for the selected Vulkan version and extensions");
    }

    uint32_t family_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(desc.physical_device, &family_count, nullptr);
    std::vector<VkQueueFamilyProperties> families(family_count);
    vkGetPhysicalDeviceQueueFamilyProperties(desc.physical_device, &family_count, families.data());
    if (desc.graphics_queue_family >= family_count ||
        !(families[desc.graphics_queue_family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) {
        throw std::invalid_argument("The selected Vulkan queue family must support graphics");
    }
}

}  // namespace

struct VulkanRenderer::Impl {
    nri::Device* device = nullptr;
    nri::WrapperVKInterface wrapper{};
    nri::CoreInterface core{};
    nri::StreamerInterface streaming{};
    nri::ImguiInterface imgui_interface{};
    nri::Streamer* streamer = nullptr;
    nri::Imgui* imgui = nullptr;
    ImGuiContext* context = nullptr;
    VulkanRendererOptions options;
    uint64_t last_frame = 0;
    uint64_t completed_through = 0;
    std::vector<ImTextureData*> live_textures;

    ~Impl()
    {
        if (imgui) {
            imgui_interface.DestroyImgui(imgui);
        }
        if (streamer) {
            streaming.DestroyStreamer(streamer);
        }
        if (device) {
            nri::nriDestroyDevice(device);
        }
        if (context) {
            ImGui::DestroyContext(context);
        }
    }
};

VulkanRenderer::VulkanRenderer(const VulkanDeviceDesc& desc, VulkanRendererOptions options)
    : impl_(std::make_unique<Impl>())
{
    ValidateDevice(desc);
    if (options.frames_in_flight == 0 || options.frames_in_flight > 8 ||
        options.max_draw_commands_per_frame == 0 || options.max_draw_commands_per_frame > 65535) {
        throw std::invalid_argument("Use 1 to 8 frames in flight and 1 to 65535 draw commands per frame");
    }
    impl_->options = options;

    const nri::QueueFamilyVKDesc graphics_queue{1, nri::QueueType::GRAPHICS, desc.graphics_queue_family};
    nri::DeviceCreationVKDesc native{};
    native.vkInstance = desc.instance;
    native.vkPhysicalDevice = desc.physical_device;
    native.vkDevice = desc.device;
    native.queueFamilies = &graphics_queue;
    native.queueFamilyNum = 1;
    native.minorVersion = static_cast<uint8_t>(VK_API_VERSION_MINOR(desc.api_version));
    native.vkExtensions = {desc.instance_extensions.data(), static_cast<uint32_t>(desc.instance_extensions.size()),
                           desc.device_extensions.data(), static_cast<uint32_t>(desc.device_extensions.size())};
    // NRI's default abort callback breaks into the debugger. Let the host handle reported failures.
    native.callbackInterface.AbortExecution = [](void*) {};
    Check(nri::nriCreateDeviceFromVKDevice(native, impl_->device), "Wrapping the Vulkan device");

    auto& device = *impl_->device;
    Check(nri::nriGetInterface(device, NRI_INTERFACE(nri::WrapperVKInterface), &impl_->wrapper), "Getting NRI Vulkan interface");
    Check(nri::nriGetInterface(device, NRI_INTERFACE(nri::CoreInterface), &impl_->core), "Getting NRI core interface");
    Check(nri::nriGetInterface(device, NRI_INTERFACE(nri::StreamerInterface), &impl_->streaming), "Getting NRI streamer interface");
    Check(nri::nriGetInterface(device, NRI_INTERFACE(nri::ImguiInterface), &impl_->imgui_interface), "Getting NRI ImGui interface");

    nri::StreamerDesc streaming{};
    streaming.dynamicBufferMemoryLocation = nri::MemoryLocation::HOST_UPLOAD;
    streaming.dynamicBufferDesc.usage = nri::BufferUsageBits::VERTEX | nri::BufferUsageBits::INDEX;
    streaming.queuedFrameNum = options.frames_in_flight;
    // A draw command in NRI v192 takes less than 64 bytes. Only one frame's CPU data is live.
    streaming.hostDataCapacity = 64ull * options.max_draw_commands_per_frame;
    Check(impl_->streaming.CreateStreamer(device, streaming, impl_->streamer), "Creating the NRI streamer");

    const nri::ImguiDesc imgui{options.max_draw_commands_per_frame * options.frames_in_flight};
    Check(impl_->imgui_interface.CreateImgui(device, imgui, impl_->imgui), "Creating the NRI ImGui renderer");

    auto* previous_context = ImGui::GetCurrentContext();
    impl_->context = ImGui::CreateContext();
    ImGui::SetCurrentContext(impl_->context);
    auto& io = ImGui::GetIO();
    io.BackendRendererName = "epsilon_nri_vulkan";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    io.IniFilename = nullptr;
    ImGui::SetCurrentContext(previous_context);
}

VulkanRenderer::~VulkanRenderer() = default;

ImGuiContext* VulkanRenderer::GetImGuiContext() const noexcept
{
    return impl_->context;
}

uint64_t VulkanRenderer::Record(const VulkanFrame& frame)
{
    if (ImGui::GetCurrentContext() != impl_->context) {
        throw std::logic_error("Set the renderer's ImGui context before recording");
    }
    const auto* draw_data = ImGui::GetDrawData();
    if (!draw_data) {
        throw std::logic_error("Call ImGui::Render before recording");
    }
    if (frame.completed_through < impl_->completed_through || frame.completed_through > impl_->last_frame) {
        throw std::invalid_argument("Invalid completed Vulkan renderer frame number");
    }
    impl_->completed_through = frame.completed_through;
    if (!draw_data->CmdListsCount || !frame.extent.width || !frame.extent.height) {
        return 0;
    }
    if (impl_->last_frame - frame.completed_through >= impl_->options.frames_in_flight) {
        throw std::logic_error("The host must retire a Vulkan renderer frame before recording another");
    }
    constexpr auto max_extent = std::numeric_limits<int16_t>::max(); // NRI v192 scissor offsets
    if (!frame.commands || !frame.color_view || frame.extent.width > max_extent || frame.extent.height > max_extent ||
        draw_data->DisplayPos.x != 0 || draw_data->DisplayPos.y != 0 ||
        draw_data->FramebufferScale.x != 1 || draw_data->FramebufferScale.y != 1 ||
        draw_data->DisplaySize.x != static_cast<float>(frame.extent.width) ||
        draw_data->DisplaySize.y != static_cast<float>(frame.extent.height)) {
        throw std::invalid_argument("Provide a color view, a command buffer and single-viewport ImGui data in framebuffer pixels");
    }
    const auto format = nri::nriConvertVKFormatToNRI(static_cast<uint32_t>(frame.color_format));
    if (format == nri::Format::UNKNOWN || !(impl_->core.GetFormatSupport(*impl_->device, format) & nri::FormatSupportBits::BLEND)) {
        throw std::invalid_argument("The Vulkan color format must support blending");
    }

    uint64_t command_count = 0;
    for (const auto* list : draw_data->CmdLists) {
        command_count += list->CmdBuffer.Size;
        for (const auto& command : list->CmdBuffer) {
            if (command.UserCallback || !command.TexRef._TexData) {
                throw std::invalid_argument("NRI rendering requires ImGui-managed textures and draw commands without callbacks");
            }
        }
    }
    if (command_count > impl_->options.max_draw_commands_per_frame) {
        throw std::length_error("The ImGui frame exceeds max_draw_commands_per_frame");
    }

    impl_->live_textures.clear();
    if (draw_data->Textures) {
        for (auto* texture : *draw_data->Textures) {
            // NRI can free these immediately based on ImGui's CPU frame count. Defer that until the GPU catches up.
            if (texture->Status != ImTextureStatus_WantDestroy || frame.completed_through == impl_->last_frame) {
                impl_->live_textures.push_back(texture);
            }
        }
    }

    const nri::CommandBufferVKDesc native{frame.commands, nri::QueueType::GRAPHICS};
    nri::CommandBuffer* commands = nullptr;
    Check(impl_->wrapper.CreateCommandBufferVK(*impl_->device, native, commands), "Wrapping the Vulkan command buffer");

    const nri::CopyImguiDataDesc copy{draw_data->CmdLists.Data, static_cast<uint32_t>(draw_data->CmdListsCount),
                                      impl_->live_textures.data(), static_cast<uint32_t>(impl_->live_textures.size())};
    nri::ImguiRenderData copied{};
    impl_->imgui_interface.CmdCopyImguiData(*commands, *impl_->streamer, *impl_->imgui, copy, copied);
    if (copied.drawCmdNum) {
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = frame.color_view;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = frame.extent;
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        vkCmdBeginRendering(frame.commands, &rendering);
        const nri::DrawImguiDesc draw{{static_cast<nri::Dim_t>(frame.extent.width), static_cast<nri::Dim_t>(frame.extent.height)},
                                      1.0f, format, nri::nriGetFormatProps(format)->isSrgb};
        impl_->imgui_interface.CmdDrawImgui(*commands, copied, draw);
        vkCmdEndRendering(frame.commands);
    }

    impl_->streaming.EndStreamerFrame(*impl_->streamer);
    impl_->core.DestroyCommandBuffer(commands);
    return ++impl_->last_frame;
}

}  // namespace epsilon::render
