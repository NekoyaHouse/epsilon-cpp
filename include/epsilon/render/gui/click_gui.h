#pragma once

#include <string>

namespace epsilon {

class ModuleManager;

namespace render::gui {

class ClickGui {
public:
    explicit ClickGui(ModuleManager& modules) noexcept;

    // Call between ImGui::NewFrame() and ImGui::Render() on the module manager's thread.
    // The caller can pass its open state to show a close button and reopen the window.
    void Draw(bool* open = nullptr);

private:
    ModuleManager& modules_;
    std::string selected_module_id_;
    std::string toggle_error_;
};

}  // namespace render::gui
}  // namespace epsilon
