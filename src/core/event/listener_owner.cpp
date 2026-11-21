#include "epsilon/core/event/listener_owner.h"

namespace epsilon {

void ListenerOwner::Attach(std::weak_ptr<void> owner)
{
    owner_ = std::move(owner);
    try {
        binding_ = true;
        BindListeners();
        binding_ = false;
        for (auto& listener : listeners_) {
            if (listener.mode == ListenMode::kAlways) {
                listener.connection = listener.connect(owner_);
            }
        }
        attached_ = true;
    } catch (...) {
        Detach();
        throw;
    }
}

void ListenerOwner::Detach() noexcept
{
    listeners_.clear();
    owner_.reset();
    attached_ = false;
    binding_ = false;
}

void ListenerOwner::Subscribe()
{
    try {
        for (auto& listener : listeners_) {
            if (listener.mode == ListenMode::kWhileEnabled) {
                listener.connection = listener.connect(owner_);
            }
        }
    } catch (...) {
        Unsubscribe();
        throw;
    }
}

void ListenerOwner::Unsubscribe() noexcept
{
    for (auto& listener : listeners_) {
        if (listener.mode == ListenMode::kWhileEnabled) {
            listener.connection.Disconnect();
        }
    }
}

}  // namespace epsilon
