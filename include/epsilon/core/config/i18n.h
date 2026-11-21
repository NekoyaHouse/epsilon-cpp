#pragma once

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace epsilon {

enum class I18nFallback {
    kKey,
    kLastSegment,
};

class I18n {
public:
    using ResourceLoader = std::function<std::string(std::string_view language_code)>;

    explicit I18n(ResourceLoader loader, I18nFallback fallback = I18nFallback::kKey);

    void LoadLanguage(std::string_view language_code);
    [[nodiscard]] const std::string& GetLanguage() const noexcept { return language_code_; }
    [[nodiscard]] std::string Translate(std::string_view key, std::span<const std::string_view> args = {}) const;

private:
    ResourceLoader loader_;
    I18nFallback fallback_;
    std::unordered_map<std::string, std::string> translations_;
    std::string language_code_;
};

}  // namespace epsilon
