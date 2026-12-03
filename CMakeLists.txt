cmake_minimum_required(VERSION 3.25)

project(vulkan_learning LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# Pin source-level dependencies so editor and shot-file APIs stay reproducible.
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9b
    GIT_SHALLOW TRUE
)
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
    GIT_SHALLOW TRUE
)
FetchContent_Declare(
    cgltf
    GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
    GIT_TAG 85cd62382dfea638278962690cf515023f33ed00
)
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 2c980bb59875b0d32144a71867fbdebb2f77cd20
)
FetchContent_MakeAvailable(imgui nlohmann_json cgltf stb)

# 项目依赖 Vulkan SDK 里的头文件、库、SDL3、Slang 编译器和运行时 DLL。
if(NOT DEFINED ENV{VULKAN_SDK})
    message(FATAL_ERROR "VULKAN_SDK is not set. Install LunarG Vulkan SDK first.")
endif()

set(VULKAN_SDK "$ENV{VULKAN_SDK}")
set(VULKAN_SDK_INCLUDE "${VULKAN_SDK}/Include")
set(VULKAN_SDK_LIB "${VULKAN_SDK}/Lib")
set(VULKAN_SDK_BIN "${VULKAN_SDK}/Bin")
find_program(SLANGC_EXECUTABLE slangc HINTS "${VULKAN_SDK_BIN}" REQUIRED)

add_executable(AnimePhotographyStudio
    src/main.cpp
    src/app/vulkan_context.cpp
    src/app/studio_assets.cpp
    src/app/splat_validation.cpp
    src/app/splat_pipeline.cpp
    src/app/probe.cpp
    src/app/render_pipeline.cpp
    src/app/clip_export.cpp
    src/app/studio_widgets.cpp
    src/app/studio_ui.cpp

)

add_library(studio_core
    src/studio/gaussian_splat.cpp
    src/studio/camera_motion.cpp
    src/studio/shot_state.cpp
    src/studio/lut_loader.cpp
    src/studio/shot_io.cpp
    src/studio/png_writer.cpp
    src/studio/studio_geometry.cpp
    src/studio/spring_bone.cpp
    src/studio/character_asset.cpp
)

add_library(imgui_backend STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp"
)

target_include_directories(imgui_backend PUBLIC
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends"
    "${VULKAN_SDK_INCLUDE}"
)

target_compile_definitions(imgui_backend PUBLIC
    IMGUI_IMPL_VULKAN_USE_VOLK
    IMGUI_IMPL_VULKAN_VOLK_FILENAME=<Volk/volk.h>
)

target_link_libraries(imgui_backend PRIVATE SDL3)

target_include_directories(studio_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${VULKAN_SDK_INCLUDE}"
)
target_include_directories(studio_core PRIVATE
    "${cgltf_SOURCE_DIR}"
    "${stb_SOURCE_DIR}"
)

target_compile_definitions(studio_core PUBLIC
    GLM_FORCE_RADIANS
    GLM_FORCE_DEPTH_ZERO_TO_ONE
)

target_link_libraries(studio_core PRIVATE nlohmann_json::nlohmann_json)

target_link_libraries(AnimePhotographyStudio PRIVATE studio_core imgui_backend)

# 避免 Windows 头文件里的 min/max 宏污染 std::min/std::max，也减少无关 Win32 头内容。
target_compile_definitions(AnimePhotographyStudio PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_include_directories(AnimePhotographyStudio PRIVATE
    "${stb_SOURCE_DIR}"
    "${VULKAN_SDK_INCLUDE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ktx"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tinyobjloader"
)

target_link_directories(AnimePhotographyStudio PRIVATE
    "${VULKAN_SDK_LIB}"
)

target_link_libraries(AnimePhotographyStudio PRIVATE
    SDL3
    shell32
    slang
)

# Shader outputs explicitly depend on their Slang sources, so editing only a
# shader is enough to trigger recompilation.
set(SHADER_OUTPUTS
    "${CMAKE_CURRENT_BINARY_DIR}/vertex.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/fragment.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/post_vertex.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/post_fragment.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/aa_fragment.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/shadow_vertex.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/prefilter.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/downsample.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/upsample.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/outline_vertex.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/outline_fragment.spv"
    "${CMAKE_CURRENT_BINARY_DIR}/imgui_srgb_fragment.spv"
)
add_custom_command(
    OUTPUT ${SHADER_OUTPUTS}
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/shader.slang"
        -entry vertex_main -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/vertex.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/shader.slang"
        -entry fragment_main -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/fragment.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/post.slang"
        -entry post_vertex -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/post_vertex.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/post.slang"
        -entry post_fragment -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/post_fragment.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/post.slang"
        -entry aa_fragment -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/aa_fragment.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/shadow.slang"
        -entry shadow_vertex -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/shadow_vertex.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/outline.slang"
        -entry outline_vertex -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/outline_vertex.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/outline.slang"
        -entry outline_fragment -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/outline_fragment.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/post.slang" -entry prefilter -target spirv -profile spirv_1_4 -o "${CMAKE_CURRENT_BINARY_DIR}/prefilter.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/post.slang" -entry downsample -target spirv -profile spirv_1_4 -o "${CMAKE_CURRENT_BINARY_DIR}/downsample.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/post.slang" -entry upsample -target spirv -profile spirv_1_4 -o "${CMAKE_CURRENT_BINARY_DIR}/upsample.spv"
    COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/imgui_srgb.slang"
        -entry imgui_srgb_fragment -target spirv -profile spirv_1_4
        -o "${CMAKE_CURRENT_BINARY_DIR}/imgui_srgb_fragment.spv"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/shader.slang"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/post.slang"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/shadow.slang"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/outline.slang"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/shader_data.slang"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/probe_basis.slang"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/imgui_srgb.slang"
    VERBATIM
)
foreach(entry probeConvert probeProject probeReduce probeFilter probeSplat project histogram prefix scatter splatVertex splatColor splatCore splatAccum accumVertex msaa_resolve shadow_cutout mergeDepth gtao aoBlur aoComposite hairDepth browOverlay coreVertex catcher catcherVertex)
    if(entry MATCHES "^probe(Convert|Project|Reduce|Filter)$")
        set(source probe)
    elseif(entry MATCHES "^(project|histogram|prefix|scatter)$")
        set(source splat_project)
    elseif(entry STREQUAL "shadow_cutout")
        set(source shadow)
    elseif(entry MATCHES "^(msaa_resolve|mergeDepth|gtao|aoBlur|aoComposite)$")
        set(source post)
    elseif(entry MATCHES "^(catcher|hairDepth|browOverlay)")
        set(source shader)
    else()
        set(source splat_render)
    endif()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/${entry}.spv")
    add_custom_command(OUTPUT "${output}" COMMAND "${SLANGC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/${source}.slang"
        -entry ${entry} -target spirv -profile spirv_1_4 -o "${output}"
        DEPENDS assets/${source}.slang assets/splat_common.slang assets/shader_data.slang assets/probe_basis.slang VERBATIM)
    list(APPEND SHADER_OUTPUTS "${output}")
endforeach()
add_custom_target(compile_shaders ALL DEPENDS ${SHADER_OUTPUTS})
add_dependencies(AnimePhotographyStudio compile_shaders)

# 每次构建都暂存资源。这样用户只需把 VRM 放进 assets/character 后再次 build，
# 即使主程序无需重新链接，新的角色文件也会进入可执行文件目录。
add_custom_target(stage_runtime_assets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:AnimePhotographyStudio>/assets"
    DEPENDS AnimePhotographyStudio
    VERBATIM
)

# 构建后把运行所需 DLL 复制到可执行文件目录。
add_custom_command(TARGET AnimePhotographyStudio POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${VULKAN_SDK_BIN}/SDL3.dll"
        "$<TARGET_FILE_DIR:AnimePhotographyStudio>/SDL3.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${VULKAN_SDK_BIN}/slang.dll"
        "$<TARGET_FILE_DIR:AnimePhotographyStudio>/slang.dll"
)

if(MSVC)
    # /utf-8 让中文注释在 Windows/MSVC 下按 UTF-8 解析，避免本机代码页差异导致告警。
    target_compile_options(AnimePhotographyStudio PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(studio_core PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(AnimePhotographyStudio PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(studio_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(studio_core_tests
        tests/shot_state_tests.cpp
    )
    target_link_libraries(studio_core_tests PRIVATE studio_core)

    add_executable(character_asset_probe
        tests/character_asset_probe.cpp
    )
    target_link_libraries(character_asset_probe PRIVATE studio_core)

    if(MSVC)
        target_compile_options(studio_core_tests PRIVATE /W4 /permissive- /utf-8)
        target_compile_options(character_asset_probe PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(studio_core_tests PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(character_asset_probe PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    add_executable(gaussian_splat_tests tests/gaussian_splat_tests.cpp)
    target_link_libraries(gaussian_splat_tests PRIVATE studio_core)
    add_test(NAME gaussian_splat_tests COMMAND gaussian_splat_tests)
    set_tests_properties(gaussian_splat_tests PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME thin_splat_gpu COMMAND AnimePhotographyStudio --validate-splats)
    set_tests_properties(thin_splat_gpu PROPERTIES WORKING_DIRECTORY "$<TARGET_FILE_DIR:AnimePhotographyStudio>" ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" RESOURCE_LOCK studio_gpu)
    add_test(NAME studio_core_tests COMMAND studio_core_tests)

    add_executable(ui_tokens_and_layout_tests
        tests/ui_tokens_and_layout_tests.cpp
    )
    target_include_directories(ui_tokens_and_layout_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${VULKAN_SDK_INCLUDE}"
    )
    target_link_directories(ui_tokens_and_layout_tests PRIVATE
        "${VULKAN_SDK_LIB}"
    )
    target_link_libraries(ui_tokens_and_layout_tests PRIVATE imgui_backend SDL3)
    target_compile_definitions(ui_tokens_and_layout_tests PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    if(MSVC)
        target_compile_options(ui_tokens_and_layout_tests PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(ui_tokens_and_layout_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME ui_tokens_and_layout_tests COMMAND ui_tokens_and_layout_tests)

    add_test(NAME ui_capture_smoke_1280x800
        COMMAND AnimePhotographyStudio
            --capture-ui "${CMAKE_CURRENT_BINARY_DIR}/v35-verification/ui_smoke_1280x800.png"
            --window-size 1280x800 --dpi-scale 1.0 --ui-tab 0 --ui-state default --ui-frames 8
    )
    set_tests_properties(ui_capture_smoke_1280x800 PROPERTIES
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:AnimePhotographyStudio>"
        ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        RESOURCE_LOCK studio_gpu
    )

    add_test(NAME ui_capture_smoke_1280x720_150dpi
        COMMAND AnimePhotographyStudio
            --capture-ui "${CMAKE_CURRENT_BINARY_DIR}/v35-verification/ui_smoke_1280x720_150dpi.png"
            --window-size 1280x720 --dpi-scale 1.5 --ui-tab 4 --ui-state ab-split --ui-frames 8
    )
    set_tests_properties(ui_capture_smoke_1280x720_150dpi PROPERTIES
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:AnimePhotographyStudio>"
        ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        RESOURCE_LOCK studio_gpu
    )

    add_test(NAME ui_capture_smoke_utf8_tab
        COMMAND AnimePhotographyStudio
            --capture-ui "${CMAKE_CURRENT_BINARY_DIR}/v35-verification/ui_smoke_utf8_tab.png"
            --window-size 1280x720 --dpi-scale 1.0 --ui-tab 导出 --ui-state default --ui-frames 4
    )
    set_tests_properties(ui_capture_smoke_utf8_tab PROPERTIES
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:AnimePhotographyStudio>"
        ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1"
        RESOURCE_LOCK studio_gpu
    )
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/character/AvatarSample_1.vrm")
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        foreach(model AvatarSample_v1 AvatarStress_v1)
            set(flags "")
            if(model STREQUAL "AvatarStress_v1")
                set(flags "--stress")
            endif()
            add_test(NAME generate_${model} COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/convert_sample_vrm1.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/character/AvatarSample_1.vrm"
                "${CMAKE_CURRENT_BINARY_DIR}/assets/character/${model}.vrm" ${flags})
            set_tests_properties(generate_${model} PROPERTIES FIXTURES_SETUP ${model})
            add_test(NAME check_${model} COMMAND character_asset_probe
                "${CMAKE_CURRENT_BINARY_DIR}/assets/character/${model}.vrm")
            set_tests_properties(check_${model} PROPERTIES FIXTURES_REQUIRED ${model})
        endforeach()
        add_test(NAME constant_probe_gpu COMMAND AnimePhotographyStudio --shot assets/shots/04_fullbody_studio.json
            --export v35-verification/constant-test.png)
        set_tests_properties(constant_probe_gpu PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" ENVIRONMENT "VK_LAYER_VALIDATE_SYNC=1" RESOURCE_LOCK studio_gpu)
        add_test(NAME character_asset_pose_and_snapshot
            COMMAND character_asset_probe "${CMAKE_CURRENT_SOURCE_DIR}/assets/character/AvatarSample_1.vrm")
    endif()
endif()
