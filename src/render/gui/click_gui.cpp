#include "epsilon/render/gui/click_gui.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "epsilon/core/module/module_manager.h"

namespace epsilon::render::gui {
namespace {

class ImGuiSettingEditor final : public SettingEditor {
public:
    bool Edit(bool& value) override { return ImGui::Checkbox("##value", &value); }
    bool Edit(std::string& value) override { return ImGui::InputText("##value", &value); }

    bool Edit(std::int64_t& value, const Range<std::int64_t>& range) override
    {
        return EditNumber<ImS64>(value, range, ImGuiDataType_S64);
    }

    bool Edit(std::uint64_t& value, const Range<std::uint64_t>& range) override
    {
        return EditNumber<ImU64>(value, range, ImGuiDataType_U64);
    }

    bool Edit(float& value, const Range<float>& range) override
    {
        return EditNumber<float>(value, range, ImGuiDataType_Float, "%.9g");
    }

    bool Edit(double& value, const Range<double>& range) override
    {
        return EditNumber<double>(value, range, ImGuiDataType_Double, "%.17g");
    }

private:
    template<class WidgetValue, class T>
    static bool EditNumber(T& value, const Range<T>& range, ImGuiDataType type, const char* format = nullptr)
    {
        auto input = static_cast<WidgetValue>(value);
        const auto step = static_cast<WidgetValue>(range.step);
        if (!ImGui::InputScalar("##value", type, &input, step ? &step : nullptr, nullptr, format)) {
            return false;
        }
        if constexpr (std::floating_point<T>) {
            if (std::isnan(input)) {
                return false;
            }
        }
        value = std::clamp(static_cast<T>(input), range.min, range.max);
        return true;
    }
};

void DrawSettings(Module& module)
{
    ImGui::TextUnformatted(module.GetId().c_str());
    ImGui::Separator();
    const auto& settings = module.GetSettings();
    if (settings.empty()) {
        ImGui::TextDisabled("This module has no settings.");
        return;
    }

    ImGuiSettingEditor editor;
    const auto& style = ImGui::GetStyle();
    const float reset_width = ImGui::CalcTextSize("Reset").x + 2 * style.FramePadding.x;
    for (const auto& setting : settings) {
        ImGui::PushID(setting.get());
        ImGui::TextUnformatted(setting->GetId().c_str());
        ImGui::SetNextItemWidth(-reset_width - style.ItemSpacing.x);
        setting->Edit(editor);
        ImGui::SameLine();
        if (ImGui::Button("Reset")) {
            setting->Reset();
        }
        ImGui::PopID();
    }
}

}  // namespace

ClickGui::ClickGui(ModuleManager& modules) noexcept : modules_(modules) {}

void ClickGui::Draw(bool* open)
{
    if (open && !*open) {
        return;
    }

    auto modules = modules_.GetModules();
    std::ranges::sort(modules, [](const Module* left, const Module* right) {
        return std::tie(left->GetCategory(), left->GetId()) < std::tie(right->GetCategory(), right->GetId());
    });
    struct Toggle {
        Module* module;
        bool enabled;
    };
    std::optional<Toggle> toggle;

    ImGui::SetNextWindowSize({560, 400}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Modules", open)) {
        if (!toggle_error_.empty()) {
            ImGui::TextWrapped("%s", toggle_error_.c_str());
        }
        if (modules.empty()) {
            selected_module_id_.clear();
            ImGui::TextDisabled("No modules registered.");
        } else if (ImGui::BeginTable("##modules", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("Modules", ImGuiTableColumnFlags_WidthFixed, 190);
            ImGui::TableSetupColumn("Settings", ImGuiTableColumnFlags_WidthStretch);

            auto* selected = modules_.Find(selected_module_id_);
            if (!selected) {
                selected = modules.front();
                selected_module_id_ = selected->GetId();
            }
            ImGui::TableNextColumn();
            if (ImGui::BeginChild("##module_list")) {
                std::optional<std::string_view> category;
                for (auto* module : modules) {
                    if (category != module->GetCategory()) {
                        category = module->GetCategory();
                        ImGui::TextUnformatted(category->empty() ? "general" : module->GetCategory().c_str());
                        ImGui::Separator();
                    }
                    ImGui::PushID(module->GetId().c_str());
                    bool enabled = module->IsEnabled();
                    if (ImGui::Checkbox("##enabled", &enabled)) {
                        toggle = Toggle{module, enabled};
                    }
                    ImGui::SameLine();
                    if (ImGui::Selectable(module->GetId().c_str(), module == selected, 0, {0, ImGui::GetFrameHeight()})) {
                        selected = module;
                        selected_module_id_ = module->GetId();
                    }
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();

            ImGui::TableNextColumn();
            if (ImGui::BeginChild("##settings")) {
                DrawSettings(*selected);
            }
            ImGui::EndChild();
            ImGui::EndTable();
        }
    }
    ImGui::End();

    // Module callbacks can change the module list. Apply the toggle after drawing it.
    if (toggle) {
        const auto id = toggle->module->GetId();
        try {
            toggle->module->SetEnabled(toggle->enabled);
            toggle_error_.clear();
        } catch (const std::exception& error) {
            toggle_error_ = "Could not change " + id + ": " + error.what();
        } catch (...) {
            toggle_error_ = "Could not change " + id;
        }
    }
}

}  // namespace epsilon::render::gui
