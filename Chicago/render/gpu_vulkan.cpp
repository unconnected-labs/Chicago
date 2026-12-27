// Vulkan 1.0, which evrey card and driver that has Vulkan at all can do
#include "render/gpu.hpp"

#include <SDL3/SDL_vulkan.h>
#include <array>
#include <cstring>
#include <stdexcept>

namespace chicago {
namespace {

void check(VkResult result, const char* what) {
    if (result < 0)
        throw std::runtime_error(std::string("Vulkan: ") + what + " failed (VkResult " + std::to_string(result) + ")");
}
#define VK(call) check(call, #call)

constexpr std::size_t kFrames = 2;
constexpr VkFormat kColorFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;
constexpr VkPipelineStageFlags kAll = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;

// everything before it is done and visible to everything after
void barrier(VkCommandBuffer cmd) {
    VkMemoryBarrier all{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    all.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    all.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, kAll, kAll, 0, 1, &all, 0, nullptr, 0, nullptr);
}

void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
    vkCmdPipelineBarrier(cmd, kAll, kAll, 0, 0, nullptr, 0, nullptr, 1, &b);
}

struct Image {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};
struct Texture {
    Image image;  // a render target's is owned by the world, not by this
    VkDescriptorSet set{}, smooth_set{};
    bool owned = true, smooth = false;
};
struct Buffer {
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    void* mapped = nullptr;
};
struct Frame {
    VkCommandBuffer cmd{};
    VkSemaphore acquired{};
    VkFence fence{};
};
struct Moving {
    Buffer vertices, indices;
};

struct World {
    Image color, depth, color_copy, depth_copy, preview_color, preview_depth;
    VkFramebuffer framebuffer{}, labels{}, preview{};
    Buffer vertices, indices, instances, materials, identity, uniform, preview_uniform;
    std::array<Moving, kFrames> moving{};
    std::vector<VkSampler> samplers;
    VkDescriptorSetLayout set_layout{};
    VkDescriptorPool pool{};
    VkDescriptorSet set{}, preview_set{};
    VkPipelineLayout layout{};
    VkPipeline pipelines[2][2][2]{};  // blended, culled, writing depth
    std::uint32_t first_actor_material = 0;
    // where the whole array does not fit: a set of two textures for each pair in use
    VkDescriptorSetLayout pair_layout{};
    VkDescriptorPool pair_pool{};
    std::map<std::pair<int, int>, VkDescriptorSet> pairs;
    std::vector<VkDescriptorImageInfo> images;
    std::vector<Material> known;
    std::size_t turn = 0;
    VkExtent2D size{};
    TextureId output = 0, preview_id = 0;
};

class Vulkan final : public Gpu {
public:
    Vulkan(SDL_Window* window, const std::string& shader_dir, bool allow_cpu);
    ~Vulkan() override;
    const char* name() const override { return name_.c_str(); }
    bool block_compression() const override { return block_compression_; }
    std::vector<TextureId> add(std::span<const Pixels> pictures) override;
    void release(TextureId id) override;
    void create_world(const WorldMesh&, const std::string& shader_dir, VkExtent2D size, TextureId& output,
                      TextureId& preview) override;
    void resize_world(VkExtent2D size) override;
    void destroy_world() override;
    void draw(const Scene* scene, Color clear, std::span<const Quad> quads, const char* capture_path) override;
    void set_vsync(bool on) override;
    VkExtent2D extent() const override { return extent_; }

private:
    void create_device(bool allow_cpu);
    void create_swapchain();
    VkDescriptorSet pair_set(const Material& material);
    void new_surface();
    void destroy_swapchain();
    VkRenderPass render_pass(VkFormat color, bool depth, VkAttachmentLoadOp load) const;
    VkFramebuffer framebuffer(VkRenderPass pass, VkImageView color, VkImageView depth, VkExtent2D size) const;
    void begin_pass(VkCommandBuffer cmd, VkRenderPass pass, VkFramebuffer target, VkExtent2D size,
                    const float* clear);
    VkShaderModule load_shader(const std::string& path) const;
    VkPipeline pipeline(const std::string& vert, const std::string& frag, VkPipelineLayout layout, VkRenderPass pass,
                        const VkPipelineVertexInputStateCreateInfo* input, bool blend, bool cull, bool depth_write) const;
    std::uint32_t memory_type(std::uint32_t bits, VkMemoryPropertyFlags flags) const;
    Buffer create_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host = true) const;
    Buffer upload_buffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage);
    void destroy_buffer(const Buffer& buffer) const;
    Image create_image(VkExtent2D size, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                       std::uint32_t mips = 1) const;
    void destroy_image(Image& image) const;
    VkCommandBuffer begin_commands();
    void end_commands(VkCommandBuffer cmd);
    void record_texture(VkCommandBuffer cmd, const Buffer& staging, Texture& t, const Pixels& p);
    VkSampler make_sampler(VkFilter filter, VkSamplerAddressMode mode, float max_lod) const;
    void write_descriptors(const Texture& t);
    TextureId register_texture(Texture t);
    void create_targets(VkExtent2D size);
    void destroy_targets();
    void record_world(VkCommandBuffer cmd, const Scene& scene, std::span<const Quad> quads);
    void draw_quads(VkCommandBuffer cmd, std::span<const Quad> quads, bool world, VkExtent2D target);

    SDL_Window* window_;
    std::string name_;
    VkInstance instance_{};
    VkSurfaceKHR surface_{};
    VkPhysicalDevice gpu_{};
    VkDevice device_{};
    std::uint32_t queue_family_ = 0;
    VkQueue queue_{};
    VkCommandPool pool_{};
    VkSwapchainKHR swapchain_{};
    VkSurfaceFormatKHR format_{};
    VkExtent2D extent_{};
    bool can_capture_ = false, vsync_ = true, block_compression_ = false;
    bool few_textures_ = false;
    std::vector<VkImage> images_;
    std::vector<VkImageView> views_;
    std::vector<VkFramebuffer> targets_;
    std::vector<VkSemaphore> rendered_;  // one per swapchain image
    // the window, the world's first pass, its second over it, the names over both
    VkRenderPass window_pass_{}, solid_pass_{}, late_pass_{}, labels_pass_{}, preview_pass_{};
    VkSampler sampler_{}, smooth_sampler_{};
    VkDescriptorSetLayout set_layout_{};
    VkDescriptorPool descriptor_pool_{};
    VkPipelineLayout layout_{};
    VkPipeline pipeline_{}, label_pipeline_{};
    std::array<Frame, kFrames> frames_{};
    std::size_t frame_ = 0;
    std::vector<Texture> textures_;
    std::vector<TextureId> free_ids_;
    std::unique_ptr<World> world_;
};

Vulkan::Vulkan(SDL_Window* window, const std::string& shader_dir, bool allow_cpu) : window_(window) {
    create_device(allow_cpu);

    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = queue_family_;
    VK(vkCreateCommandPool(device_, &pool, nullptr, &pool_));
    for (Frame& frame : frames_) {
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = pool_;
        alloc.commandBufferCount = 1;
        VK(vkAllocateCommandBuffers(device_, &alloc, &frame.cmd));
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK(vkCreateSemaphore(device_, &semaphore, nullptr, &frame.acquired));
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        VK(vkCreateFence(device_, &fence, nullptr, &frame.fence));
    }

    // UNORM, so colours and fades match the source images without conversion
    std::uint32_t n = 0;
    VK(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_, surface_, &n, nullptr));
    std::vector<VkSurfaceFormatKHR> formats(n);
    VK(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_, surface_, &n, formats.data()));
    format_ = formats.at(0);
    for (const auto& f : formats)
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM) format_ = f;
    if (format_.format != VK_FORMAT_B8G8R8A8_UNORM)  // Android: red first
        for (const auto& f : formats)
            if (f.format == VK_FORMAT_R8G8B8A8_UNORM) format_ = f;
    if (format_.format == VK_FORMAT_UNDEFINED) format_.format = VK_FORMAT_B8G8R8A8_UNORM;

    window_pass_ = render_pass(format_.format, false, VK_ATTACHMENT_LOAD_OP_CLEAR);
    solid_pass_ = render_pass(kColorFormat, true, VK_ATTACHMENT_LOAD_OP_CLEAR);
    late_pass_ = render_pass(kColorFormat, true, VK_ATTACHMENT_LOAD_OP_LOAD);
    labels_pass_ = render_pass(kColorFormat, false, VK_ATTACHMENT_LOAD_OP_LOAD);
    preview_pass_ = render_pass(kColorFormat, true, VK_ATTACHMENT_LOAD_OP_CLEAR);
    create_swapchain();

    sampler_ = make_sampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0);
    smooth_sampler_ = make_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0);

    const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                               VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    set.bindingCount = 1;
    set.pBindings = &binding;
    VK(vkCreateDescriptorSetLayout(device_, &set, nullptr, &set_layout_));
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxTextures * 2};
    VkDescriptorPoolCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    descriptors.maxSets = kMaxTextures * 2;
    descriptors.poolSizeCount = 1;
    descriptors.pPoolSizes = &size;
    VK(vkCreateDescriptorPool(device_, &descriptors, nullptr, &descriptor_pool_));

    const VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &set_layout_;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    VK(vkCreatePipelineLayout(device_, &layout, nullptr, &layout_));

    const std::string vert = shader_dir + "quad.vert.spv", frag = shader_dir + "quad.frag.spv";
    pipeline_ = pipeline(vert, frag, layout_, window_pass_, nullptr, true, false, false);
    label_pipeline_ = pipeline(vert, frag, layout_, labels_pass_, nullptr, true, false, false);
}

Vulkan::~Vulkan() {
    vkDeviceWaitIdle(device_);
    destroy_world();
    for (Texture& t : textures_)
        if (t.owned) destroy_image(t.image);
    for (Frame& frame : frames_) {
        vkDestroySemaphore(device_, frame.acquired, nullptr);
        vkDestroyFence(device_, frame.fence, nullptr);
    }
    destroy_swapchain();
    for (VkRenderPass pass : {window_pass_, solid_pass_, late_pass_, labels_pass_, preview_pass_})
        vkDestroyRenderPass(device_, pass, nullptr);
    vkDestroyPipeline(device_, pipeline_, nullptr);
    vkDestroyPipeline(device_, label_pipeline_, nullptr);
    vkDestroyPipelineLayout(device_, layout_, nullptr);
    vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
    vkDestroyDescriptorSetLayout(device_, set_layout_, nullptr);
    vkDestroySampler(device_, sampler_, nullptr);
    vkDestroySampler(device_, smooth_sampler_, nullptr);
    vkDestroyCommandPool(device_, pool_, nullptr);
    vkDestroyDevice(device_, nullptr);
    SDL_Vulkan_DestroySurface(instance_, surface_, nullptr);
    vkDestroyInstance(instance_, nullptr);
}

void Vulkan::create_device(bool allow_cpu) {
    Uint32 count = 0;
    const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
    if (!extensions) throw std::runtime_error(std::string("Vulkan: ") + SDL_GetError());

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Chicago";
    // the newest the loader has
    std::uint32_t loader = VK_API_VERSION_1_0;
    if (const auto ask = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
            vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion")))
        VK(ask(&loader));
    app.apiVersion = loader;
    VkInstanceCreateInfo instance{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instance.pApplicationInfo = &app;
    instance.enabledExtensionCount = count;
    instance.ppEnabledExtensionNames = extensions;
    VK(vkCreateInstance(&instance, nullptr, &instance_));
    if (!SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_))
        throw std::runtime_error(std::string("Vulkan: ") + SDL_GetError());

    std::uint32_t n = 0;
    VK(vkEnumeratePhysicalDevices(instance_, &n, nullptr));
    std::vector<VkPhysicalDevice> gpus(n);
    VK(vkEnumeratePhysicalDevices(instance_, &n, gpus.data()));

    // the best device with a queue that draws and presents
    int best = 0;
    for (VkPhysicalDevice gpu : gpus) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(gpu, &props);
        VkPhysicalDeviceFeatures have{};
        vkGetPhysicalDeviceFeatures(gpu, &have);
        const bool cpu = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
        const VkPhysicalDeviceLimits& l = props.limits;
        if (cpu && !allow_cpu) continue;
        const bool few = SDL_getenv("CHICAGO_FEW_TEXTURES") || !have.shaderSampledImageArrayDynamicIndexing ||
                         l.maxPerStageDescriptorSampledImages < kWorldTextures + 2 ||
                         l.maxPerStageDescriptorSamplers < kWorldTextures + 2;
        const int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
                        : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
        if (score <= best) continue;
        std::uint32_t families = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, nullptr);
        std::vector<VkQueueFamilyProperties> list(families);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, list.data());
        for (std::uint32_t i = 0; i < families; ++i) {
            VkBool32 present = VK_FALSE;
            VK(vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface_, &present));
            if ((list[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                gpu_ = gpu;
                few_textures_ = few;
                queue_family_ = i;
                best = score;
                const std::uint32_t v = std::min(props.apiVersion, loader);
                name_ = "Vulkan " + std::to_string(VK_API_VERSION_MAJOR(v)) + "." +
                        std::to_string(VK_API_VERSION_MINOR(v)) + " on " + props.deviceName;
                break;
            }
        }
    }
    if (!gpu_) throw std::runtime_error("Vulkan: no device here can draw the game");

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = queue_family_;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    VkPhysicalDeviceFeatures base{}, have{};
    vkGetPhysicalDeviceFeatures(gpu_, &have);
    base.textureCompressionBC = have.textureCompressionBC, block_compression_ = have.textureCompressionBC;
    base.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
    const char* swapchain = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo device{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    device.queueCreateInfoCount = 1;
    device.pQueueCreateInfos = &queue;
    device.enabledExtensionCount = 1;
    device.ppEnabledExtensionNames = &swapchain;
    device.pEnabledFeatures = &base;
    VK(vkCreateDevice(gpu_, &device, nullptr, &device_));
    vkGetDeviceQueue(device_, queue_family_, 0, &queue_);
}

VkRenderPass Vulkan::render_pass(VkFormat color, bool depth, VkAttachmentLoadOp load) const {
    VkAttachmentDescription attachments[2]{};
    for (auto& a : attachments) {
        a.samples = VK_SAMPLE_COUNT_1_BIT;
        a.loadOp = load;
        a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    }
    attachments[0].format = color;
    attachments[0].initialLayout = attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[1].format = kDepthFormat;
    attachments[1].initialLayout = attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference color_at{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkAttachmentReference depth_at{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color_at;
    if (depth) subpass.pDepthStencilAttachment = &depth_at;
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    info.attachmentCount = depth ? 2 : 1;
    info.pAttachments = attachments;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    VkRenderPass pass{};
    VK(vkCreateRenderPass(device_, &info, nullptr, &pass));
    return pass;
}

VkFramebuffer Vulkan::framebuffer(VkRenderPass pass, VkImageView color, VkImageView depth, VkExtent2D size) const {
    const VkImageView views[]{color, depth};
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass = pass;
    info.attachmentCount = depth ? 2 : 1;
    info.pAttachments = views;
    info.width = size.width;
    info.height = size.height;
    info.layers = 1;
    VkFramebuffer out{};
    VK(vkCreateFramebuffer(device_, &info, nullptr, &out));
    return out;
}

void Vulkan::begin_pass(VkCommandBuffer cmd, VkRenderPass pass, VkFramebuffer target, VkExtent2D size,
                        const float* clear) {
    barrier(cmd);
    VkClearValue values[2]{};
    if (clear) std::memcpy(values[0].color.float32, clear, 16);
    values[1].depthStencil = {0.0f, 0};  // reversed: 0 is farthest
    VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    info.renderPass = pass;
    info.framebuffer = target;
    info.renderArea = {{0, 0}, size};
    info.clearValueCount = 2;
    info.pClearValues = values;
    vkCmdBeginRenderPass(cmd, &info, VK_SUBPASS_CONTENTS_INLINE);
    const VkViewport viewport{0, 0, float(size.width), float(size.height), 0, 1};
    const VkRect2D scissor{{0, 0}, size};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
}

void Vulkan::create_swapchain() {
    VkSurfaceCapabilitiesKHR caps;
    const VkResult asked = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_, surface_, &caps);
    if (asked == VK_ERROR_SURFACE_LOST_KHR) return new_surface();  // the next draw() goes on
    check(asked, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    extent_ = caps.currentExtent;
    if (extent_.width == UINT32_MAX) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        extent_.width = std::clamp<std::uint32_t>(w, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent_.height = std::clamp<std::uint32_t>(h, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent_.width == 0 || extent_.height == 0) return;  // minimised

    can_capture_ = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) &&
                   format_.format == VK_FORMAT_B8G8R8A8_UNORM;
    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = surface_;
    info.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount) info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
    info.imageFormat = format_.format;
    info.imageColorSpace = format_.colorSpace;
    info.imageExtent = extent_;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                      (can_capture_ ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0);
#ifdef __ANDROID__
    // drawn upright as the window is
    info.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
#else
    info.preTransform = caps.currentTransform;
#endif
    info.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                              ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;  // vsync, alway available
    std::uint32_t n = 0;
    if (!vsync_) {
        VK(vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_, surface_, &n, nullptr));
        std::vector<VkPresentModeKHR> modes(n);
        VK(vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_, surface_, &n, modes.data()));
        for (VkPresentModeKHR wanted : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR})
            if (std::find(modes.begin(), modes.end(), wanted) != modes.end()) info.presentMode = wanted;
    }
    info.clipped = VK_TRUE;
    VK(vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_));

    VK(vkGetSwapchainImagesKHR(device_, swapchain_, &n, nullptr));
    images_.resize(n);
    VK(vkGetSwapchainImagesKHR(device_, swapchain_, &n, images_.data()));
    for (VkImage image : images_) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format_.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VK(vkCreateImageView(device_, &view, nullptr, &views_.emplace_back()));
        targets_.push_back(framebuffer(window_pass_, views_.back(), VK_NULL_HANDLE, extent_));
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK(vkCreateSemaphore(device_, &semaphore, nullptr, &rendered_.emplace_back()));
    }
}

// Android takes the surface away with the app off screen
void Vulkan::new_surface() {
    SDL_Vulkan_DestroySurface(instance_, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_)) return;  // not back yet
    VkBool32 present = VK_FALSE;
    VK(vkGetPhysicalDeviceSurfaceSupportKHR(gpu_, queue_family_, surface_, &present));
}

void Vulkan::destroy_swapchain() {
    for (VkFramebuffer f : targets_) vkDestroyFramebuffer(device_, f, nullptr);
    for (VkImageView view : views_) vkDestroyImageView(device_, view, nullptr);
    for (VkSemaphore s : rendered_) vkDestroySemaphore(device_, s, nullptr);
    targets_.clear();
    views_.clear();
    rendered_.clear();
    images_.clear();
    vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
}

void Vulkan::set_vsync(bool on) {
    if (on == vsync_) return;
    vsync_ = on;
    vkDeviceWaitIdle(device_);
    destroy_swapchain();  // the next draw() makes a new one
}

VkShaderModule Vulkan::load_shader(const std::string& path) const {
    std::size_t size = 0;
    void* code = SDL_LoadFile(path.c_str(), &size);
    if (!code) throw std::runtime_error("missing shader " + path);
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = size;
    info.pCode = static_cast<const std::uint32_t*>(code);
    VkShaderModule module{};
    const VkResult result = vkCreateShaderModule(device_, &info, nullptr, &module);
    SDL_free(code);
    check(result, "vkCreateShaderModule");
    return module;
}

VkPipeline Vulkan::pipeline(const std::string& vert_path, const std::string& frag_path, VkPipelineLayout layout,
                            VkRenderPass pass, const VkPipelineVertexInputStateCreateInfo* input, bool blend,
                            bool cull, bool depth_write) const {
    const VkShaderModule vert = load_shader(vert_path), frag = load_shader(frag_path);
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (auto& s : stages) {
        s.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        s.pName = "main";
    }
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;

    const VkPipelineVertexInputStateCreateInfo none{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = input ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.lineWidth = 1.0f;
    raster.cullMode = cull ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;  // Godot winding, after the y flip
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState attachment{};
    attachment.blendEnable = blend ? VK_TRUE : VK_FALSE;
    attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    attachment.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blending.attachmentCount = 1;
    blending.pAttachments = &attachment;
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = states;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable = input ? VK_TRUE : VK_FALSE;
    depth.depthWriteEnable = depth_write ? VK_TRUE : VK_FALSE;
    depth.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;  // the world's depth is reversed

    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = input ? input : &none;
    info.pDepthStencilState = &depth;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pColorBlendState = &blending;
    info.pDynamicState = &dynamic;
    info.layout = layout;
    info.renderPass = pass;
    VkPipeline out{};
    const VkResult result = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &out);
    vkDestroyShaderModule(device_, vert, nullptr);
    vkDestroyShaderModule(device_, frag, nullptr);
    check(result, "vkCreateGraphicsPipelines");
    return out;
}

std::uint32_t Vulkan::memory_type(std::uint32_t bits, VkMemoryPropertyFlags flags) const {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(gpu_, &props);
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags) return i;
    throw std::runtime_error("Vulkan: no suitable memory type");
}

Buffer Vulkan::create_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host) const {
    Buffer out;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = std::max<VkDeviceSize>(size, 16);
    info.usage = usage;
    VK(vkCreateBuffer(device_, &info, nullptr, &out.buffer));
    VkMemoryRequirements need;
    vkGetBufferMemoryRequirements(device_, out.buffer, &need);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = need.size;
    alloc.memoryTypeIndex = memory_type(
        need.memoryTypeBits, host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                                  : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK(vkAllocateMemory(device_, &alloc, nullptr, &out.memory));
    VK(vkBindBufferMemory(device_, out.buffer, out.memory, 0));
    if (host) VK(vkMapMemory(device_, out.memory, 0, VK_WHOLE_SIZE, 0, &out.mapped));
    return out;
}

void Vulkan::destroy_buffer(const Buffer& buffer) const {
    vkDestroyBuffer(device_, buffer.buffer, nullptr);
    vkFreeMemory(device_, buffer.memory, nullptr);
}

Buffer Vulkan::upload_buffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage) {
    const Buffer staging = create_buffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    std::memcpy(staging.mapped, data, size);
    const Buffer out = create_buffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
    const VkCommandBuffer cmd = begin_commands();
    const VkBufferCopy copy{0, 0, size};
    vkCmdCopyBuffer(cmd, staging.buffer, out.buffer, 1, &copy);
    end_commands(cmd);
    destroy_buffer(staging);
    return out;
}

// loading happens before or between frames, so blocking submits are fine
VkCommandBuffer Vulkan::begin_commands() {
    VkCommandBufferAllocateInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    info.commandPool = pool_;
    info.commandBufferCount = 1;
    VkCommandBuffer cmd{};
    VK(vkAllocateCommandBuffers(device_, &info, &cmd));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK(vkBeginCommandBuffer(cmd, &begin));
    return cmd;
}

void Vulkan::end_commands(VkCommandBuffer cmd) {
    VK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    VK(vkQueueSubmit(queue_, 1, &submit, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue_));
    vkFreeCommandBuffers(device_, pool_, 1, &cmd);
}

Image Vulkan::create_image(VkExtent2D size, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                           std::uint32_t mips) const {
    Image out;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {size.width, size.height, 1};
    info.mipLevels = mips;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.usage = usage;
    VK(vkCreateImage(device_, &info, nullptr, &out.image));
    VkMemoryRequirements need;
    vkGetImageMemoryRequirements(device_, out.image, &need);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = need.size;
    alloc.memoryTypeIndex = memory_type(need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK(vkAllocateMemory(device_, &alloc, nullptr, &out.memory));
    VK(vkBindImageMemory(device_, out.image, out.memory, 0));
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = out.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {aspect, 0, mips, 0, 1};
    VK(vkCreateImageView(device_, &view, nullptr, &out.view));
    return out;
}

void Vulkan::destroy_image(Image& image) const {
    vkDestroyImageView(device_, image.view, nullptr);
    vkDestroyImage(device_, image.image, nullptr);
    vkFreeMemory(device_, image.memory, nullptr);
    image = {};
}

void Vulkan::record_texture(VkCommandBuffer cmd, const Buffer& staging, Texture& t, const Pixels& p) {
    std::uint32_t mips = 1;
    while (p.mipmaps && (std::max(p.width, p.height) >> mips)) ++mips;
    t.image = create_image({p.width, p.height}, p.bc1 ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK : kColorFormat,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                               VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, mips);
    const VkImage image = t.image.image;
    transition(cmd, image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {p.width, p.height, 1};
    vkCmdCopyBufferToImage(cmd, staging.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    // blit each mip from the one above, keeping every level in GENERAL meanwhile
    transition(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL);
    for (std::uint32_t level = 1; level < mips; ++level) {
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
        blit.srcOffsets[1] = {int(std::max(p.width >> (level - 1), 1u)), int(std::max(p.height >> (level - 1), 1u)), 1};
        blit.dstOffsets[1] = {int(std::max(p.width >> level, 1u)), int(std::max(p.height >> level, 1u)), 1};
        vkCmdBlitImage(cmd, image, VK_IMAGE_LAYOUT_GENERAL, image, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                       VK_FILTER_LINEAR);
        transition(cmd, image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    }
    transition(cmd, image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

std::vector<TextureId> Vulkan::add(std::span<const Pixels> pictures) {
    std::vector<TextureId> out;
    // sent up 64 MB or so at a time, so the staging memory stays small
    for (std::size_t i = 0; i < pictures.size();) {
        const VkCommandBuffer cmd = begin_commands();
        std::vector<Buffer> staging;
        std::vector<Texture> made;
        for (std::size_t sent = 0; i < pictures.size() && sent < (64u << 20); ++i) {
            const Pixels& p = pictures[i];
            const Buffer& buffer = staging.emplace_back(create_buffer(p.bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT));
            std::memcpy(buffer.mapped, p.data, p.bytes);
            Texture& t = made.emplace_back();
            t.smooth = p.smooth;
            record_texture(cmd, buffer, t, p);
            sent += p.bytes;
        }
        end_commands(cmd);
        for (const Buffer& buffer : staging) destroy_buffer(buffer);
        for (const Texture& t : made) out.push_back(register_texture(t));
    }
    return out;
}

VkSampler Vulkan::make_sampler(VkFilter filter, VkSamplerAddressMode mode, float max_lod) const {
    VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    info.magFilter = info.minFilter = filter;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.addressModeU = info.addressModeV = info.addressModeW = mode;
    info.maxLod = max_lod;
    VkSampler out{};
    VK(vkCreateSampler(device_, &info, nullptr, &out));
    return out;
}

void Vulkan::write_descriptors(const Texture& t) {
    for (auto [set, with] : {std::pair{t.set, t.smooth ? smooth_sampler_ : sampler_},
                             std::pair{t.smooth_set, smooth_sampler_}}) {
        const VkDescriptorImageInfo info{with, t.image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &info;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }
}

TextureId Vulkan::register_texture(Texture t) {
    TextureId id = textures_.size();
    if (!free_ids_.empty()) {
        id = free_ids_.back();
        free_ids_.pop_back();
        t.set = textures_[id].set;
        t.smooth_set = textures_[id].smooth_set;
    } else {
        if (id >= kMaxTextures) throw std::runtime_error("too many textures");
        for (VkDescriptorSet* set : {&t.set, &t.smooth_set}) {
            VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            alloc.descriptorPool = descriptor_pool_;
            alloc.descriptorSetCount = 1;
            alloc.pSetLayouts = &set_layout_;
            VK(vkAllocateDescriptorSets(device_, &alloc, set));
        }
        textures_.emplace_back();
    }
    write_descriptors(t);
    textures_[id] = t;
    return id;
}

void Vulkan::release(TextureId id) {
    vkDeviceWaitIdle(device_);
    Texture& t = textures_.at(id);
    if (t.owned) destroy_image(t.image);
    t.image = {};
    free_ids_.push_back(id);
}

void Vulkan::create_world(const WorldMesh& mesh, const std::string& shader_dir, VkExtent2D size, TextureId& output,
                          TextureId& preview) {
    destroy_world();
    world_ = std::make_unique<World>();
    World& w = *world_;
    w.first_actor_material = mesh.first_actor_material;
    if (few_textures_) w.known.assign(mesh.materials.begin(), mesh.materials.end());
    const std::uint32_t array = few_textures_ ? 1 : kWorldTextures;  // of binding 2
    w.vertices = upload_buffer(mesh.vertices.data(), mesh.vertices.size_bytes(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    w.indices = upload_buffer(mesh.indices.data(), mesh.indices.size_bytes(), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    w.instances = upload_buffer(mesh.instances.data(), mesh.instances.size_bytes(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    w.materials = upload_buffer(mesh.materials.data(), mesh.materials.size_bytes(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    const Instance identity{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
    w.identity = upload_buffer(&identity, sizeof identity, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    w.uniform = create_buffer(sizeof(FrameData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              false);
    // the preview shares everything but the camera
    w.preview_uniform = create_buffer(
        sizeof(FrameData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
    for (Moving& m : w.moving) {
        m.vertices = create_buffer(kMaxActorVertices * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        m.indices = create_buffer(kMaxActorIndices * 4, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    }

    std::vector<VkDescriptorImageInfo> images;
    auto sampler = [&](std::uint32_t flags) {
        w.samplers.push_back(make_sampler(
            (flags & kTextureFilter) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
            (flags & kTextureRepeat) ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            (flags & kTextureMipmaps) ? VK_LOD_CLAMP_NONE : 0.0f));
        return w.samplers.back();
    };
    for (const auto& [id, flags] : mesh.textures)
        images.push_back({sampler(flags), textures_.at(id).image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
    if (few_textures_) w.images = images;
    images.resize(kWorldTextures, {sampler_, textures_[Renderer::kWhite].image.view,
                                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});

    const VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding bindings[]{
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, both, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, array, both, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo set_layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    set_layout.bindingCount = 5;
    set_layout.pBindings = bindings;
    VK(vkCreateDescriptorSetLayout(device_, &set_layout, nullptr, &w.set_layout));
    const VkDescriptorPoolSize sizes[]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2},
                                       {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2},
                                       {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * (array + 2)}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = 2;
    pool.poolSizeCount = 3;
    pool.pPoolSizes = sizes;
    VK(vkCreateDescriptorPool(device_, &pool, nullptr, &w.pool));
    for (auto [set, uniform] : {std::pair{&w.set, w.uniform.buffer}, std::pair{&w.preview_set, w.preview_uniform.buffer}}) {
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = w.pool;
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &w.set_layout;
        VK(vkAllocateDescriptorSets(device_, &alloc, set));
        const VkDescriptorBufferInfo camera{uniform, 0, sizeof(FrameData)};
        const VkDescriptorBufferInfo storage{w.materials.buffer, 0, VK_WHOLE_SIZE};
        VkWriteDescriptorSet writes[3]{};
        for (std::uint32_t i = 0; i < 3; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = *set;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = i == 2 ? array : 1;
            writes[i].descriptorType = bindings[i].descriptorType;
        }
        writes[0].pBufferInfo = &camera;
        writes[1].pBufferInfo = &storage;
        writes[2].pImageInfo = images.data();
        vkUpdateDescriptorSets(device_, 3, writes, 0, nullptr);
    }

    const VkPushConstantRange push{both, 0, 4};
    if (few_textures_) {
        const VkDescriptorSetLayoutBinding two[]{
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, both, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, both, nullptr}};
        VkDescriptorSetLayoutCreateInfo pair{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        pair.bindingCount = 2;
        pair.pBindings = two;
        VK(vkCreateDescriptorSetLayout(device_, &pair, nullptr, &w.pair_layout));
        constexpr std::uint32_t kPairs = 4096;
        const VkDescriptorPoolSize room{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * kPairs};
        VkDescriptorPoolCreateInfo pairs{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pairs.maxSets = kPairs;
        pairs.poolSizeCount = 1;
        pairs.pPoolSizes = &room;
        VK(vkCreateDescriptorPool(device_, &pairs, nullptr, &w.pair_pool));
    }

    const VkDescriptorSetLayout sets[]{w.set_layout, w.pair_layout};
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount = few_textures_ ? 2 : 1;
    layout.pSetLayouts = sets;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    VK(vkCreatePipelineLayout(device_, &layout, nullptr, &w.layout));

    const VkVertexInputBindingDescription streams[]{{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX},
                                                    {1, sizeof(Instance), VK_VERTEX_INPUT_RATE_INSTANCE}};
    const VkVertexInputAttributeDescription attributes[]{
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
        {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
        {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
        {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32}};
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount = 2;
    input.pVertexBindingDescriptions = streams;
    input.vertexAttributeDescriptionCount = 6;
    input.pVertexAttributeDescriptions = attributes;
    for (int blend = 0; blend < 2; ++blend)
        for (int cull = 0; cull < 2; ++cull)
            for (int write = 0; write < 2; ++write)
                w.pipelines[blend][cull][write] =
                    pipeline(shader_dir + (few_textures_ ? "world.vert.few.spv" : "world.vert.spv"),
                             shader_dir + (few_textures_ ? "world.frag.few.spv" : "world.frag.spv"), w.layout, solid_pass_,
                             &input, blend, cull, write);

    // the finished images are sampled by the 2D pass like any other texture
    create_targets(size);
    Texture out;
    out.owned = false;
    out.image = w.color;
    w.output = output = register_texture(out);
    out.image = w.preview_color;
    w.preview_id = preview = register_texture(out);
}

void Vulkan::create_targets(VkExtent2D size) {
    World& w = *world_;
    w.size = size;
    w.color = create_image(size, kColorFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                           VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    w.color_copy = create_image(size, kColorFormat, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT);
    w.depth = create_image(size, kDepthFormat,
                           VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                           VK_IMAGE_ASPECT_DEPTH_BIT);
    w.depth_copy = create_image(size, kDepthFormat,
                                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                VK_IMAGE_ASPECT_DEPTH_BIT);
    w.preview_color = create_image(kPreviewSize, kColorFormat,
                                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT);
    w.preview_depth = create_image(kPreviewSize, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                                   VK_IMAGE_ASPECT_DEPTH_BIT);
    w.framebuffer = framebuffer(solid_pass_, w.color.view, w.depth.view, size);
    w.labels = framebuffer(labels_pass_, w.color.view, VK_NULL_HANDLE, size);
    w.preview = framebuffer(preview_pass_, w.preview_color.view, w.preview_depth.view, kPreviewSize);

    // the first pass has these bound before anything has been copied into them
    const VkCommandBuffer cmd = begin_commands();
    transition(cmd, w.color_copy.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    transition(cmd, w.depth_copy.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_IMAGE_ASPECT_DEPTH_BIT);
    transition(cmd, w.preview_color.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    end_commands(cmd);

    const VkDescriptorImageInfo images[]{
        {sampler_, w.color_copy.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {sampler_, w.depth_copy.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    for (VkDescriptorSet set : {w.set, w.preview_set}) {
        VkWriteDescriptorSet writes[2]{};
        for (std::uint32_t i = 0; i < 2; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = set;
            writes[i].dstBinding = 3 + i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[i].pImageInfo = &images[i];
        }
        vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
    }
}

void Vulkan::destroy_targets() {
    World& w = *world_;
    for (VkFramebuffer f : {w.framebuffer, w.labels, w.preview}) vkDestroyFramebuffer(device_, f, nullptr);
    for (Image* i : {&w.color, &w.depth, &w.color_copy, &w.depth_copy, &w.preview_color, &w.preview_depth})
        destroy_image(*i);
}

void Vulkan::resize_world(VkExtent2D size) {
    if (!world_) return;
    vkDeviceWaitIdle(device_);
    destroy_targets();
    create_targets(size);
    Texture& output = textures_[world_->output];
    output.image = world_->color;
    write_descriptors(output);
    Texture& preview = textures_[world_->preview_id];
    preview.image = world_->preview_color;
    write_descriptors(preview);
}

void Vulkan::destroy_world() {
    if (!world_) return;
    vkDeviceWaitIdle(device_);
    World& w = *world_;
    destroy_targets();
    for (Buffer* b : {&w.vertices, &w.indices, &w.instances, &w.materials, &w.identity, &w.uniform,
                      &w.preview_uniform})
        destroy_buffer(*b);
    for (Moving& m : w.moving) destroy_buffer(m.vertices), destroy_buffer(m.indices);
    for (VkSampler s : w.samplers) vkDestroySampler(device_, s, nullptr);
    for (auto& blend : w.pipelines)
        for (auto& cull : blend)
            for (VkPipeline p : cull) vkDestroyPipeline(device_, p, nullptr);
    vkDestroyPipelineLayout(device_, w.layout, nullptr);
    vkDestroyDescriptorPool(device_, w.pool, nullptr);
    vkDestroyDescriptorSetLayout(device_, w.set_layout, nullptr);
    vkDestroyDescriptorPool(device_, w.pair_pool, nullptr);  // null unless few textures
    vkDestroyDescriptorSetLayout(device_, w.pair_layout, nullptr);
    for (TextureId id : {w.preview_id, w.output}) {
        textures_[id].image = {};  // destroyed above
        free_ids_.push_back(id);
    }
    world_.reset();
}

VkDescriptorSet Vulkan::pair_set(const Material& material) {
    World& w = *world_;
    const std::pair<int, int> key{material.tex[0], material.tex[3]};
    if (const auto found = w.pairs.find(key); found != w.pairs.end()) return found->second;
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool = w.pair_pool;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &w.pair_layout;
    VkDescriptorSet set{};
    VK(vkAllocateDescriptorSets(device_, &alloc, &set));
    const VkDescriptorImageInfo white{sampler_, textures_[Renderer::kWhite].image.view,
                                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo images[2];
    VkWriteDescriptorSet writes[2]{};
    for (std::uint32_t i = 0; i < 2; ++i) {
        const int at = i ? key.second : key.first;
        images[i] = at >= 0 && std::size_t(at) < w.images.size() ? w.images[std::size_t(at)] : white;
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
    return w.pairs.emplace(key, set).first->second;
}

void Vulkan::record_world(VkCommandBuffer cmd, const Scene& scene, std::span<const Quad> quads) {
    World& w = *world_;
    barrier(cmd);
    vkCmdUpdateBuffer(cmd, w.uniform.buffer, 0, sizeof(FrameData), scene.frame);
    if (scene.preview) vkCmdUpdateBuffer(cmd, w.preview_uniform.buffer, 0, sizeof(FrameData), scene.preview);

    // this frame's copy of the characters
    w.turn = (w.turn + 1) % kFrames;
    const Moving& moving = w.moving[w.turn];
    if (!scene.actor_vertices.empty()) {
        std::memcpy(moving.vertices.mapped, scene.actor_vertices.data(), scene.actor_vertices.size_bytes());
        std::memcpy(moving.indices.mapped, scene.actor_indices.data(), scene.actor_indices.size_bytes());
    }
    if (!scene.actor_materials.empty())
        vkCmdUpdateBuffer(cmd, w.materials.buffer, w.first_actor_material * sizeof(Material),
                          scene.actor_materials.size_bytes(), scene.actor_materials.data());
    if (few_textures_ && w.known.size() >= w.first_actor_material + scene.actor_materials.size())
        std::copy(scene.actor_materials.begin(), scene.actor_materials.end(),
                  w.known.begin() + w.first_actor_material);

    constexpr auto kColor = VK_IMAGE_ASPECT_COLOR_BIT, kDepth = VK_IMAGE_ASPECT_DEPTH_BIT;
    transition(cmd, w.color.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    transition(cmd, w.depth.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, kDepth);

    auto draws = [&](std::span<const Draw> list, bool blend, bool actors) {
        if (list.empty()) return;
        const VkBuffer buffers[]{actors ? moving.vertices.buffer : w.vertices.buffer,
                                 actors ? w.identity.buffer : w.instances.buffer};
        const VkDeviceSize offsets[]{0, 0};
        vkCmdBindVertexBuffers(cmd, 0, 2, buffers, offsets);
        vkCmdBindIndexBuffer(cmd, actors ? moving.indices.buffer : w.indices.buffer, 0, VK_INDEX_TYPE_UINT32);
        VkPipeline bound{};
        VkDescriptorSet pair{};
        for (const Draw& d : list) {
            if (few_textures_) {
                if (const VkDescriptorSet next = pair_set(w.known.at(d.material)); next != pair)
                    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, w.layout, 1, 1, &(pair = next), 0,
                                            nullptr);
            }
            const VkPipeline next = w.pipelines[blend][d.cull_back][d.depth_write];
            if (next != bound) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, bound = next);
            vkCmdPushConstants(cmd, w.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4,
                               &d.material);
            vkCmdDrawIndexed(cmd, d.index_count, d.instance_count, d.first_index, d.vertex_offset, d.first_instance);
        }
    };
    auto bind = [&](VkDescriptorSet set) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, w.layout, 0, 1, &set, 0, nullptr);
    };

    // encoded as sRGB, as the shaders write
    float sky[4]{0, 0, 0, 1};
    for (int c = 0; c < 3; ++c) sky[c] = 1.055f * std::pow(scene.frame->fog[c], 1 / 2.4f) - 0.055f;
    begin_pass(cmd, solid_pass_, w.framebuffer, w.size, sky);
    bind(w.set);
    draws(scene.solid, false, false);
    draws(scene.actor_solid, false, true);
    vkCmdEndRenderPass(cmd);

    // watter reads what is behind it
    auto copy = [&](VkImage from, VkImage to, VkImageAspectFlags aspect, VkImageLayout attachment) {
        transition(cmd, from, attachment, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, aspect);
        transition(cmd, to, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, aspect);
        VkImageCopy region{};
        region.srcSubresource = region.dstSubresource = {aspect, 0, 0, 1};
        region.extent = {w.size.width, w.size.height, 1};
        vkCmdCopyImage(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                       &region);
        transition(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, attachment, aspect);
        transition(cmd, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, aspect);
    };
    if (scene.refracts) {
        copy(w.color.image, w.color_copy.image, kColor, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        copy(w.depth.image, w.depth_copy.image, kDepth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    }

    begin_pass(cmd, late_pass_, w.framebuffer, w.size, nullptr);
    bind(w.set);
    draws(scene.late, true, false);
    draws(scene.actor_late, true, true);
    vkCmdEndRenderPass(cmd);

    if (std::any_of(quads.begin(), quads.end(), [](const Quad& q) { return q.world; })) {
        begin_pass(cmd, labels_pass_, w.labels, w.size, nullptr);
        draw_quads(cmd, quads, true, w.size);
        vkCmdEndRenderPass(cmd);
    }
    transition(cmd, w.color.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    if (scene.preview) {
        const float clear[4]{};
        transition(cmd, w.preview_color.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        transition(cmd, w.preview_depth.image, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, kDepth);
        begin_pass(cmd, preview_pass_, w.preview, kPreviewSize, clear);
        bind(w.preview_set);
        draws(scene.preview_draws, false, true);
        vkCmdEndRenderPass(cmd);
        transition(cmd, w.preview_color.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
}

void Vulkan::draw(const Scene* scene, Color clear, std::span<const Quad> quads, const char* capture_path) {
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(window_, &width, &height);
    if (!swapchain_ || std::uint32_t(width) != extent_.width || std::uint32_t(height) != extent_.height) {
        vkDeviceWaitIdle(device_);
        destroy_swapchain();
        create_swapchain();
        if (!swapchain_) { SDL_Delay(20); return; }
    }

    Frame& frame = frames_[frame_];
    VK(vkWaitForFences(device_, 1, &frame.fence, VK_TRUE, UINT64_MAX));
    std::uint32_t index = 0;
    const VkResult acquired = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, frame.acquired,
                                                    VK_NULL_HANDLE, &index);
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR || acquired == VK_ERROR_SURFACE_LOST_KHR) {
        vkDeviceWaitIdle(device_);
        destroy_swapchain();
        if (acquired == VK_ERROR_SURFACE_LOST_KHR) new_surface();
        return;
    }
    check(acquired, "vkAcquireNextImageKHR");
    VK(vkResetFences(device_, 1, &frame.fence));

    const VkCommandBuffer cmd = frame.cmd;
    VK(vkResetCommandBuffer(cmd, 0));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK(vkBeginCommandBuffer(cmd, &begin));
    transition(cmd, images_[index], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    if (world_ && scene) record_world(cmd, *scene, quads);

    const float colour[4]{clear.r, clear.g, clear.b, clear.a};
    begin_pass(cmd, window_pass_, targets_[index], extent_, colour);
    draw_quads(cmd, quads, false, extent_);
    vkCmdEndRenderPass(cmd);

    Buffer readback;
    const bool capture = capture_path && can_capture_;
    if (capture) {
        readback = create_buffer(VkDeviceSize(extent_.width) * extent_.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        transition(cmd, images_[index], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {extent_.width, extent_.height, 1};
        vkCmdCopyImageToBuffer(cmd, images_[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &copy);
        transition(cmd, images_[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    } else {
        transition(cmd, images_[index], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    }
    VK(vkEndCommandBuffer(cmd));

    const VkPipelineStageFlags stage = kAll;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = submit.signalSemaphoreCount = submit.commandBufferCount = 1;
    submit.pWaitSemaphores = &frame.acquired;
    submit.pWaitDstStageMask = &stage;
    submit.pCommandBuffers = &cmd;
    submit.pSignalSemaphores = &rendered_[index];
    VK(vkQueueSubmit(queue_, 1, &submit, frame.fence));

    if (capture) {
        VK(vkWaitForFences(device_, 1, &frame.fence, VK_TRUE, UINT64_MAX));
        SDL_Surface* shot = SDL_CreateSurfaceFrom(int(extent_.width), int(extent_.height), SDL_PIXELFORMAT_BGRX32,
                                                  readback.mapped, int(extent_.width) * 4);
        const bool saved = shot && SDL_SavePNG(shot, capture_path);
        SDL_DestroySurface(shot);
        destroy_buffer(readback);
        if (!saved) throw std::runtime_error(std::string("cannot save ") + capture_path);
    }

    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &rendered_[index];
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &index;
    const VkResult presented = vkQueuePresentKHR(queue_, &present);
    if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_ERROR_SURFACE_LOST_KHR) {
        vkDeviceWaitIdle(device_);
        destroy_swapchain();
        if (presented == VK_ERROR_SURFACE_LOST_KHR) new_surface();
    } else {
        check(presented, "vkQueuePresentKHR");
    }
    frame_ = (frame_ + 1) % kFrames;
}

void Vulkan::draw_quads(VkCommandBuffer cmd, std::span<const Quad> quads, bool world, VkExtent2D target) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, world ? label_pipeline_ : pipeline_);
    for (const Quad& q : quads) {
        Push push;
        Clip clip;
        if (!place_quad(q, world, world_ != nullptr, extent_, target, push, clip)) continue;
        const VkRect2D scissor{{clip.x, clip.y}, {std::uint32_t(clip.w), std::uint32_t(clip.h)}};
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1,
                                q.smooth ? &textures_.at(q.texture).smooth_set : &textures_.at(q.texture).set,
                                0, nullptr);
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push),
                           &push);
        vkCmdDraw(cmd, 4, 1, 0, 0);
    }
}

}  // namespace

std::unique_ptr<Gpu> make_vulkan(SDL_Window* window, const std::string& shader_dir, bool allow_cpu) {
    return std::make_unique<Vulkan>(window, shader_dir, allow_cpu);
}

}  // namespace chicago
