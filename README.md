# Epsilon Cpp Core

面向通用游戏宿主的 C++20 库。`Epsilon::Core` 提供模块生命周期、类型化设置、同步事件分发、JSON 配置档和翻译查询。可选的 `Epsilon::Render` 可以在宿主现有的 Vulkan 设备上绘制 Dear ImGui。

## 构建

准备 CMake 3.21 或更新版本、支持 C++20 的编译器，以及已引导的 vcpkg。将 vcpkg 工作树更新到 `vcpkg.json` 中的 baseline 或更新版本，再运行 bootstrap。将环境变量 `VCPKG_ROOT` 指向该工作树。

```sh
cmake --preset default
cmake --build --preset default
```

vcpkg 通过清单安装 `nlohmann-json`。Visual Studio 生成器将示例放在 `build/Debug/epsilon_host_example.exe`，单配置生成器将示例放在 `build/epsilon_host_example`。直接运行会输出第 2 和第 4 帧的采样结果。传入配置目录可读写示例模块的配置。

## clangd

安装 Ninja 并准备下文的 Vulkan 渲染依赖后，执行 `cmake --preset clangd`。该 preset 会为 Core 和 Vulkan 渲染代码生成 `build/clangd/compile_commands.json`，其中包含 Vulkan SDK 和 ImGui 的头文件路径。Windows 上请在 Visual Studio Developer PowerShell 中确认 `VCPKG_ROOT` 和 `VULKAN_SDK` 指向所用的安装目录，再运行该命令。将 clangd 的 `--compile-commands-dir` 参数指向 `build/clangd` 的绝对路径。

## 接入游戏宿主

将项目加入宿主的 CMake 构建，链接 `Epsilon::Core`，并在宿主的 vcpkg 清单中声明 `nlohmann-json`。作为子项目时，`EPSILON_BUILD_EXAMPLE` 默认关闭。

```cmake
add_subdirectory(epsilon-cpp)
target_link_libraries(my_game PRIVATE Epsilon::Core)
```

- 继承 `epsilon::Module`，在构造阶段注册设置，用 `ModuleManager::Add<T>()` 注册模块。分类由宿主定义。设置支持布尔、整数、浮点和字符串，带范围的值会裁剪到上下限。
- 为宿主事件定义 `struct MyEvent : epsilon::Event<MyEvent>`，在模块的 `BindListeners()` 中调用 `Listen<MyEvent>()`。宿主在对应时机调用 `Post()`。分发、订阅和模块生命周期操作由同一线程执行。
- 给 `ConfigManager` 传入宿主的配置目录，在模块注册后调用 `LoadActiveProfile()`。默认档名为 `default`。模块启用状态和设置写入 `configs/<profile>/epsilon/<module-id>.json`。模块和档名使用小写 ASCII 字母、数字、空格、连字符或下划线，首尾须为非空格字符。
- 给 `I18n` 提供按语言代码读取 UTF-8 JSON 的函数。资源使用嵌套对象，`_value` 保存当前节点的译文。先加载 `en_us`，再应用所选语言的覆盖项。

Core 宿主的完整入口见 `examples/host_example.cpp`。

## Vulkan 渲染

渲染构建使用 64 位工具链、CMake 3.30+ 和 Vulkan 1.3+ SDK。NRI v192 固定在 `thirdparty/NRI`。`vcpkg-configuration.json` 仅为 `imgui` 指定独立 registry，锁定到清单版本 `1.92.9`（上游 `v1.92.9b`）。其余包沿用 `vcpkg.json` 中的默认 baseline。NRI 的 ImGui 扩展依赖数据布局，升级时需要验证两者的组合。

```sh
git submodule update --init --recursive
cmake --preset render
cmake --build --preset render
```

`epsilon_vulkan_example` 创建自己的 Vulkan 设备，在离屏图像中绘制 ImGui 图形和 ClickGUI，再读取像素验证绘制结果和原有背景。使用 Visual Studio 生成器时，可运行 `build/render/src/render/Debug/epsilon_vulkan_example.exe`。

### 从下游宿主启用

在下游顶层 `vcpkg.json` 中声明 `nlohmann-json` 和 `imgui`。如果下游当前的 registry 已提供 `imgui@1.92.9`，可在 `overrides` 中加入 `{"name": "imgui", "version": "1.92.9"}`。如果版本数据库里还没有这个版本，将本项目 `vcpkg-configuration.json` 中的 `imgui` registry 条目合并到下游的顶层配置。最后从下游仓库根目录递归初始化子模块。

```cmake
set(EPSILON_BUILD_RENDER ON)
add_subdirectory(external/epsilon-cpp)
target_link_libraries(my_game PRIVATE Epsilon::Core Epsilon::Render)

if(WIN32)
    add_custom_command(TARGET my_game POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_RUNTIME_DLLS:my_game>" "$<TARGET_FILE_DIR:my_game>"
        COMMAND_EXPAND_LISTS VERBATIM)
endif()
```

`Epsilon::Render` 是静态库，NRI 以共享库部署。这样宿主可在同一个最终目标里使用自己的 VMA，NRI 则使用内部的 VMA。Windows 下部署 `NRI.dll`，上面的 CMake 命令会把运行时 DLL 复制到目标旁。

### 宿主调用顺序

1. 根据实际创建参数填写 `VulkanDeviceDesc`，提供 Vulkan 1.3 或 1.4 的有效 API 版本、原生句柄、已启用的实例和设备扩展，以及创建过普通队列的 graphics queue family。逻辑设备需要启用 `synchronization2`、`dynamicRendering` 和 `descriptorBindingSampledImageUpdateAfterBind`。当物理设备支持 `bufferDeviceAddress` 或 `maintenance4` 时，对应 feature 也需要启用。使用 Vulkan 1.4 或启用 `VK_KHR_maintenance5` 扩展时需要启用 `maintenance5`。
2. 设置 `ImGui::SetCurrentContext(renderer.GetImGuiContext())`。宿主更新 `ImGuiIO` 中的输入、帧时间和 framebuffer 尺寸，再依次调用 `ImGui::NewFrame()`、构建 UI、`ImGui::Render()`。当前后端使用单视口、framebuffer 像素坐标和 ImGui 管理的纹理。
3. 在宿主的 graphics 主命令缓冲已开始录制、且没有打开渲染通道时调用 `Record()`。宿主先同步并将传入的单采样颜色视图转为 `VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL`。渲染器通过 `LOAD` 保留原有颜色内容，绘制完成后仍保持该 layout。若后面继续绘制，宿主需要重新绑定绘制状态。
4. 由宿主在同一条 graphics queue 按顺序提交这些命令。`Record()` 返回的非零帧号应与宿主的 fence 或 timeline semaphore 关联。下一帧传入连续完成的最大帧号，初始值为 `0`。如果放弃一个已录制的非零帧，在已提交的帧完成后重建渲染器，重新初始化纹理上传状态。
5. resize 时在宿主同步后传入新的颜色视图和尺寸。退出或设备重建前，先等待所有已提交的 UI 命令完成，再销毁 `VulkanRenderer`，最后销毁宿主的 Vulkan 设备。ImGui context、输入和录制操作应放在宿主约定的同一线程。

完整调用见 `examples/vulkan_render_example.cpp`。

### ClickGUI

链接 `Epsilon::Render`，在宿主的 ImGui 帧内调用 `ClickGui::Draw()`。界面按分类列出已注册的模块，勾选框直接切换模块，点击名称可编辑该模块的设置。数值使用设置定义的范围和步长，`Reset` 恢复单项默认值。宿主可传入 `bool*` 控制窗口开关，也可通过已有的 `ConfigManager` 保存修改。

```cpp
#include "epsilon/render/gui/click_gui.h"

// 在宿主初始化时创建，modules 是已注册模块的 ModuleManager。
epsilon::render::gui::ClickGui click_gui(modules);
bool show_modules = true;

// 每帧调用，位于 ImGui::NewFrame() 和 ImGui::Render() 之间。
click_gui.Draw(&show_modules);
```
