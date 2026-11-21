#pragma once

#include <concepts>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "epsilon/core/module/module.h"

namespace epsilon {

class ModuleManager {
public:
    ModuleManager() = default;
    ~ModuleManager();
    ModuleManager(const ModuleManager&) = delete;
    ModuleManager& operator=(const ModuleManager&) = delete;

    template<std::derived_from<Module> T, class... Args>
    T& Add(Args&&... args)
    {
        auto module = std::make_shared<T>(std::forward<Args>(args)...);
        auto& result = *module;
        AddModule(std::move(module));
        return result;
    }

    bool Remove(std::string_view id);
    [[nodiscard]] Module* Find(std::string_view id) noexcept;
    [[nodiscard]] const Module* Find(std::string_view id) const noexcept;
    [[nodiscard]] std::vector<Module*> GetModules();

private:
    friend class ConfigManager;

    void AddModule(std::shared_ptr<Module> module);

    std::vector<std::shared_ptr<Module>> modules_;
    bool shutting_down_ = false;
};

}  // namespace epsilon
