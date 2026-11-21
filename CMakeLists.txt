cmake_minimum_required(VERSION 3.21)

project(EpsilonCppCore VERSION 0.1.0 DESCRIPTION "Epsilon Cpp Core" LANGUAGES CXX)

find_package(nlohmann_json CONFIG REQUIRED)

add_library(epsilon_cpp_core STATIC
    src/core/config/config_manager.cpp
    src/core/config/i18n.cpp
    src/core/config/storage_id.cpp
    src/core/event/listener_owner.cpp
    src/core/module/module.cpp
    src/core/module/module_manager.cpp
)
add_library(Epsilon::Core ALIAS epsilon_cpp_core)

target_compile_features(epsilon_cpp_core PUBLIC cxx_std_20)
target_include_directories(epsilon_cpp_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(epsilon_cpp_core PUBLIC nlohmann_json::nlohmann_json)
set_target_properties(epsilon_cpp_core PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)

option(EPSILON_BUILD_RENDER "Build the Vulkan renderer" OFF)
option(EPSILON_BUILD_EXAMPLE "Build the host examples" ${PROJECT_IS_TOP_LEVEL})
if(EPSILON_BUILD_RENDER)
    add_subdirectory(src/render)
endif()

if(EPSILON_BUILD_EXAMPLE)
    add_executable(epsilon_host_example examples/host_example.cpp)
    target_link_libraries(epsilon_host_example PRIVATE Epsilon::Core)
    set_target_properties(epsilon_host_example PROPERTIES CXX_EXTENSIONS OFF)
endif()
