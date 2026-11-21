#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace epsilon {

class ModuleManager;

class ConfigManager {
public:
    ConfigManager(ModuleManager& modules, std::filesystem::path root);

    [[nodiscard]] const std::string& GetActiveProfile() const noexcept { return active_profile_; }

    void LoadActiveProfile();
    void LoadProfile(std::string_view profile);
    void SaveProfile(std::string_view profile) const;
    void SwitchProfile(std::string_view profile);

private:
    void ApplyProfile(std::string next_profile, bool write_active_profile);
    [[nodiscard]] std::filesystem::path GetProfileDirectory(std::string_view profile) const;

    ModuleManager& modules_;
    std::filesystem::path root_;
    std::string active_profile_ = "default";
};

}  // namespace epsilon
