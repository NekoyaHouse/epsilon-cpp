#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace epsilon {

class ListenerOwner;

namespace detail {

struct ConnectionState {
    bool connected = true;
};

}  // namespace detail

class Connection {
public:
    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) noexcept = default;

    Connection& operator=(Connection&& other) noexcept
    {
        if (this != &other) {
            Disconnect();
            state_ = std::move(other.state_);
        }
        return *this;
    }

    ~Connection()
    {
        Disconnect();
    }

    void Disconnect() noexcept
    {
        if (state_) {
            state_->connected = false;
            state_.reset();
        }
    }

private:
    template<class E>
    friend class EventBus;

    explicit Connection(std::shared_ptr<detail::ConnectionState> state)
        : state_(std::move(state))
    {
    }

    std::shared_ptr<detail::ConnectionState> state_;
};

template<class E>
class EventBus {
public:
    using Callback = std::function<void(E&)>;

    [[nodiscard]] Connection Subscribe(Callback callback, int priority = 0)
    {
        return Subscribe(std::move(callback), priority, {});
    }

    void Publish(E& event)
    {
        Prune();
        // Keep callbacks and their module owners alive until this dispatch finishes.
        struct Invocation {
            std::shared_ptr<void> owner;
            std::shared_ptr<Slot> slot;
        };

        std::vector<Invocation> snapshot;
        snapshot.reserve(slots_.size());
        for (const auto& weak_slot : slots_) {
            auto slot = weak_slot.lock();
            auto owner = slot->owner.lock();
            snapshot.push_back({std::move(owner), std::move(slot)});
        }
        for (const auto& invocation : snapshot) {
            invocation.slot->callback(event);
        }
    }

private:
    friend class ListenerOwner;

    struct Slot : detail::ConnectionState {
        Callback callback;
        int priority;
        std::weak_ptr<void> owner;
    };

    [[nodiscard]] Connection Subscribe(Callback callback, int priority, std::weak_ptr<void> owner)
    {
        Prune();
        auto slot = std::make_shared<Slot>(
            Slot{{}, std::move(callback), priority, std::move(owner)});
        const auto position = std::upper_bound(
            slots_.begin(), slots_.end(), priority, [](int value, const auto& entry) {
                return value > entry.lock()->priority;
            });
        slots_.insert(position, slot);
        return Connection(std::move(slot));
    }

    void Prune()
    {
        std::erase_if(slots_, [](const auto& entry) {
            const auto slot = entry.lock();
            return !slot || !slot->connected;
        });
    }

    std::vector<std::weak_ptr<Slot>> slots_;
};

template<class E>
struct Event {
    static EventBus<E>& Bus()
    {
        static EventBus<E> bus;
        return bus;
    }

    void Post()
    {
        Bus().Publish(static_cast<E&>(*this));
    }
};

}  // namespace epsilon
