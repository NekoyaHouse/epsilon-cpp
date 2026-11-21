#include "epsilon/core/config/config_manager.h"

#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "epsilon/core/module/module_manager.h"
#include "storage_id.h"

namespace epsilon {
namespace {

constexpr auto kActiveProfileFile = "active-config.txt";

std::optional<std::string> ReadFile(const std::filesystem::path& path)
{
    if (!std::filesystem::exists(path)) {
        return std::nullopt;
    }
    if (!std::filesystem::is_regular_file(path)) {
        throw std::runtime_error("Expected a file: " + path.string());
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Cannot open file: " + path.string());
    }
    return std::string(std::istreambuf_iterator<char>(stream), {});
}

void ReplaceFile(const std::filesystem::path& path, std::string_view content)
{
    std::filesystem::create_directories(path.parent_path());
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    if (!stream) {
        throw std::runtime_error("Cannot open file for writing: " + temporary.string());
    }
    try {
        stream.exceptions(std::ios::failbit | std::ios::badbit);
        stream.write(content.data(), static_cast<std::streamsize>(content.size()));
        stream.close();
        std::filesystem::rename(temporary, path);
    } catch (...) {
        if (stream.is_open()) {
            stream.exceptions(std::ios::goodbit);
            stream.close();
        }
        std::error_code error;
        std::filesystem::remove(temporary, error);
        throw;
    }
}

}  // namespace

ConfigManager::ConfigManager(ModuleManager& modules, std::filesystem::path root)
    : modules_(modules)
    , root_(std::move(root))
{
    if (root_.empty()) {
        throw std::invalid_argument("A configuration root is required");
    }
}

void ConfigManager::LoadActiveProfile()
{
    auto profile = ReadFile(root_ / kActiveProfileFile).value_or("default");
    if (profile.ends_with('\n')) {
        profile.pop_back();
    }
    if (profile.ends_with('\r')) {
        profile.pop_back();
    }
    ApplyProfile(std::move(profile), false);
}

void ConfigManager::LoadProfile(std::string_view profile)
{
    ApplyProfile(std::string(profile), true);
}

void ConfigManager::ApplyProfile(std::string next_profile, bool write_active_profile)
{
    const auto directory = GetProfileDirectory(next_profile);
    struct ModuleConfig {
        std::shared_ptr<Module> module;
        bool was_enabled;
        bool should_enable;
        std::vector<std::function<void()>> restore_settings;
        std::vector<std::function<void()>> apply_settings;
    };

    std::vector<ModuleConfig> pending;
    pending.reserve(modules_.modules_.size());
    for (const auto& module : modules_.modules_) {
        const auto path = directory / (module->GetId() + ".json");
        try {
            const auto content = ReadFile(path);
            const auto document = content ? nlohmann::json::parse(*content) : nlohmann::json::object();
            const auto settings = document.value("settings", nlohmann::json::object());
            if (!settings.is_object()) {
                throw std::invalid_argument("The settings field must be an object");
            }

            auto& config = pending.emplace_back(ModuleConfig{
                module, module->IsEnabled(), document.value("enabled", false), {}, {},
            });
            for (const auto& setting : module->GetSettings()) {
                const auto value = settings.find(setting->GetId());
                const auto previous = setting->Save();
                config.restore_settings.push_back(setting->PrepareLoad(&previous));
                config.apply_settings.push_back(
                    setting->PrepareLoad(value == settings.end() ? nullptr : &*value));
            }
        } catch (const std::exception& error) {
            throw std::runtime_error("Cannot load " + path.string() + ": " + error.what());
        }
    }

    const auto disable_modules = [&pending] {
        for (const auto& config : pending) {
            config.module->SetEnabled(false);
        }
    };
    const auto is_registered = [this](const ModuleConfig& config) {
        return modules_.Find(config.module->GetId()) == config.module.get();
    };

    disable_modules();
    try {
        for (const auto& config : pending) {
            for (const auto& apply : config.apply_settings) {
                apply();
            }
        }
        for (const auto& config : pending) {
            if (is_registered(config)) {
                config.module->SetEnabled(config.should_enable);
            }
        }
        if (write_active_profile) {
            ReplaceFile(root_ / kActiveProfileFile, next_profile + '\n');
        }
    } catch (...) {
        disable_modules();
        for (const auto& config : pending) {
            for (const auto& restore : config.restore_settings) {
                restore();
            }
        }
        bool restored = true;
        for (const auto& config : pending) {
            if (config.was_enabled && is_registered(config)) {
                try {
                    config.module->SetEnabled(true);
                } catch (...) {
                    restored = false;
                }
            }
        }
        if (!restored) {
            std::throw_with_nested(std::runtime_error(
                "Cannot restore all enabled modules after profile load failed"));
        }
        throw;
    }

    active_profile_ = std::move(next_profile);
}

void ConfigManager::SaveProfile(std::string_view profile) const
{
    const auto directory = GetProfileDirectory(profile);
    std::filesystem::create_directories(directory);
    for (const auto& module : modules_.modules_) {
        auto settings = nlohmann::json::object();
        for (const auto& setting : module->GetSettings()) {
            settings[setting->GetId()] = setting->Save();
        }
        const nlohmann::json document = {
            {"enabled", module->IsEnabled()},
            {"settings", std::move(settings)},
        };
        ReplaceFile(directory / (module->GetId() + ".json"), document.dump(4) + '\n');
    }
}

void ConfigManager::SwitchProfile(std::string_view profile)
{
    const std::string next_profile(profile);
    detail::ValidateStorageId(next_profile);
    if (next_profile != active_profile_) {
        SaveProfile(active_profile_);
        LoadProfile(next_profile);
    }
}

std::filesystem::path ConfigManager::GetProfileDirectory(std::string_view profile) const
{
    detail::ValidateStorageId(profile);
    return root_ / "configs" / profile / "epsilon";
}

}  // namespace epsilon
