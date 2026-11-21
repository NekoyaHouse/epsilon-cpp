#include "epsilon/core/config/i18n.h"

#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

namespace epsilon {
namespace {

void Flatten(const nlohmann::json& node, const std::string& path,
             std::unordered_map<std::string, std::string>& translations)
{
    if (node.is_string() && !path.empty()) {
        translations.insert_or_assign(path, node.get<std::string>());
        return;
    }
    if (!node.is_object()) {
        throw std::invalid_argument("Expected a language object or string at " + path);
    }

    for (const auto& [key, value] : node.items()) {
        if (key == "_value") {
            if (path.empty() || !value.is_string()) {
                throw std::invalid_argument("Expected a string for a named translation at " + path);
            }
            translations.insert_or_assign(path, value.get<std::string>());
        } else {
            Flatten(value, path.empty() ? key : path + '.' + key, translations);
        }
    }
}

}  // namespace

I18n::I18n(ResourceLoader loader, I18nFallback fallback)
    : loader_(std::move(loader))
    , fallback_(fallback)
{
    if (!loader_) {
        throw std::invalid_argument("A language resource loader is required");
    }
}

void I18n::LoadLanguage(std::string_view language_code)
{
    std::string next_language(language_code);
    if (next_language.empty()) {
        throw std::invalid_argument("A language code is required");
    }
    decltype(translations_) translations;
    Flatten(nlohmann::json::parse(loader_("en_us")), "", translations);
    if (next_language != "en_us") {
        Flatten(nlohmann::json::parse(loader_(next_language)), "", translations);
    }
    translations_.swap(translations);
    language_code_ = std::move(next_language);
}

std::string I18n::Translate(std::string_view key, std::span<const std::string_view> args) const
{
    const auto position = translations_.find(std::string(key));
    if (position == translations_.end()) {
        if (fallback_ == I18nFallback::kLastSegment) {
            const auto separator = key.rfind('.');
            if (separator != std::string_view::npos) {
                key.remove_prefix(separator + 1);
            }
        }
        return std::string(key);
    }

    std::string_view message = position->second;
    std::string result;
    for (std::string_view argument : args) {
        const auto placeholder = message.find("%s");
        if (placeholder == std::string_view::npos) {
            break;
        }
        result.append(message.substr(0, placeholder));
        result.append(argument);
        message.remove_prefix(placeholder + 2);
    }
    result.append(message);
    return result;
}

}  // namespace epsilon
