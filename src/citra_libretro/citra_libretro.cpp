#include <atomic>
#include <cstdlib>
// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "common/yd_stats.h"
#include <chrono>
#include <list>
#include <numeric>
#include <vector>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef ENABLE_OPENGL
#include "glad/glad.h"
#include "video_core/renderer_opengl/gl_vars.h"
#endif
#include "libretro.h"

#include "audio_core/libretro_input.h"
#include "audio_core/libretro_sink.h"
#include "video_core/gpu.h"
#ifdef ENABLE_OPENGL
#include "video_core/renderer_opengl/renderer_opengl.h"
#endif
#ifdef ENABLE_VULKAN
#include "citra_libretro/libretro_vk.h"
#endif
#include "video_core/renderer_software/renderer_software.h"
#include "video_core/video_core.h"

#include "citra_libretro/citra_libretro.h"
#include "citra_libretro/core_settings.h"
#include "citra_libretro/environment.h"
#include "citra_libretro/input/input_factory.h"
#include "citra_libretro/youdian_swkbd.h"

#include "common/arch.h"
#if CITRA_ARCH(x86_64)
#include "common/x64/cpu_detect.h"
#endif
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "common/logging/filter.h"
#include "common/settings.h"
#include "common/string_util.h"
#include "core/core.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/image_interface.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/memory.h"
#include "core/hle/kernel/process.h"
#include "core/file_sys/bundled_mods.h"
#include "core/loader/loader.h"
#include "core/loader/ncch.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include <cctype>
#include "core/memory.h"

#ifdef HAVE_LIBRETRO_VFS
#include <streams/file_stream_transforms.h>
#endif

class CitraLibRetro {
public:
    // Warnings and errors only: at Debug every message was formatted first and dropped by the
    // frontend after (several a frame in some games).
    CitraLibRetro() : log_filter(Common::Log::Level::Warning) {}

    Common::Log::Filter log_filter;
    std::unique_ptr<EmuWindow_LibRetro> emu_window;
    bool game_loaded = false;
    bool first_run_loop = true;
    // The game's own CPU stopped on an error (an undefined instruction, a jump to nowhere): said
    // once, then the last frame stays — it had gone on, a register dump logged every frame.
    bool game_crashed = false;
    struct retro_hw_render_callback hw_render{};
};

CitraLibRetro* emu_instance;

void retro_init() {
    emu_instance = new CitraLibRetro();
    Common::Log::LibRetroStart(LibRetro::GetLoggingBackend());
    Common::Log::SetGlobalFilter(emu_instance->log_filter);

    LOG_DEBUG(Frontend, "Initializing core...");

    // Set up LLE cores
    for (const auto& service_module : Service::service_module_map) {
        Settings::values.lle_modules.emplace(service_module.name, false);
    }

    // Setup default, stub handlers for HLE applets
    Frontend::RegisterDefaultApplets(Core::System::GetInstance());
    YoudianKeyboard::Register(Core::System::GetInstance());

    // Register generic image interface
    Core::System::GetInstance().RegisterImageInterface(
        std::make_shared<Frontend::ImageInterface>());

    LibRetro::Input::Init();
}

void retro_deinit() {
    LOG_DEBUG(Frontend, "Shutting down core...");
    if (Core::System::GetInstance().IsPoweredOn()) {
        Core::System::GetInstance().Shutdown();
    }

    LibRetro::Input::Shutdown();

    delete emu_instance;

    Common::Log::Stop();
}

unsigned retro_api_version() {
    return RETRO_API_VERSION;
}

/**
 * Updates Citra's settings with Libretro's.
 */
static void UpdateSettings() {
    LibRetro::ParseCoreOptions();

    struct retro_input_descriptor desc[] = {
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "Left"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "Up"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "Down"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "Right"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X, "X"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y, "Y"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "B"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "A"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, "L"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2, "ZL"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, "R"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2, "ZR"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "Select"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3, "Home/Swap screens"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3, "Touch Screen Touch"},
        {0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X,
         "Circle Pad X"},
        {0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y,
         "Circle Pad Y"},
        {0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X,
         "C-Stick / Pointer X"},
        {0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y,
         "C-Stick / Pointer Y"},
        {0, 0},
    };

    LibRetro::SetInputDescriptors(desc);

    Settings::values.current_input_profile.touch_device = "engine:emu_window";

    // Hardcode buttons to bind to libretro - it is entirely redundant to have
    //  two methods of rebinding controls.
    // Citra: A = RETRO_DEVICE_ID_JOYPAD_A (8)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::A] =
        "button:8,joystick:0,engine:libretro";
    // Citra: B = RETRO_DEVICE_ID_JOYPAD_B (0)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::B] =
        "button:0,joystick:0,engine:libretro";
    // Citra: X = RETRO_DEVICE_ID_JOYPAD_X (9)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::X] =
        "button:9,joystick:0,engine:libretro";
    // Citra: Y = RETRO_DEVICE_ID_JOYPAD_Y (1)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::Y] =
        "button:1,joystick:0,engine:libretro";
    // Citra: UP = RETRO_DEVICE_ID_JOYPAD_UP (4)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::Up] =
        "button:4,joystick:0,engine:libretro";
    // Citra: DOWN = RETRO_DEVICE_ID_JOYPAD_DOWN (5)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::Down] =
        "button:5,joystick:0,engine:libretro";
    // Citra: LEFT = RETRO_DEVICE_ID_JOYPAD_LEFT (6)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::Left] =
        "button:6,joystick:0,engine:libretro";
    // Citra: RIGHT = RETRO_DEVICE_ID_JOYPAD_RIGHT (7)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::Right] =
        "button:7,joystick:0,engine:libretro";
    // Citra: L = RETRO_DEVICE_ID_JOYPAD_L (10)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::L] =
        "button:10,joystick:0,engine:libretro";
    // Citra: R = RETRO_DEVICE_ID_JOYPAD_R (11)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::R] =
        "button:11,joystick:0,engine:libretro";
    // Citra: START = RETRO_DEVICE_ID_JOYPAD_START (3)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::Start] =
        "button:3,joystick:0,engine:libretro";
    // Citra: SELECT = RETRO_DEVICE_ID_JOYPAD_SELECT (2)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::Select] =
        "button:2,joystick:0,engine:libretro";
    // Citra: ZL = RETRO_DEVICE_ID_JOYPAD_L2 (12)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::ZL] =
        "button:12,joystick:0,engine:libretro";
    // Citra: ZR = RETRO_DEVICE_ID_JOYPAD_R2 (13)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::ZR] =
        "button:13,joystick:0,engine:libretro";
    // Citra: HOME = RETRO_DEVICE_ID_JOYPAD_L3 (as per above bindings) (14)
    Settings::values.current_input_profile.buttons[Settings::NativeButton::Values::Home] =
        "button:14,joystick:0,engine:libretro";

    // Circle Pad
    Settings::values.current_input_profile.analogs[0] = "axis:0,joystick:0,engine:libretro";
    // C-Stick
    if (LibRetro::settings.analog_function != LibRetro::CStickFunction::Touchscreen) {
        Settings::values.current_input_profile.analogs[1] = "axis:1,joystick:0,engine:libretro";
    } else {
        Settings::values.current_input_profile.analogs[1] = "";
    }

    if (!emu_instance->emu_window) {
        emu_instance->emu_window = std::make_unique<EmuWindow_LibRetro>();
    }

    // Update the framebuffer sizing.
    emu_instance->emu_window->UpdateLayout();

    Core::System::GetInstance().ApplySettings();
}

/**
 * libretro callback; Called every game tick.
 */
static uint64_t memory_layout_key();
static void setup_memory_maps();
static uint64_t published_layout;

#ifndef ANDROID // (this fork builds no software renderer on Android; the lab runs on a computer)
namespace SwRenderer {
extern std::atomic<bool> youdian_skip_draw;
}
#endif
// The trophy lab (tool/trophies/gba_lab.py) turns drawing off while it runs a game for its memory and on for
// the frames it takes a picture of (see sw_rasterizer.cpp). A player never calls it.
extern "C" RETRO_API void youdian_lab_draw([[maybe_unused]] bool on) {
#ifndef ANDROID
    SwRenderer::youdian_skip_draw.store(!on, std::memory_order_relaxed);
#endif
}

void retro_run() {
    if (!emu_instance->game_loaded) {
        // Game failed to load (e.g. encrypted ROM, bad path).
        // Present an empty frame so RetroArch doesn't hang.
        LibRetro::PollInput();
        LibRetro::UploadVideoFrame(nullptr, 0, 0, 0);
        return;
    }

    if (emu_instance->game_crashed) {
        LibRetro::PollInput();
        LibRetro::UploadVideoFrame(nullptr, 0, 0, 0);
        return;
    }

    // (游典) A built-in mod's notice (left out: made for another version of the game, or its patch
    // overlaps another chosen one; a save state's code left as it was), from the boot or a state load
    if (const std::string notice = FileSys::BundledMods::TakeNotice(); !notice.empty()) {
        LOG_WARNING(Frontend, "Built-in mods: {}", notice);
        LibRetro::DisplayMessage(notice.c_str());
    }

    // Check to see if we actually have any config updates to process.
    if (LibRetro::HasUpdatedConfig()) {
        LibRetro::ParseCoreOptions();
        Core::System::GetInstance().ApplySettings();
        emu_instance->emu_window->UpdateLayout();
    }

    // Poll microphone input from the frontend and buffer it for the emulator
    // This must be done from the main thread as LibRetro's mic interface is not thread-safe
    if (auto* mic_input = AudioCore::GetLibRetroInput()) {
        mic_input->PollMicrophone();
    }

    // Check if the screen swap button is pressed
    static bool screen_swap_button_state = false;
    static bool screens_swapped = false;
    bool screen_swap_btn =
        !!LibRetro::CheckInput(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3);
    if (screen_swap_btn != screen_swap_button_state) {
        if (LibRetro::settings.swap_screen_mode == "Toggle") {
            if (!screen_swap_button_state)
                screens_swapped = !screens_swapped;

            if (screens_swapped)
                Settings::values.swap_screen =
                    LibRetro::FetchVariable("citra_swap_screen", "Top") != "Bottom";
            else
                Settings::values.swap_screen =
                    LibRetro::FetchVariable("citra_swap_screen", "Top") == "Bottom";
        } else {
            if (screen_swap_btn)
                Settings::values.swap_screen =
                    LibRetro::FetchVariable("citra_swap_screen", "Top") != "Bottom";
            else
                Settings::values.swap_screen =
                    LibRetro::FetchVariable("citra_swap_screen", "Top") == "Bottom";
        }

        Core::System::GetInstance().ApplySettings();

        // Update the framebuffer sizing.
        emu_instance->emu_window->UpdateLayout();

        screen_swap_button_state = screen_swap_btn;
    }

#ifdef ENABLE_OPENGL
    if (Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::OpenGL) {
        // We can't assume that the frontend has been nice and preserved all OpenGL settings. Reset.
        auto last_state = OpenGL::OpenGLState::GetCurState();
        ResetGLState();
        last_state.Apply();
    }
#endif

    // The game's memory again where its layout changed (see setup_memory_maps).
    if (memory_layout_key() != published_layout)
        setup_memory_maps();

    // Run only-once operations
    if (emu_instance->first_run_loop) {
        emu_instance->first_run_loop = false;
        Core::System::GetInstance().RegisterCoreLoopThreadId();
    }

    // A game that never gets to a frame (running bytes that aren't code, round and round) is given
    // up on: back to the frontend after 4 s without one, and said to have stopped after five such in
    // a row — it had kept the frontend inside retro_run for good, a black screen that took no button.
    if (YdStats::device_lost.load() && !emu_instance->game_crashed) {
        emu_instance->game_crashed = true;
        LibRetro::DisplayMessage("Fatal Error: the graphics driver stopped (device lost)");
        LibRetro::UploadVideoFrame(nullptr, 0, 0, 0);
        return;
    }
    const auto run_started = std::chrono::steady_clock::now();
    static int runs_without_frame = 0;
    // (游典) This fork shows an image only when the game has made one (a 30 fps game: every other
    // VBlank; a still screen: none): a run that has gone on for more than two VBlanks of the game's
    // time without one ends with the last frame again, so the frontend keeps getting sound and input
    // turns, and a still screen isn't taken for a game that stopped.
    const s64 ticks_started = Core::System::GetInstance().CoreTiming().GetGlobalTicks();
    while (!emu_instance->emu_window->HasSubmittedFrame()) {
        if (Core::System::GetInstance().CoreTiming().GetGlobalTicks() - ticks_started >
            static_cast<s64>(VideoCore::FRAME_TICKS * 22 / 10)) {
            runs_without_frame = 0;
            LibRetro::UploadVideoFrame(nullptr, 0, 0, 0);
            return;
        }
        if (std::chrono::steady_clock::now() - run_started > std::chrono::seconds(4)) {
            if (++runs_without_frame >= 5) {
                emu_instance->game_crashed = true;
                LibRetro::DisplayMessage("Fatal Error: the game stopped responding");
            }
            LibRetro::UploadVideoFrame(nullptr, 0, 0, 0);
            return;
        }
        auto result = Core::System::GetInstance().RunLoop();
#ifdef ENABLE_VULKAN
        // A Vulkan frame composed on the renderer's own thread is handed over here
        Vulkan::DeliverPendingLibRetroFrame();
#endif

        if (result != Core::System::ResultStatus::Success) {
            std::string errorContent = Core::System::GetInstance().GetStatusDetails();
            std::string msg;

            switch (result) {
            case Core::System::ResultStatus::ErrorSystemFiles:
                msg = "Azahar was unable to locate a 3DS system archive: " + errorContent;
                break;
            case Core::System::ResultStatus::ErrorShaderCacheCrash:
                // There is no way to ask the user, so the emulation continues.
                msg = "Azahar closed unexpectedly the last time it built the Vulkan shader cache "
                      "of the current title. "
                      "If it crashes again, reset the shader cache by deleting the files "
                      "starting with " +
                      errorContent + " in the transferable and pipeline folders in " +
                      FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir) + "vulkan";
                break;
            case Core::System::ResultStatus::ErrorCoreExceptionRaised:
                msg = "Fatal Error: the game crashed (CPU exception)";
                emu_instance->game_crashed = true;
                break;
            default:
                msg = "Fatal Error encountered (" + std::to_string(static_cast<int>(result)) +
                      "): " + errorContent;
                break;
            }

            LibRetro::DisplayMessage(msg.c_str());
            if (emu_instance->game_crashed) {
                LibRetro::UploadVideoFrame(nullptr, 0, 0, 0);
                return;
            }
        }
    }
    runs_without_frame = 0;
}

// The game's memory for whoever reads it (游典's trophies: native/ydcheevos reads a 3DS by virtual address):
// every mapped block of the process' image (code, .data, .bss), heap and linear heaps, at its virtual address,
// select 0 — the blocks are seldom a power of two or aligned to one (a linear heap block skipped by an alignment
// rule left a game's data out). Published again whenever the layout changes: a game maps its heap after it
// starts, so the map given at loading had only the stack and VRAM.
static uint64_t memory_layout_key() {
    auto process = Core::System::GetInstance().Kernel().GetCurrentProcess();
    if (!process)
        return 0;
    uint64_t key = 1469598103934665603ULL;
    for (const auto& [addr, vma] : process->vm_manager.vma_map) {
        if (vma.type != Kernel::VMAType::BackingMemory)
            continue;
        key = (key ^ vma.base) * 1099511628211ULL;
        key = (key ^ vma.size) * 1099511628211ULL;
    }
    return key;
}


static void setup_memory_maps() {
    auto process = Core::System::GetInstance().Kernel().GetCurrentProcess();
    if (!process)
        return;

    std::vector<retro_memory_descriptor> descs;

    for (const auto& [addr, vma] : process->vm_manager.vma_map) {
        if (vma.type != Kernel::VMAType::BackingMemory)
            continue;
        if (vma.size == 0 || !vma.backing_memory)
            continue;

        uint64_t flags = 0;
        if ((vma.base >= Memory::PROCESS_IMAGE_VADDR && vma.base < Memory::PROCESS_IMAGE_VADDR_END) ||
            (vma.base >= Memory::HEAP_VADDR && vma.base < Memory::HEAP_VADDR_END) ||
            (vma.base >= Memory::LINEAR_HEAP_VADDR && vma.base < Memory::LINEAR_HEAP_VADDR_END) ||
            (vma.base >= Memory::NEW_LINEAR_HEAP_VADDR && vma.base < Memory::NEW_LINEAR_HEAP_VADDR_END)) {
            flags = RETRO_MEMDESC_SYSTEM_RAM;
        } else if (vma.base >= Memory::VRAM_VADDR && vma.base < Memory::VRAM_VADDR_END) {
            flags = RETRO_MEMDESC_VIDEO_RAM;
        } else {
            continue;
        }

        // A block right after the last one, in virtual and in host memory alike, is one block.
        if (!descs.empty()) {
            auto& last = descs.back();
            if (last.flags == flags && last.start + last.len == vma.base &&
                static_cast<u8*>(last.ptr) + last.len == vma.backing_memory.GetPtr()) {
                last.len += vma.size;
                continue;
            }
        }

        retro_memory_descriptor desc = {};
        desc.flags = flags;
        desc.ptr = const_cast<u8*>(vma.backing_memory.GetPtr());
        desc.start = vma.base;
        desc.len = vma.size;
        descs.push_back(desc);
    }

    published_layout = memory_layout_key();
    if (!descs.empty()) {
        retro_memory_map map = {descs.data(), static_cast<unsigned>(descs.size())};
        LibRetro::SetMemoryMaps(&map);
    }
}

static bool do_load_game() {
    const Core::System::ResultStatus load_result{
        Core::System::GetInstance().Load(*emu_instance->emu_window, LibRetro::settings.file_path)};

    switch (load_result) {
    case Core::System::ResultStatus::Success:
        break; // Expected case
    case Core::System::ResultStatus::ErrorGetLoader:
        LibRetro::DisplayMessage("Failed to obtain loader for specified ROM!");
        return false;
    case Core::System::ResultStatus::ErrorLoader:
        LibRetro::DisplayMessage("Failed to load ROM!");
        return false;
    case Core::System::ResultStatus::ErrorLoader_ErrorEncrypted:
        LibRetro::DisplayMessage("The game that you are trying to load must be decrypted before "
                                 "being used with Azahar.");
        return false;
    case Core::System::ResultStatus::ErrorLoader_ErrorInvalidFormat:
        LibRetro::DisplayMessage("Error while loading ROM: The ROM format is not supported.");
        return false;
    case Core::System::ResultStatus::ErrorLoader_ErrorGbaTitle:
        LibRetro::DisplayMessage(
            "Error loading the specified application as it is GBA Virtual Console");
        return false;
    case Core::System::ResultStatus::ErrorNotInitialized:
        LibRetro::DisplayMessage("CPUCore not initialized");
        return false;
    case Core::System::ResultStatus::ErrorSystemMode:
        LibRetro::DisplayMessage("Failed to determine system mode!");
        return false;
    default:
        LibRetro::DisplayMessage(
            ("Unknown error: " + std::to_string(static_cast<int>(load_result))).c_str());
        return false;
    }

    u64 program_id{};
    Core::System::GetInstance().GetAppLoader().ReadProgramId(program_id);
    Core::System::GetInstance().GPU().ApplyPerProgramSettings(program_id);

    // 游典: games a 3DS runs at 30 a second only because its GPU needs two refreshes for a frame —
    // they neither wait for the screen nor ask for it twice in a refresh, so here they drew 60 a
    // second at twice the work (Luigi's Mansion 2 on an Adreno 740 at 4x: 8 a second for it). Their
    // render thread is held back after each command list as Azahar's own setting does it
    // (delay_game_render_thread_us), by what brings them to the console's rate.
    {
        static const std::pair<u64, u16> render_delays[] = {
            // (0004000000055D00 / 55E00 had been listed here as Luigi's Mansion 2: they are Pokémon X
            // and Y, which then made 8 frames a second in Lumiose City, slow motion — QQ群 12-02, RP Duo.)
            {0x0004000000076400, 6000}, // Luigi's Mansion 2 (JPN)
            {0x0004000000055F00, 6000}, // Luigi's Mansion: Dark Moon (USA)
            {0x0004000000076500, 6000}, // Luigi's Mansion 2 (EUR)
            {0x00040000000CFF00, 6000}, // Luigi's Mansion: Dark Moon (KOR)
            {0x00040000000D0000, 6000}, // 路易吉洋樓2 (TWN), the one 汉化 builds start from
        };
        u16 delay = 0;
        for (const auto& [id, us] : render_delays) {
            if (id == program_id) delay = us;
        }
        Settings::values.delay_game_render_thread_us = delay;
        LOG_WARNING(Frontend, "program {:016X}, render thread delay {} us", program_id, delay);
    }

    // (游典) This build reads its cheat file again at retro_cheat_reset: said to the frontend by a file
    {
        const std::string cheats_dir = FileUtil::GetUserPath(FileUtil::UserPath::CheatsDir);
        FileUtil::CreateFullPath(cheats_dir);
        FileUtil::WriteStringToFile(true, cheats_dir + ".live", "1");
    }

    if (Settings::values.use_disk_shader_cache) {
        Core::System::GetInstance().GPU().Renderer().Rasterizer()->LoadDefaultDiskResources(
            false, nullptr);
    }

    setup_memory_maps();

    return true;
}

#ifdef ENABLE_OPENGL
static void* load_opengl_func(const char* name) {
    return (void*)emu_instance->hw_render.get_proc_address(name);
}
#endif

static void context_reset() {
    LOG_DEBUG(Frontend, "context_reset");

    switch (Settings::values.graphics_api.GetValue()) {
#ifdef ENABLE_OPENGL
    case Settings::GraphicsAPI::OpenGL:
#if defined(USING_GLES)
        Settings::values.use_gles = true;
        // Set the global GLES flag immediately to ensure any shader compilation
        // that happens before the Driver is created uses the correct version
        OpenGL::GLES = true;
#else
        Settings::values.use_gles = false;
        OpenGL::GLES = false;
#endif
        // Check to see if the frontend provides us with OpenGL symbols
        if (emu_instance->hw_render.get_proc_address != nullptr) {
            bool loaded = Settings::values.use_gles
                              ? gladLoadGLES2Loader((GLADloadproc)load_opengl_func)
                              : gladLoadGLLoader((GLADloadproc)load_opengl_func);

            if (!loaded) {
                LOG_CRITICAL(Frontend, "Glad failed to load (frontend-provided symbols)!");
                return;
            }
        } else {
            // Else, try to load them on our own
            if (!gladLoadGL()) {
                LOG_CRITICAL(Frontend, "Glad failed to load (internal symbols)!");
                return;
            }
        }
        break;
#endif
#ifdef ENABLE_VULKAN
    case Settings::GraphicsAPI::Vulkan:
        LibRetro::VulkanResetContext();
        break;
#endif
    default:
        // software renderer never gets here
        break;
    }

    emu_instance->emu_window->CreateContext();

    if (!emu_instance->game_loaded) {
        emu_instance->game_loaded = do_load_game();
    } else {
        // Game is already loaded, just recreate the renderer for the new GL context
        if (Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::OpenGL) {
            Core::System::GetInstance().GPU().RecreateRenderer(*emu_instance->emu_window, nullptr);
        }
    }
}

static void context_destroy() {
    LOG_DEBUG(Frontend, "context_destroy");
    if (emu_instance->game_loaded &&
        Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::OpenGL) {
        // Release the renderer's OpenGL resources
        Core::System::GetInstance().GPU().ReleaseRenderer();
    }
    emu_instance->emu_window->DestroyContext();
}

void retro_reset() {
    LOG_DEBUG(Frontend, "retro_reset");
    Core::System::GetInstance().Shutdown();
    emu_instance->game_loaded = do_load_game();
    emu_instance->first_run_loop = true;
    emu_instance->game_crashed = false;
    YdStats::device_lost = false;
}

/**
 * libretro callback; Called when a game is to be loaded.
 */

// —— 游典: installing .cia files ————————————————————————————————————————————————————————————————
static bool YdIsCia(const std::string& path) {
    std::string lower = path;
    for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower.ends_with(".cia") || lower.ends_with(".zcia");
}

static bool YdInstalled(u64 tid) {
    return FileUtil::Exists(Service::AM::GetTitleContentPath(Service::FS::MediaType::SDMC, tid));
}

/// Installs [path] unless that title is installed already: false when it couldn't be (said).
static bool YdInstallOne(const std::string& path, u64 tid, bool required) {
    if (YdInstalled(tid)) {
        return true;
    }
    bool compressed = false, bundle = false;
    auto check = Service::AM::CheckCIAToInstall(path, compressed, bundle);
    if (check == Service::AM::InstallStatus::ErrorEncrypted) {
        LOG_ERROR(Frontend, "youdian: {} is an encrypted CIA", path);
        if (required) LibRetro::DisplayMessage("This CIA is encrypted: decrypt it before use with Azahar.");
        return false;
    }
    LOG_INFO(Frontend, "youdian: installing {} ({:016X})", path, tid);
    auto result = Service::AM::InstallCIA(path);
    if (result != Service::AM::InstallStatus::Success) {
        LOG_ERROR(Frontend, "youdian: installing {} failed ({})", path, static_cast<u32>(result));
        if (required) {
            LibRetro::DisplayMessage(result == Service::AM::InstallStatus::ErrorEncrypted
                                         ? "This CIA is encrypted: decrypt it before use with Azahar."
                                         : "Failed to install the CIA.");
        }
        return false;
    }
    LOG_INFO(Frontend, "youdian: installed {:016X}", tid);
    return true;
}

static bool YoudianInstallCias(std::string& file_path) {
    const std::string original = file_path;
    u64 tid = 0;
    if (YdIsCia(file_path)) {
        auto infos = Service::AM::GetCIAInfos(file_path);
        if (infos.Failed()) {
            LibRetro::DisplayMessage("Failed to read the CIA.");
            return false;
        }
        tid = infos.Unwrap().first.tid;
        if (!YdInstallOne(file_path, tid, true)) {
            return false;
        }
        file_path = Service::AM::GetTitleContentPath(Service::FS::MediaType::SDMC, tid);
        LOG_INFO(Frontend, "youdian: booting the installed {:016X}: {}", tid, file_path);
    } else if (auto loader = Loader::GetLoader(file_path)) {
        if (loader->ReadProgramId(tid) != Loader::ResultStatus::Success) {
            return true;
        }
    }
    if (tid == 0) {
        return true;
    }
    // Its update (0004000E) and DLC (0004008C) .cia files in the same folder, installed once.
    const u32 low = static_cast<u32>(tid & 0xFFFFFFFF);
    // The edition whose data the game shares by its exheader, whose DLC is the game's too (Fire Emblem if's special
    // edition, 0012DE00: Birthright's 12DC, the DLC 0004008C 0012DC00).
    u64 ext = 0;
    if (auto game = Loader::GetLoader(file_path);
        !game || game->ReadExtdataId(ext) != Loader::ResultStatus::Success || ext > 0xFFFFFF) {
        ext = 0;
    }
    const u32 shared = ext ? static_cast<u32>(ext << 8) : low;
    const auto slash = original.find_last_of('/');
    if (slash == std::string::npos) {
        return true;
    }
    const std::string dir = original.substr(0, slash);
    FileUtil::FSTEntry entries;
    FileUtil::ScanDirectoryTree(dir, entries, 0);
    for (const auto& e : entries.children) {
        if (e.isDirectory || !YdIsCia(e.physicalName)) {
            continue;
        }
        auto infos = Service::AM::GetCIAInfos(e.physicalName);
        if (infos.Failed()) {
            continue;
        }
        const u64 other = infos.Unwrap().first.tid;
        const u32 high = static_cast<u32>(other >> 32);
        const u32 other_low = static_cast<u32>(other & 0xFFFFFFFF);
        if ((other_low == low && (high == 0x0004000E || high == 0x0004008C)) ||
            (other_low == shared && high == 0x0004008C)) {
            YdInstallOne(e.physicalName, other, false);
        }
    }
    return true;
}

bool retro_load_game(const struct retro_game_info* info) {
    LOG_INFO(Frontend, "Starting Azahar RetroArch game...");

#if CITRA_ARCH(x86_64) && CITRA_HAS_SSE42
    if (!Common::GetCPUCaps().sse4_2) {
        LOG_CRITICAL(Frontend, "This CPU does not support SSE4.2, which is required by this build");
        LibRetro::DisplayMessage(
            "This CPU does not support SSE4.2, which is required by this build");
        return false;
    }
#endif

    UpdateSettings();

    // If using HW rendering, don't actually load the game here. azahar wants
    // the graphics context ready and available before calling System::Load.
    LibRetro::settings.file_path = info->path;

    // 游典: a .cia (decrypted) installed onto the emulated SD card and the installed title booted; the
    // game's update and DLC .cia files beside it installed too. Encrypted ones refused, never decrypted.
    if (!YoudianInstallCias(LibRetro::settings.file_path)) {
        return false;
    }

    // Early validation: check that the ROM can be loaded before committing to
    // the HW renderer setup. Without this, failures (encrypted ROMs, bad files)
    // are only detected in context_reset after retro_load_game already returned
    // true, leaving the frontend stuck on a black screen.
    // GetLoader + LoadKernelMemoryMode only read ROM headers — no renderer needed.
    {
        auto loader = Loader::GetLoader(LibRetro::settings.file_path);
        if (!loader) {
            LibRetro::DisplayMessage("Failed to obtain loader for the specified ROM.");
            return false;
        }
        auto [memory_mode, result] = loader->LoadKernelMemoryMode();
        if (result != Loader::ResultStatus::Success) {
            switch (result) {
            case Loader::ResultStatus::ErrorEncrypted:
                LibRetro::DisplayMessage(
                    "This ROM is encrypted and must be decrypted before use with Azahar.");
                break;
            case Loader::ResultStatus::ErrorInvalidFormat:
                LibRetro::DisplayMessage("The ROM format is not supported.");
                break;
            case Loader::ResultStatus::ErrorGbaTitle:
                LibRetro::DisplayMessage("GBA Virtual Console titles are not supported.");
                break;
            default:
                LibRetro::DisplayMessage("Failed to load ROM metadata.");
                break;
            }
            return false;
        }
        // (游典) The built-in mods (rfandango's 60/120 FPS mods: <system>/azaharrf-mods/<TITLEID>/
        // <mod>/mod.ini + code.ips) chosen by citra_fps_mod, worked out here as the boot will (it
        // does it again, alike): a 120 FPS one runs the emulated display at 120 Hz, which the
        // frontend is told now — it reads retro_get_system_av_info right after this returns, and the
        // game itself is loaded only at context_reset. With Vulkan each of the 120 images is shown
        // (120 frames a second to the frontend, PresentWindow::RefreshPeriod 8.33 ms); with OpenGL
        // every second one, at 60, as the GPU presents with no display period known.
        {
            std::string mods_root = LibRetro::GetSystemDir();
            if (!mods_root.empty()) {
                if (!mods_root.ends_with("/"))
                    mods_root += "/";
                mods_root += "azaharrf-mods/";
            }
            FileSys::BundledMods::SetRoot(mods_root);
            u32 refresh = 1;
            if (auto* ncch = dynamic_cast<Loader::AppLoader_NCCH*>(loader.get())) {
                refresh = ncch->BundledModRefresh();
            }
            u32 shown = 1;
#ifdef ENABLE_VULKAN
            if (Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::Vulkan) {
                shown = refresh;
            }
            LibRetro::display_multiplier.store(shown, std::memory_order_relaxed);
#endif
            LOG_INFO(Frontend, "Built-in mods \"{}\" in {}: emulated display {} Hz, {} frames a second",
                     Settings::values.fps_mod.GetValue(), mods_root, 60 * refresh, 60 * shown);
        }

        // Stash the loader so System::Load can reuse it instead of re-opening
        Core::System::GetInstance().RegisterAppLoaderEarly(loader);
    }

    if (!LibRetro::SetPixelFormat(RETRO_PIXEL_FORMAT_XRGB8888)) {
        LibRetro::DisplayMessage("XRGB8888 is not supported.");
        return false;
    }

    emu_instance->emu_window->UpdateLayout();
    emu_instance->first_run_loop = true;

    switch (Settings::values.graphics_api.GetValue()) {
    case Settings::GraphicsAPI::OpenGL: {
#ifdef ENABLE_OPENGL
        LOG_INFO(Frontend, "Using OpenGL hw renderer");
        LibRetro::SetHWSharedContext();
#if defined(USING_GLES)
        emu_instance->hw_render.context_type = RETRO_HW_CONTEXT_OPENGLES3;
        emu_instance->hw_render.version_major = 3;
        emu_instance->hw_render.version_minor = 2;
#else
        emu_instance->hw_render.context_type = RETRO_HW_CONTEXT_OPENGL_CORE;
        emu_instance->hw_render.version_major = 4;
        emu_instance->hw_render.version_minor = 3;
#endif
        emu_instance->hw_render.context_reset = context_reset;
        emu_instance->hw_render.context_destroy = context_destroy;
        emu_instance->hw_render.cache_context = false;
        emu_instance->hw_render.bottom_left_origin = true;
        if (!LibRetro::SetHWRenderer(&emu_instance->hw_render)) {
            LibRetro::DisplayMessage("Failed to set HW renderer");
            return false;
        }
        LibRetro::SetFramebufferCallback(emu_instance->hw_render.get_current_framebuffer);
#endif
        break;
    }
    case Settings::GraphicsAPI::Vulkan: {
        // These braces are required (not only for consistency): vk_negotiation
        // below is declared with an initializer, so without an explicit scope
        // the following case label would jump past that initialization. MSVC
        // rejects that as error C2360 under /permissive- /WX.
#ifdef ENABLE_VULKAN
        LOG_INFO(Frontend, "Using Vulkan hw renderer");
        emu_instance->hw_render.context_type = RETRO_HW_CONTEXT_VULKAN;
        emu_instance->hw_render.version_major = VK_MAKE_VERSION(1, 1, 0);
        emu_instance->hw_render.version_minor = 0;
        emu_instance->hw_render.context_reset = context_reset;
        emu_instance->hw_render.context_destroy = context_destroy;
        emu_instance->hw_render.cache_context = true;
        if (!LibRetro::SetHWRenderer(&emu_instance->hw_render)) {
            LibRetro::DisplayMessage("Failed to set HW renderer");
            return false;
        }

        // Set up Vulkan context negotiation interface
        static const struct retro_hw_render_context_negotiation_interface_vulkan vk_negotiation = {
            RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN,
            RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN_VERSION,
            LibRetro::GetVulkanApplicationInfo,
            LibRetro::CreateVulkanDevice,
            nullptr, // destroy_device - not needed (frontend owns the device)
        };
        LibRetro::SetHWRenderContextNegotiationInterface((void**)&vk_negotiation);
#endif
        break;
    }
    case Settings::GraphicsAPI::Software: {
        emu_instance->emu_window->CreateContext();
        emu_instance->game_loaded = do_load_game();
        if (!emu_instance->game_loaded)
            return false;
        break;
    }
    }

    uint64_t quirks =
        RETRO_SERIALIZATION_QUIRK_CORE_VARIABLE_SIZE | RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE;
    LibRetro::SetSerializationQuirks(quirks);

    return true;
}

void retro_unload_game() {
    LOG_DEBUG(Frontend, "Unloading game...");
    Core::System::GetInstance().Shutdown();
}

unsigned retro_get_region() {
    return RETRO_REGION_NTSC;
}

bool retro_load_game_special(unsigned game_type, const struct retro_game_info* info,
                             size_t num_info) {
    return retro_load_game(info);
}

/// Drain any pending async kernel operations by running the emulation loop.
///
/// Savestates are unsafe to create while RunAsync operations (file I/O, network, etc.)
/// are in flight. The Qt frontend handles this by deferring serialization inside
/// System::RunLoop(): it sets a request flag via SendSignal(Signal::Save), and RunLoop
/// only performs the save when !kernel->AreAsyncOperationsPending() (see core.cpp).
///
/// The Qt frontend needs that indirection because its UI and emulation run on separate
/// threads. In libretro, the frontend calls API entry points (retro_run, retro_serialize,
/// etc.) sequentially, so we can call RunLoop() directly from here to drain pending ops,
/// then call SaveStateBuffer()/LoadStateBuffer() ourselves.
///
/// Note: RunLoop() can itself start new async operations (CPU executes HLE service calls),
/// so the pending count may not decrease monotonically. In practice games reach quiescent
/// points between frames; the 5-second timeout (matching RunLoop's existing handler)
/// covers the pathological case.
static bool DrainAsyncOperations(Core::System& system) {
    if (!system.KernelRunning() || !system.Kernel().AreAsyncOperationsPending()) {
        return true;
    }

    emu_instance->emu_window->suppressPresentation = true;
    auto start = std::chrono::steady_clock::now();

    while (system.Kernel().AreAsyncOperationsPending()) {
        if (std::chrono::steady_clock::now() - start > std::chrono::seconds(5)) {
            LOG_ERROR(Frontend, "Timed out waiting for async operations to complete");
            emu_instance->emu_window->suppressPresentation = false;
            return false;
        }
        auto result = system.RunLoop();
        if (result != Core::System::ResultStatus::Success) {
            emu_instance->emu_window->suppressPresentation = false;
            return false;
        }
    }

    emu_instance->emu_window->suppressPresentation = false;
    return true;
}

std::optional<std::vector<u8>> savestate = {};

size_t retro_serialize_size() {
    auto& system = Core::System::GetInstance();
    if (!system.IsPoweredOn())
        return 0;

    if (!DrainAsyncOperations(system)) {
        savestate.reset();
        return 0;
    }

    try {
        savestate = system.SaveStateBuffer();
        return savestate->size();
    } catch (const std::exception& e) {
        LOG_ERROR(Frontend, "Error saving state: {}", e.what());
        savestate.reset();
        return 0;
    }
}

bool retro_serialize(void* data, size_t size) {
    if (!savestate.has_value())
        return false;
    if (size < savestate->size())
        return false;
    memcpy(data, savestate->data(), savestate->size());
    savestate.reset();
    return true;
}

bool retro_unserialize(const void* data, size_t size) {
    auto& system = Core::System::GetInstance();
    if (!system.IsPoweredOn())
        return false;

    if (!DrainAsyncOperations(system)) {
        return false;
    }

    std::vector<u8> buffer(static_cast<const u8*>(data), static_cast<const u8*>(data) + size);
    try {
        return system.LoadStateBuffer(std::move(buffer));
    } catch (const std::exception& e) {
        LOG_ERROR(Frontend, "Error loading state: {}", e.what());
        return false;
    }
}

void* retro_get_memory_data(unsigned id) {
    // Memory is exposed via RETRO_ENVIRONMENT_SET_MEMORY_MAPS instead,
    // using virtual addresses for stable cheat/achievement support.
    return NULL;
}

size_t retro_get_memory_size(unsigned id) {
    return 0;
}

// (游典) The cheats are the core's own file (<user>/cheats/<title id>.txt, Gateway's format), which the
// frontend writes: asked to reset its cheats, the core reads that file again — a cheat switched in the
// frontend's menu is on or off from the next frame, not from the next start of the game. A game that is
// loaded leaves `.live` in the cheats folder, by which the frontend knows this build does so.
void retro_cheat_reset() {
    if (emu_instance && emu_instance->game_loaded) {
        Core::System::GetInstance().CheatEngine().ReloadCheatFile();
    }
}

void retro_cheat_set(unsigned index, bool enabled, const char* code) {}
