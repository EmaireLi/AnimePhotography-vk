#define VOLK_IMPLEMENTATION
#define VMA_IMPLEMENTATION
#include "app/vulkan_context.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
void VulkanContext::chk(VkResult result) {
    if (result != VK_SUCCESS) {
        std::cerr << "Vulkan call failed: " << result << "\n";
        throw std::runtime_error("Vulkan result "+std::to_string(result));
    }
}

void VulkanContext::chk(bool ok) {
    if (!ok) {
        std::cerr << "Call failed\n";
        std::exit(-1);
    }
}

void VulkanContext::chkSwapchain(VkResult result) {
    // swapchain 和窗口尺寸强相关。窗口变化时 Vulkan 会返回 out-of-date / suboptimal，
    // 这里先打标记，真正重建放到主循环里统一处理。
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        updateSwapchain = true;
        return;
    }
    if (result < VK_SUCCESS) {
        std::cerr << "Swapchain call failed: " << result << "\n";
        throw std::runtime_error("Vulkan result "+std::to_string(result));
    }
}

bool VulkanContext::validation_layers_available() {
    // Vulkan 常见的“两次枚举”：第一次问数量，第二次按数量拿数组。
    uint32_t layerCount = 0;
    chk(vkEnumerateInstanceLayerProperties(&layerCount, nullptr));

    std::vector<VkLayerProperties> availableLayers(layerCount);
    chk(vkEnumerateInstanceLayerProperties(
        &layerCount,
        availableLayers.data()
    ));

    for (const char* layerName : validationLayers) {
        bool found = false;
        for (const auto& layer : availableLayers) {
            if (std::strcmp(layer.layerName, layerName) == 0) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }

    return true;
}

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanContext::debug_callback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
    void* user
) {
    if(severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
        ++static_cast<VulkanContext*>(user)->validationErrors;
    // validation layer 的消息从这里进入程序。学习阶段只打印 warning/error 就够用了。
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        std::cerr << "[validation] " << callbackData->pMessage << "\n";
    }
    return VK_FALSE;
}

VkDebugUtilsMessengerCreateInfoEXT VulkanContext::debug_messenger_create_info() {
    VkDebugUtilsMessengerCreateInfoEXT ci{};
    ci.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    ci.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    ci.messageType =
        VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    ci.pUserData=this;
    ci.pfnUserCallback = debug_callback;
    return ci;
}

VkExtent2D VulkanContext::current_window_extent() {
    // 最小 clamp 到 1，避免窗口还没完全恢复时创建 0 尺寸 swapchain。
    chk(SDL_GetWindowSize(window, &windowSize.x, &windowSize.y));
    windowSize.x = std::max(windowSize.x, 1);
    windowSize.y = std::max(windowSize.y, 1);
    int pixelW = windowSize.x;
    int pixelH = windowSize.y;
    chk(SDL_GetWindowSizeInPixels(window, &pixelW, &pixelH));
    return {
        static_cast<uint32_t>(std::max(pixelW, 1)),
        static_cast<uint32_t>(std::max(pixelH, 1)),
    };
}

void VulkanContext::init_platform() {
    // Vulkan 本身不负责窗口和函数加载；SDL 管窗口，Volk 管 Vulkan 函数指针。
    if (!std::filesystem::is_directory("assets")) {
        std::cerr << "Could not locate assets folder\n";
        std::exit(-1);
    }

    chk(SDL_Init(SDL_INIT_VIDEO));
    chk(SDL_Vulkan_LoadLibrary(nullptr));
    chk(volkInitialize());

}

void VulkanContext::create_instance() {
    // Instance 是应用进入 Vulkan loader 的入口。这里还要把 SDL 需要的窗口系统扩展开进去。
    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Anime Photography Studio";
    appInfo.apiVersion = VK_API_VERSION_1_3;

    uint32_t extensionCount = 0;
    const char* const* sdlExtensions =
        SDL_Vulkan_GetInstanceExtensions(&extensionCount);
    std::vector<const char*> extensions(
        sdlExtensions,
        sdlExtensions + extensionCount
    );

    if constexpr (enableValidationLayers) {
        // validation layer 是调试辅助，不是运行必需品；没有安装时继续跑 demo。
        validationLayersEnabled = validation_layers_available();
        if (validationLayersEnabled) {
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        } else {
            std::cerr
                << "Validation layer not available; continuing without it\n";
        }
    }

    VkDebugUtilsMessengerCreateInfoEXT debugCI =
        debug_messenger_create_info();

    VkValidationFeatureEnableEXT syncFeature=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    VkValidationFeaturesEXT validationFeatures{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
    const char* syncSetting=SDL_getenv("VK_LAYER_VALIDATE_SYNC");
    const bool validateSync=validationLayersEnabled && syncSetting && std::strcmp(syncSetting,"1")==0;
    if(validateSync){
        extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        validationFeatures.pNext=&debugCI;
        validationFeatures.enabledValidationFeatureCount=1;
        validationFeatures.pEnabledValidationFeatures=&syncFeature;
        std::cout<<"Synchronization validation enabled\n";
    }
    // pNext 里提前挂 debug messenger 配置，可以捕捉 instance 创建/销毁阶段的消息。
    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &appInfo;
    ci.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    ci.ppEnabledExtensionNames = extensions.data();
    if (validationLayersEnabled) {
        ci.enabledLayerCount = static_cast<uint32_t>(validationLayers.size());
        ci.ppEnabledLayerNames = validationLayers.data();
        ci.pNext = validateSync ? static_cast<const void*>(&validationFeatures) : &debugCI;
    }

    chk(vkCreateInstance(&ci, nullptr, &instance));
    volkLoadInstance(instance);
}

void VulkanContext::create_debug_messenger() {
    // 真正创建长期存在的 debug messenger，后续 validation 消息会走 debug_callback。
    if (!validationLayersEnabled) {
        return;
    }

    VkDebugUtilsMessengerCreateInfoEXT ci = debug_messenger_create_info();
    chk(vkCreateDebugUtilsMessengerEXT(
        instance,
        &ci,
        nullptr,
        &debugMessenger
    ));
}

void VulkanContext::pick_physical_device() {
    // 默认选第 0 块 GPU；命令行可以传设备下标，方便多显卡机器做对比。
    uint32_t deviceCount = 0;
    chk(vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr));
    assert(deviceCount > 0);

    std::vector<VkPhysicalDevice> devices(deviceCount);
    chk(vkEnumeratePhysicalDevices(instance, &deviceCount, devices.data()));

    uint32_t selected = static_cast<uint32_t>(std::max(cliOptions.gpuIndex, 0));
    assert(selected < deviceCount);

    physicalDevice = devices[selected];

    VkPhysicalDeviceProperties2 props{};
    props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    vkGetPhysicalDeviceProperties2(physicalDevice, &props);

    gpuName = props.properties.deviceName;
    std::cout << "Selected GPU: " << props.properties.deviceName << "\n";
}

void VulkanContext::find_queue_family() {
    // 这个 demo 需要同一个 queue family 同时支持图形命令和窗口 present。
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &count, nullptr);

    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(
        physicalDevice,
        &count,
        families.data()
    );

    for (uint32_t i = 0; i < count; ++i) {
        if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) &&
            SDL_Vulkan_GetPresentationSupport(instance, physicalDevice, i)) {
            queueFamily = i;
            return;
        }
    }

    std::cerr << "Could not find graphics + present queue family\n";
    std::exit(-1);
}

void VulkanContext::create_logical_device() {
    // Logical device 是之后创建 buffer/image/pipeline 的父对象；feature 要在这里一次性声明。
    float priority = 1.0f;

    VkDeviceQueueCreateInfo queueCI{};
    queueCI.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueCI.queueFamilyIndex = queueFamily;
    queueCI.queueCount = 1;
    queueCI.pQueuePriorities = &priority;

    VkPhysicalDeviceVulkan11Features vk11{};
    vk11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    vk11.shaderDrawParameters = VK_TRUE;

    VkPhysicalDeviceVulkan12Features vk12{};
    vk12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    vk12.pNext = &vk11;
    // descriptor indexing 支持 shader 里 textures[NonUniformResourceIndex(...)] 这种动态纹理数组。
    vk12.descriptorIndexing = VK_TRUE;
    vk12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
    vk12.descriptorBindingVariableDescriptorCount = VK_TRUE;
    vk12.runtimeDescriptorArray = VK_TRUE;
    vk12.bufferDeviceAddress = VK_TRUE;

    VkPhysicalDeviceVulkan13Features vk13{};
    vk13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    vk13.pNext = &vk12;
    // synchronization2 和 dynamic rendering 让代码少写旧式 render pass / subpass 那套模板代码。
    vk13.synchronization2 = VK_TRUE;
    vk13.dynamicRendering = VK_TRUE;

    VkPhysicalDeviceFeatures vk10{};
    vk10.samplerAnisotropy = VK_TRUE;

    const char* extensions[] = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
    };

    VkDeviceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    ci.pNext = &vk13;
    ci.queueCreateInfoCount = 1;
    ci.pQueueCreateInfos = &queueCI;
    ci.enabledExtensionCount = 1;
    ci.ppEnabledExtensionNames = extensions;
    ci.pEnabledFeatures = &vk10;

    chk(vkCreateDevice(physicalDevice, &ci, nullptr, &device));
    volkLoadDevice(device);
    vkGetDeviceQueue(device, queueFamily, 0, &queue);
}

void VulkanContext::create_allocator() {
    // VMA 帮我们管理显存分配；开启 buffer device address 后 shader 可以通过地址读 ShaderData。
    VmaVulkanFunctions funcs{};
    funcs.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    funcs.vkGetDeviceProcAddr = vkGetDeviceProcAddr;

    VmaAllocatorCreateInfo ci{};
    ci.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    ci.physicalDevice = physicalDevice;
    ci.device = device;
    ci.pVulkanFunctions = &funcs;
    ci.instance = instance;
    ci.vulkanApiVersion = VK_API_VERSION_1_3;

    chk(vmaCreateAllocator(&ci, &allocator));
}

void VulkanContext::create_window_and_surface() {
    // surface 是 Vulkan 和系统窗口之间的桥，swapchain 必须基于 surface 创建。
    SDL_WindowFlags windowFlags =
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (!cliOptions.exportPath.empty() || cliOptions.clipExport || !cliOptions.captureUiPath.empty()) {
        windowFlags |= SDL_WINDOW_HIDDEN;
    }
    const int initWidth = cliOptions.windowWidth > 0
        ? cliOptions.windowWidth
        : (cliOptions.benchmark ? 1920 : 1280);
    const int initHeight = cliOptions.windowHeight > 0
        ? cliOptions.windowHeight
        : (cliOptions.benchmark ? 1080 : 720);
    window = SDL_CreateWindow(
        "Anime Photography Studio",
        initWidth,
        initHeight,
        windowFlags
    );
    assert(window);
    if(auto icon=SDL_CreateSurface(64,64,SDL_PIXELFORMAT_RGBA32)) {
        for(int y=0;y<64;++y) for(int x=0;x<64;++x) {
            float dx=x-31.5f,dy=y-31.5f,r=std::hypot(dx,dy);
            float angle=std::atan2(dy,dx)+3.141593f;
            bool blade=r>8 && r<24 && std::fmod(angle+r*.034f,1.047198f)>.12f;
            SDL_WriteSurfacePixel(icon,x,y,blade?255:55,blade?uint8_t(150+y):34,blade?201:67,r<31?255:0);
        }
        SDL_SetWindowIcon(window,icon);
        SDL_DestroySurface(icon);
    }

    chk(SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface));
    chk(SDL_GetWindowSize(window, &windowSize.x, &windowSize.y));
}

void VulkanContext::create_swapchain_image_views() {
    // swapchain image 由系统创建，应用不能直接把它当 attachment 用；
    // 创建 image view 后，rendering attachment 才有明确的格式和子资源范围。
    swapchainImageViews.resize(swapchainImages.size());

    for (uint32_t i = 0; i < swapchainImages.size(); ++i) {
        VkImageViewCreateInfo viewCI{};
        viewCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewCI.image = swapchainImages[i];
        viewCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewCI.format = swapchainFormat;
        viewCI.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewCI.subresourceRange.levelCount = 1;
        viewCI.subresourceRange.layerCount = 1;

        chk(vkCreateImageView(device, &viewCI, nullptr, &swapchainImageViews[i]));
    }
}

void VulkanContext::create_swapchain(VkSwapchainKHR previous) {
    // 创建显示链前先询问 surface 能力：格式、尺寸、最少图像数都由窗口系统决定。
    VkSurfaceCapabilitiesKHR caps{};
    chk(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &caps));

    uint32_t formatCount = 0;
    chk(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, nullptr));
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    chk(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, formats.data()));

    VkSurfaceFormatKHR chosenFormat = formats[0];
    for (const auto& format : formats) {
        // 优先选常见的 sRGB 后备缓冲格式，颜色输出更符合显示器预期。
        if (format.format == VK_FORMAT_B8G8R8A8_SRGB &&
            format.colorSpace == VK_COLORSPACE_SRGB_NONLINEAR_KHR) {
            chosenFormat = format;
            break;
        }
    }
    swapchainFormat = chosenFormat.format;

    swapchainExtent = caps.currentExtent;
    if (caps.currentExtent.width == 0xFFFFFFFFu) {
        // 有些平台让应用自己决定 swapchain 尺寸，但仍必须夹在 surface 允许范围内。
        swapchainExtent = current_window_extent();
        swapchainExtent.width = std::clamp(
            swapchainExtent.width,
            caps.minImageExtent.width,
            caps.maxImageExtent.width
        );
        swapchainExtent.height = std::clamp(
            swapchainExtent.height,
            caps.minImageExtent.height,
            caps.maxImageExtent.height
        );
    }

    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0) {
        imageCount = std::min(imageCount, caps.maxImageCount);
    }

    // FIFO present 等价于垂直同步，Vulkan 规范保证它一定可用。
    VkSwapchainCreateInfoKHR ci{};
    ci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    ci.surface = surface;
    ci.minImageCount = imageCount;
    ci.imageFormat = swapchainFormat;
    ci.imageColorSpace = chosenFormat.colorSpace;
    ci.imageExtent = swapchainExtent;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = caps.currentTransform;
    ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = previous;

    chk(vkCreateSwapchainKHR(device, &ci, nullptr, &swapchain));

    uint32_t count = 0;
    chk(vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr));
    swapchainImages.resize(count);
    chk(vkGetSwapchainImagesKHR(device, swapchain, &count, swapchainImages.data()));

    create_swapchain_image_views();
}

void VulkanContext::create_sync_objects_for_swapchain_images() {
    // renderComplete semaphore 按 swapchain image 分配，避免同一张屏幕图像的 present 同步互相覆盖。
    VkSemaphoreCreateInfo semaphoreCI{};
    semaphoreCI.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    renderCompleteSemaphores.resize(swapchainImages.size());
    for (auto& sem : renderCompleteSemaphores) {
        chk(vkCreateSemaphore(device, &semaphoreCI, nullptr, &sem));
    }
}

void VulkanContext::create_sync_objects() {
    // fence 管 CPU 能不能复用这一帧资源；semaphore 管 GPU 队列之间的 acquire/draw/present 顺序。
    VkSemaphoreCreateInfo semaphoreCI{};
    semaphoreCI.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceCI{};
    fenceCI.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    // 初始置为 signaled，这样第一帧不用等一个从未提交过的 fence。
    fenceCI.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (uint32_t i = 0; i < maxFramesInFlight; ++i) {
        chk(vkCreateFence(device, &fenceCI, nullptr, &fences[i]));
        chk(vkCreateSemaphore(
            device,
            &semaphoreCI,
            nullptr,
            &imageAcquiredSemaphores[i]
        ));
    }

    create_sync_objects_for_swapchain_images();
}

void VulkanContext::create_command_buffers() {
    // command pool 绑定 queue family；RESET 标志允许每帧重录 command buffer。
    VkCommandPoolCreateInfo poolCI{};
    poolCI.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolCI.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolCI.queueFamilyIndex = queueFamily;

    chk(vkCreateCommandPool(device, &poolCI, nullptr, &commandPool));

    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = commandPool;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = static_cast<uint32_t>(commandBuffers.size());

    chk(vkAllocateCommandBuffers(device, &allocInfo, commandBuffers.data()));
}

void VulkanContext::immediate_submit(const std::function<void(VkCommandBuffer)>& record) {
    // 用一次性 command buffer 做资源上传/布局转换。执行完等待队列空闲，逻辑最直观。
    VkCommandBuffer cb = VK_NULL_HANDLE;

    VkCommandBufferAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandPool = commandPool;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = 1;
    chk(vkAllocateCommandBuffers(device, &allocInfo, &cb));

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    chk(vkBeginCommandBuffer(cb, &beginInfo));

    record(cb);

    chk(vkEndCommandBuffer(cb));

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &cb;

    chk(vkQueueSubmit(queue, 1, &submitInfo, VK_NULL_HANDLE));
    chk(vkQueueWaitIdle(queue));

    vkFreeCommandBuffers(device, commandPool, 1, &cb);
}


void VulkanContext::destroy_context() {
    for(auto fence:fences) vkDestroyFence(device,fence,nullptr);
    for(auto sem:imageAcquiredSemaphores) vkDestroySemaphore(device,sem,nullptr);
    for(auto sem:renderCompleteSemaphores) vkDestroySemaphore(device,sem,nullptr);
    for(auto view:swapchainImageViews) vkDestroyImageView(device,view,nullptr);
    vkDestroyCommandPool(device,commandPool,nullptr);
    vkDestroySwapchainKHR(device,swapchain,nullptr);
    vkDestroySurfaceKHR(instance,surface,nullptr);
    vmaDestroyAllocator(allocator);
    vkDestroyDevice(device,nullptr);
    if(debugMessenger) vkDestroyDebugUtilsMessengerEXT(instance,debugMessenger,nullptr);
    vkDestroyInstance(instance,nullptr);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
