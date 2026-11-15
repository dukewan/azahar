// 游典: what a second of frames cost the Vulkan renderer, counted — logged once a second while the
// file /storage/emulated/0/youdian-romtest/stats is there (tool/romtest), nothing otherwise.
#pragma once

#include <atomic>
#include <unistd.h>

namespace YdStats {
#define YD_STATS(X)                                                                                \
    X(frames) X(passes) X(draws) X(flushes) X(finishes) X(copies) X(blits) X(ds_blits)             \
    X(ds_converts) X(depth_to_buffer) X(uploads) X(downloads) X(reinterprets) X(clears)            \
    X(clear_passes) X(pipelines) X(scale_blits) X(resolves) X(flush_regions) X(shadow_draws)          \
    X(finish_us) X(download_logs) X(begin_after_end) X(begin_fb) X(begin_rp) X(begin_area) X(begin_other) X(upload_logs) X(validate_logs) X(game_frames) X(cmdlists) X(frame_caps)
#define X(name) inline std::atomic<unsigned> name{0};
YD_STATS(X)
#undef X
inline bool enabled = false;
/// The Vulkan device was lost (the driver's own fault or ours): nothing more is given to it, and
/// retro_run says so once (citra_libretro.cpp).
inline std::atomic<bool> device_lost{false};
/// An experiment switched on by a file of that name in youdian-romtest/ (looked for once).
#define YD_FLAG(name)                                                                              \
    ([] {                                                                                          \
        static const bool on = access("/storage/emulated/0/youdian-romtest/" name, F_OK) == 0;     \
        return on;                                                                                 \
    }())
} // namespace YdStats
#define YD_ADD(name, n) (void)YdStats::name.fetch_add((n), std::memory_order_relaxed)
#define YD_COUNT(name) (void)YdStats::name.fetch_add(1, std::memory_order_relaxed)
