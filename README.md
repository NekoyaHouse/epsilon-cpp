# Epsilon Cpp Core

面向通用游戏宿主的 C++20 静态库。宿主负责引擎接入、事件发布、配置目录和语言资源。Core 提供模块生命周期、类型化设置、同步事件分发、JSON 配置档和翻译查询。

## 构建

准备 CMake 3.21 或更新版本、支持 C++20 的编译器，以及已引导的 vcpkg。将环境变量 `VCPKG_ROOT` 指向 vcpkg 根目录。

```sh
cmake --preset default
cmake --build --preset default
```

vcpkg 通过清单安装 `nlohmann-json`。Visual Studio 生成器将示例放在 `build/Debug/epsilon_host_example.exe`，单配置生成器将示例放在 `build/epsilon_host_example`。直接运行会输出第 2 和第 4 帧的采样结果。传入配置目录可读写示例模块的配置。

## clangd

安装 Ninja 后执行 `cmake --preset clangd`，生成 `build/clangd/compile_commands.json`。Windows 上请在 Visual Studio Developer PowerShell 中确认 `VCPKG_ROOT` 指向所用的 vcpkg，再运行该命令。将 clangd 的 `--compile-commands-dir` 参数指向 `build/clangd` 的绝对路径。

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

完整入口见 `examples/host_example.cpp`。旧配置迁移、界面、快捷键和具体游戏逻辑留给后续实现。
