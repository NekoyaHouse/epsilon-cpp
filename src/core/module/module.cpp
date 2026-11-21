#include "epsilon/core/module/module.h"

#include <algorithm>
#include <stdexcept>

#include "../config/storage_id.h"

namespace epsilon {

Module::Module(std::string id, std::string category)
    : id_(std::move(id))
    , category_(std::move(category))
{
    detail::ValidateStorageId(id_);
}

void Module::SetEnabled(bool enabled)
{
    if (changing_enabled_ || enabled_ == enabled) {
        return;
    }
    if (!IsAttached()) {
        throw std::logic_error("Register the module before enabling it: " + id_);
    }

    changing_enabled_ = true;
    if (enabled) {
        try {
            Subscribe();
            enabled_ = true;
            OnEnable();
        } catch (...) {
            enabled_ = false;
            Unsubscribe();
            changing_enabled_ = false;
            throw;
        }
    } else {
        Unsubscribe();
        enabled_ = false;
        OnDisable();
    }
    changing_enabled_ = false;
}

void Module::CheckSettingId(std::string_view id) const
{
    if (std::ranges::any_of(settings_, [id](const auto& setting) {
            return setting->GetId() == id;
        })) {
        throw std::invalid_argument("Duplicate setting ID: " + std::string(id));
    }
}

}  // namespace epsilon
