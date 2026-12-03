#pragma once
#define VK_NO_PROTOTYPES
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include <Volk/volk.h>
#include <vma/vk_mem_alloc.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <glm/glm.hpp>
#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

class VulkanContext {
protected:
    void destroy_context();
    static constexpr uint32_t maxFramesInFlight = 2;
#ifndef NDEBUG
    static constexpr bool enableValidationLayers = true;
#else
    static constexpr bool enableValidationLayers = false;
#endif
    const std::array<const char*, 1> validationLayers{
        "VK_LAYER_KHRONOS_validation",
    };
    // frameIndex 是 CPU 侧的“第几套帧资源”，用于双缓冲地复用 command buffer / fence / uniform 数据。
    // imageIndex 是 swapchain 当前借出来的屏幕图像下标，两者不是同一个概念。
    uint32_t frameIndex = 0;
    uint32_t imageIndex = 0;
    bool updateSwapchain = false;
    // Vulkan 的全局生命周期对象：Instance -> PhysicalDevice -> Device -> Queue。
    // 笔记里说的“进入 Vulkan 世界、选择 GPU、创建逻辑设备”基本都落在这组对象上。
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debugMessenger = VK_NULL_HANDLE;
    std::atomic_uint validationErrors{};
    bool validationLayersEnabled = false;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    SDL_Window* window = nullptr;
    glm::ivec2 windowSize{1280, 720};
    // 窗口显示链：surface 连接 SDL 窗口，swapchain 提供可 present 的图像。
    // 应用只为 swapchain image 创建 view，不拥有 image 本体。
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat swapchainFormat = VK_FORMAT_B8G8R8A8_SRGB;
    VkExtent2D swapchainExtent{};
    std::vector<VkImage> swapchainImages;
    std::vector<VkImageView> swapchainImageViews;
    // 每帧录制一次 command buffer；同步对象负责把 acquire、draw、present 串起来。
    VkCommandPool commandPool = VK_NULL_HANDLE;
    std::array<VkCommandBuffer, maxFramesInFlight> commandBuffers{};
    std::array<VkFence, maxFramesInFlight> fences{};
    std::array<VkSemaphore, maxFramesInFlight> imageAcquiredSemaphores{};
    std::vector<VkSemaphore> renderCompleteSemaphores;
    VmaAllocator allocator = VK_NULL_HANDLE;
    enum class UiCaptureState {
        Default,
        Viewfinder,
        FilmEmpty,
        FilmOpen,
        FilmCollapsed,
        RailPopover,
        Gizmo,
        Bones,
        AbSplit,
        ModalClip,
        ModalError,
        InlineError,
        FocusNav,
    };
    struct CliOptions {
        std::filesystem::path probePath;
        bool clipExport=false;
        bool validateV35=false;
        bool validateAA=false;
        bool benchmark=false,validateSplats=false,benchmarkMotion=false;
        int gpuIndex = 0;
        std::filesystem::path shotPath;
        std::filesystem::path exportPath;
        std::filesystem::path captureUiPath;
        int windowWidth = 0;
        int windowHeight = 0;
        float dpiScaleOverride = 0.0f;
        int uiTab = -1;
        UiCaptureState uiState = UiCaptureState::Default;
        int uiFrames = 8;
        bool reducedMotion = false;
    };
    CliOptions cliOptions{};
    std::string gpuName;
    
    static void chk(VkResult result);
    static void chk(bool ok);
    void chkSwapchain(VkResult result);
    bool validation_layers_available();
    static VKAPI_ATTR VkBool32 VKAPI_CALL debug_callback(
        VkDebugUtilsMessageSeverityFlagBitsEXT severity,
        VkDebugUtilsMessageTypeFlagsEXT,
        const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
        void*
    );
    VkDebugUtilsMessengerCreateInfoEXT debug_messenger_create_info();
    VkExtent2D current_window_extent();
    void init_platform();
    void create_instance();
    void create_debug_messenger();
    void pick_physical_device();
    void find_queue_family();
    void create_logical_device();
    void create_allocator();
    void create_window_and_surface();
    void create_swapchain_image_views();
    void create_swapchain(VkSwapchainKHR previous=VK_NULL_HANDLE);
    void create_sync_objects_for_swapchain_images();
    void create_sync_objects();
    void create_command_buffers();
    void immediate_submit(const std::function<void(VkCommandBuffer)>& record);
};
