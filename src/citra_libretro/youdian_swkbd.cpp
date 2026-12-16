// 游典: a game's on-screen keyboard (swkbd) asked of the player, which shows Android's. Before, the default applet
// answered at once with the console's user name, and every character a game let you name was 「AZAHAR」.
//
// Only once the frontend says it can (youdian_swkbd_enable); any other frontend gets the default's answer.
// The three calls are made between two retro_run()s or from another thread: all that's shared is under `mutex`.

#include <atomic>
#include <mutex>
#include <string>
#include <cstring>

#include "citra_libretro/youdian_swkbd.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/frontend/applets/swkbd.h"
#include "core/hle/service/cfg/cfg.h"
#include "libretro.h"

namespace {

std::mutex mutex;
std::atomic<bool> enabled{false};
int serial = 0;      // of the request there is, or was last
bool pending = false;
std::string request; // its fields, \x1f between them
std::string error;   // what the game said of the last text, for the next request

class AskedKeyboard final : public Frontend::SoftwareKeyboard {
public:
    void Execute(const Frontend::KeyboardConfig& config_) override {
        SoftwareKeyboard::Execute(config_);
        if (!enabled) {
            auto cfg = Service::CFG::GetModule(Core::System::GetInstance());
            Finalize(Common::UTF16ToUTF8(cfg->GetUsername()), static_cast<u8>(config.button_config) % 3);
            return;
        }
        const auto& f = config.filters;
        const int filters = (f.prevent_digit ? 1 : 0) | (f.prevent_at ? 2 : 0) | (f.prevent_percent ? 4 : 0) |
                            (f.prevent_backslash ? 8 : 0);
        std::string out;
        const auto add = [&out](std::string field) {
            for (char& c : field) {
                if (c == '\x1f') {
                    c = ' ';
                }
            }
            out += '\x1f';
            out += field;
        };
        add(std::to_string(static_cast<int>(config.type)));
        add(std::to_string(static_cast<int>(config.button_config)));
        add(std::to_string(static_cast<int>(config.accept_mode)));
        add(config.multiline_mode ? "1" : "0");
        add(std::to_string(config.max_text_length));
        add(std::to_string(config.max_digits));
        add(std::to_string(filters));
        add(config.hint_text);
        for (std::size_t i = 0; i < 3; i++) {
            add(i < config.button_text.size() ? config.button_text[i] : "");
        }
        std::lock_guard lock{mutex};
        add(error);
        error.clear();
        serial++;
        request = std::to_string(serial) + out;
        pending = true;
    }

    void ShowError(const std::string& text) override {
        std::lock_guard lock{mutex};
        error = text;
    }
};

std::shared_ptr<AskedKeyboard> keyboard;

} // namespace

void YoudianKeyboard::Register(Core::System& system) {
    keyboard = std::make_shared<AskedKeyboard>();
    {
        std::lock_guard lock{mutex};
        pending = false;
        error.clear();
    }
    system.RegisterSoftwareKeyboard(keyboard);
}

extern "C" RETRO_API void youdian_swkbd_enable(bool on) {
    enabled = on;
}

/// The request waiting, its number (> 0), its fields into [out]; 0 for none.
extern "C" RETRO_API int youdian_swkbd_poll(char* out, int size) {
    std::lock_guard lock{mutex};
    if (!pending || size <= 0) {
        return 0;
    }
    std::strncpy(out, request.c_str(), static_cast<std::size_t>(size) - 1);
    out[size - 1] = 0;
    return serial;
}

/// The member's answer: the text (UTF-8) and the button, from the left. 0 taken, else Frontend::ValidationError's
/// number (asked still); -1 nothing's asked.
extern "C" RETRO_API int youdian_swkbd_submit(const char* text, int button) {
    {
        std::lock_guard lock{mutex};
        if (!pending || !keyboard) {
            return -1;
        }
    }
    const auto result = keyboard->Finalize(text ? text : "", static_cast<u8>(button));
    if (result == Frontend::ValidationError::None) {
        std::lock_guard lock{mutex};
        pending = false;
    }
    return static_cast<int>(result);
}
