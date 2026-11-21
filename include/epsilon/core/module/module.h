#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "epsilon/core/event/listener_owner.h"
#include "epsilon/core/module/setting.h"

namespace epsilon {

class Module : public ListenerOwner {
public:
    ~Module() override = default;

    [[nodiscard]] const std::string& GetId() const noexcept { return id_; }
    [[nodiscard]] const std::string& GetCategory() const noexcept { return category_; }
    [[nodiscard]] bool IsEnabled() const noexcept { return enabled_; }
    void SetEnabled(bool enabled);

    [[nodiscard]] const std::vector<std::unique_ptr<SettingBase>>& GetSettings() const noexcept
    {
        return settings_;
    }

protected:
    explicit Module(std::string id, std::string category = "general");
    virtual void OnEnable() {}
    virtual void OnDisable() noexcept {}

    template<SettingValue T>
    Setting<T>& RegisterSetting(std::string id, T default_value)
    {
        return AddSetting<T>(std::move(id), std::move(default_value));
    }

    template<NumericSettingValue T>
    Setting<T>& RegisterSetting(std::string id, T default_value, T min, T max, T step)
    {
        return AddSetting<T>(std::move(id), default_value, Range<T>{min, max, step});
    }

    Setting<std::string>& RegisterSetting(std::string id, const char* default_value)
    {
        return RegisterSetting(std::move(id), std::string(default_value));
    }

private:
    friend class ModuleManager;

    template<SettingValue T, class... Args>
    Setting<T>& AddSetting(std::string id, Args&&... args)
    {
        CheckSettingId(id);
        auto setting = std::make_unique<Setting<T>>(std::move(id), std::forward<Args>(args)...);
        auto& result = *setting;
        settings_.push_back(std::move(setting));
        return result;
    }

    void CheckSettingId(std::string_view id) const;

    std::string id_;
    std::string category_;
    std::vector<std::unique_ptr<SettingBase>> settings_;
    bool enabled_ = false;
    bool changing_enabled_ = false;
};

}  // namespace epsilon
