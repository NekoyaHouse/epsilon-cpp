#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include <nlohmann/json.hpp>

namespace epsilon {

template<class T>
concept NumericSettingValue =
    (std::integral<T> && std::same_as<T, std::remove_cv_t<T>> && !std::same_as<T, bool>
        && sizeof(T) <= sizeof(std::uint64_t))
    || std::same_as<T, float> || std::same_as<T, double>;

template<class T>
concept SettingValue = NumericSettingValue<T> || std::same_as<T, bool>
    || std::same_as<T, std::string>;

template<SettingValue T>
struct Range {
    T min;
    T max;
    T step;
};

class SettingBase {
public:
    virtual ~SettingBase() = default;
    SettingBase(const SettingBase&) = delete;
    SettingBase& operator=(const SettingBase&) = delete;

    [[nodiscard]] const std::string& GetId() const noexcept { return id_; }
    virtual void Reset() = 0;
    [[nodiscard]] virtual nlohmann::json Save() const = 0;

protected:
    explicit SettingBase(std::string id) : id_(std::move(id))
    {
        if (id_.empty()) {
            throw std::invalid_argument("Setting IDs must not be empty");
        }
    }

private:
    friend class ConfigManager;

    // A null pointer means the field is absent and should use its default.
    [[nodiscard]] virtual std::function<void()> PrepareLoad(const nlohmann::json* json) = 0;

    std::string id_;
};

template<SettingValue T>
class Setting final : public SettingBase {
public:
    Setting(std::string id, T default_value)
        : SettingBase(std::move(id))
        , default_(Normalize(std::move(default_value)))
        , value_(default_)
    {
    }

    Setting(std::string id, T default_value, Range<T> range)
        requires NumericSettingValue<T>
        : SettingBase(std::move(id))
        , range_(ValidateRange(range))
        , default_(Normalize(default_value))
        , value_(default_)
    {
    }

    [[nodiscard]] const T& Get() const noexcept { return value_; }
    [[nodiscard]] const T& GetDefault() const noexcept { return default_; }
    [[nodiscard]] const std::optional<Range<T>>& GetRange() const noexcept { return range_; }

    void Set(T value) { value_ = Normalize(std::move(value)); }
    void Reset() override { value_ = default_; }
    [[nodiscard]] nlohmann::json Save() const override { return value_; }

private:
    [[nodiscard]] std::function<void()> PrepareLoad(const nlohmann::json* json) override
    {
        T next = json ? Normalize(Read(*json)) : default_;
        return [this, next = std::move(next)]() mutable { value_ = std::move(next); };
    }

    [[nodiscard]] T Read(const nlohmann::json& json) const
    {
        if constexpr (std::integral<T> && !std::same_as<T, bool>) {
            if (json.is_number_unsigned()) {
                return ReadNumber(json.get<std::uint64_t>());
            }
            if (json.is_number_integer()) {
                return ReadNumber(json.get<std::int64_t>());
            }
        } else if constexpr (std::floating_point<T>) {
            if (json.is_number()) {
                const auto value = json.get<double>();
                if (std::isfinite(value)) {
                    return ReadNumber(value);
                }
            }
        } else if ((std::same_as<T, bool> && json.is_boolean())
                   || (std::same_as<T, std::string> && json.is_string())) {
            return json.get<T>();
        }
        throw std::invalid_argument("Invalid value for setting: " + GetId());
    }

    template<class Number>
    [[nodiscard]] T ReadNumber(Number value) const
    {
        using Bound = std::conditional_t<std::floating_point<T>, double,
            std::conditional_t<std::is_signed_v<T>, std::int64_t, std::uint64_t>>;
        const auto less = [](auto left, auto right) {
            if constexpr (std::floating_point<T>) {
                return left < right;
            } else {
                return std::cmp_less(left, right);
            }
        };
        const T min = range_ ? range_->min : std::numeric_limits<T>::lowest();
        const T max = range_ ? range_->max : std::numeric_limits<T>::max();
        const bool below = less(value, static_cast<Bound>(min));
        if (below || less(static_cast<Bound>(max), value)) {
            if (!range_) {
                throw std::out_of_range("Value is out of range for setting: " + GetId());
            }
            return below ? min : max;
        }
        return static_cast<T>(value);
    }

    [[nodiscard]] T Normalize(T value) const
    {
        if constexpr (std::floating_point<T>) {
            if (!std::isfinite(value)) {
                throw std::invalid_argument("Setting requires a finite value: " + GetId());
            }
        }
        if constexpr (NumericSettingValue<T>) {
            if (range_) {
                return std::clamp(value, range_->min, range_->max);
            }
        }
        return value;
    }

    [[nodiscard]] static Range<T> ValidateRange(Range<T> range)
        requires NumericSettingValue<T>
    {
        if constexpr (std::floating_point<T>) {
            if (!std::isfinite(range.min) || !std::isfinite(range.max) || !std::isfinite(range.step)) {
                throw std::invalid_argument("Setting range requires finite numbers");
            }
        }
        if (range.min > range.max || range.step <= T{}) {
            throw std::invalid_argument("Setting range requires min <= max and a positive step");
        }
        return range;
    }

    std::optional<Range<T>> range_;
    T default_;
    T value_;
};

}  // namespace epsilon
