#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "epsilon/core/config/config_manager.h"
#include "epsilon/core/config/i18n.h"
#include "epsilon/core/module/module_manager.h"

namespace {

struct FrameEvent : epsilon::Event<FrameEvent> {
    std::uint64_t frame_number = 0;
    bool should_sample = false;
};

class FrameSampler final : public epsilon::Module {
public:
    FrameSampler() : Module("frame sampler", "diagnostics") {}

private:
    void BindListeners() override
    {
        Listen<FrameEvent>([this](FrameEvent& frame) {
            frame.should_sample = frame.frame_number % interval_.Get() == 0;
        });
    }

    epsilon::Setting<std::uint64_t>& interval_ =
        RegisterSetting<std::uint64_t>("interval", 2, 1, 60, 1);
};

}  // namespace

int main(int argc, char* argv[])
{
    try {
        epsilon::ModuleManager modules;
        auto& sampler = modules.Add<FrameSampler>();
        if (argc > 1) {
            epsilon::ConfigManager config(modules, argv[1]);
            config.LoadActiveProfile();
            sampler.SetEnabled(true);
            config.SaveProfile(config.GetActiveProfile());
        } else {
            sampler.SetEnabled(true);
        }

        epsilon::I18n i18n([](std::string_view language) -> std::string {
            if (language == "en_us") {
                return R"({"demo":{"sampled":"Sampled frame %s"}})";
            }
            throw std::runtime_error("Unknown language resource");
        });
        i18n.LoadLanguage("en_us");

        for (std::uint64_t number = 1; number <= 4; ++number) {
            FrameEvent frame;
            frame.frame_number = number;
            frame.Post();
            if (frame.should_sample) {
                const auto text = std::to_string(number);
                const std::array<std::string_view, 1> args{text};
                std::cout << i18n.Translate("demo.sampled", args) << '\n';
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
