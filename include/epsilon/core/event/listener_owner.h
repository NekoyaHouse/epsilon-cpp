#pragma once

#include <functional>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "epsilon/core/event/event.h"

namespace epsilon {

class ModuleManager;

enum class ListenMode {
    kWhileEnabled,
    kAlways,
};

class ListenerOwner {
public:
    virtual ~ListenerOwner() = default;
    ListenerOwner(const ListenerOwner&) = delete;
    ListenerOwner& operator=(const ListenerOwner&) = delete;

protected:
    ListenerOwner() = default;

    virtual void BindListeners() {}

    template<class E>
    void Listen(typename EventBus<E>::Callback callback, int priority = 0,
                ListenMode mode = ListenMode::kWhileEnabled)
    {
        if (!binding_) {
            throw std::logic_error("Listen() must be called from BindListeners()");
        }
        listeners_.push_back({
            mode,
            [callback = std::move(callback), priority](const std::weak_ptr<void>& owner) {
                return E::Bus().Subscribe(callback, priority, owner);
            },
            {},
        });
    }

    [[nodiscard]] bool IsAttached() const noexcept { return attached_; }
    void Subscribe();
    void Unsubscribe() noexcept;

private:
    friend class ModuleManager;

    struct Listener {
        ListenMode mode;
        std::function<Connection(const std::weak_ptr<void>&)> connect;
        Connection connection;
    };

    void Attach(std::weak_ptr<void> owner);
    void Detach() noexcept;

    std::vector<Listener> listeners_;
    std::weak_ptr<void> owner_;
    bool attached_ = false;
    bool binding_ = false;
};

}  // namespace epsilon
