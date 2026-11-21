cmake_minimum_required(VERSION 3.30)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Epsilon::Render requires a 64-bit toolchain")
endif()

find_package(Vulkan 1.3 REQUIRED)
find_package(imgui CONFIG REQUIRED)

set(nri_source_dir "${PROJECT_SOURCE_DIR}/thirdparty/NRI")
if(NOT EXISTS "${nri_source_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Initialize thirdparty/NRI with git submodule update --init --recursive")
endif()

# Scope NRI options so the parent project keeps its own build settings.
function(epsilon_add_nri)
    set(NRI_STATIC_LIBRARY OFF)
    set(NRI_ENABLE_IMGUI_EXTENSION ON)
    set(NRI_ENABLE_VK_SUPPORT ON)
    set(NRI_ENABLE_D3D11_SUPPORT OFF)
    set(NRI_ENABLE_D3D12_SUPPORT OFF)
    set(NRI_ENABLE_WGPU_SUPPORT OFF)
    set(NRI_ENABLE_METAL_SUPPORT OFF)
    set(NRI_ENABLE_NONE_SUPPORT OFF)
    set(NRI_ENABLE_NVTX_SUPPORT OFF)
    set(NRI_ENABLE_NGX_SDK OFF)
    set(NRI_ENABLE_FFX_SDK OFF)
    set(NRI_ENABLE_NIS_SDK OFF)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
    add_subdirectory("${nri_source_dir}" "${CMAKE_CURRENT_BINARY_DIR}/nri" EXCLUDE_FROM_ALL)
endfunction()
epsilon_add_nri()

add_library(epsilon_cpp_render STATIC
    gui/click_gui.cpp
    vulkan_renderer.cpp
)
add_library(Epsilon::Render ALIAS epsilon_cpp_render)
target_compile_features(epsilon_cpp_render PUBLIC cxx_std_20)
target_include_directories(epsilon_cpp_render PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(epsilon_cpp_render PUBLIC Epsilon::Core Vulkan::Headers imgui::imgui PRIVATE Vulkan::Vulkan NRI)
set_target_properties(epsilon_cpp_render PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)

if(EPSILON_BUILD_EXAMPLE)
    add_executable(epsilon_vulkan_example "${PROJECT_SOURCE_DIR}/examples/vulkan_render_example.cpp")
    target_link_libraries(epsilon_vulkan_example PRIVATE Epsilon::Render Vulkan::Vulkan)
    set_target_properties(epsilon_vulkan_example PROPERTIES CXX_EXTENSIONS OFF)
    if(WIN32)
        add_custom_command(TARGET epsilon_vulkan_example POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_RUNTIME_DLLS:epsilon_vulkan_example>" "$<TARGET_FILE_DIR:epsilon_vulkan_example>"
            COMMAND_EXPAND_LISTS VERBATIM)
    endif()
endif()
