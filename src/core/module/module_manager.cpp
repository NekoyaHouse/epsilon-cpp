#include "epsilon/core/module/module_manager.h"

#include <algorithm>
#include <stdexcept>

namespace epsilon {

ModuleManager::~ModuleManager()
{
    shutting_down_ = true;
    for (const auto& module : modules_) {
        module->SetEnabled(false);
        module->Detach();
    }
}

void ModuleManager::AddModule(std::shared_ptr<Module> module)
{
    if (shutting_down_) {
        throw std::logic_error("Cannot add a module during shutdown");
    }
    if (Find(module->GetId())) {
        throw std::invalid_argument("Duplicate module ID: " + module->GetId());
    }

    modules_.push_back(module);
    try {
        module->Attach(module);
    } catch (...) {
        std::erase(modules_, module);
        throw;
    }
}

bool ModuleManager::Remove(std::string_view id)
{
    const auto position = std::ranges::find(modules_, id, &Module::GetId);
    if (shutting_down_ || position == modules_.end()) {
        return false;
    }
    const auto module = *position;
    if (!module->IsAttached() || module->changing_enabled_) {
        return false;
    }

    module->SetEnabled(false);
    module->Detach();
    std::erase(modules_, module);
    return true;
}

Module* ModuleManager::Find(std::string_view id) noexcept
{
    return const_cast<Module*>(std::as_const(*this).Find(id));
}

const Module* ModuleManager::Find(std::string_view id) const noexcept
{
    const auto position = std::ranges::find(modules_, id, &Module::GetId);
    return position == modules_.end() ? nullptr : position->get();
}

std::vector<Module*> ModuleManager::GetModules()
{
    std::vector<Module*> result;
    result.reserve(modules_.size());
    for (const auto& module : modules_) {
        result.push_back(module.get());
    }
    return result;
}

}  // namespace epsilon
