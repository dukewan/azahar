# 游典's changes to Azahar's libretro core

Branch `youdian`, on azahar-emu/azahar `master`. GPL-2.0-or-later, as Azahar. Built by
`tool/cores/build_azahar.sh` in the 游典 App's repository; the App's player (its own libretro
frontend) loads it as its 3DS core.

- `src/citra_libretro/libretro_vk.cpp` — `PresentWindow::Present` waits for the scheduler's worker
  before handing the image over: the frame's commands are on the queue by then. 游典's player copies
  the image for OpenGL ES inside its video callback, and got the frame before without this.
- `src/core/loader/ncch.cpp` — a ROM whose region lock was opened to several regions (translations,
  mostly) takes the region of its product code's last letter alone. The first region that had the
  system's language was taken before (USA for English): a Japanese game then looked for files of a
  language it never had (Majora's Mask 3D in Chinese crashed at start).
- `src/citra_libretro/citra_libretro.cpp` — a game whose CPU raises an exception is said once
  (`Fatal Error: the game crashed`) and the last frame stays; it had gone on, a register dump logged
  every frame. The log filter is Warning, not Debug.
- `src/common/error.cpp` — either `strerror_r` is taken (GNU's or XSI's), whatever the API level.
- `src/common/file_util.cpp` — `IOFile::WriteImpl` under libretro's VFS takes `rfwrite`'s count as it
  is (elements): divided by the element size again, every write of an object larger than a byte
  counted as failed, so the disk shader cache wrote its version, said it failed and was never kept.
- `src/citra_libretro/core_settings.cpp` — Vulkan pipelines are built asynchronously
  (`async_shader_compilation`): built in the frame that first needed them, Luigi's Mansion 2 stood
  still for 26 s on an Adreno 740.
- `src/citra_libretro/libretro_vk.cpp` — `CreateVulkanDevice` enables the extensions and features
  `Instance::CreateDevice` goes on to use (it only detects under libretro and takes whatever the GPU
  lists as enabled). With the handful enabled before, the renderer called into extensions the device
  didn't have: undefined, and an AYN Thor (Adreno 740) restarted under Luigi's Mansion 2.
- `src/core/memory.cpp`, `src/citra_libretro/citra_libretro.cpp` — unmapped accesses are logged 256
  times at most; a game that draws no frame for 5 × 4 s is given up on (`Fatal Error: the game stopped
  responding`) — it had kept the frontend inside `retro_run` for good.
- `externals/dynarmic` — a coprocessor instruction without a handler is a no-op, not an assert.
- `src/core/hle/service/gsp/gsp_gpu.cpp` — a game seen to ask for the top screen twice within one
  refresh (three refreshes of it) doesn't wait for the screen: from then on, once it has a frame
  waiting to be shown, its render thread sleeps until the next refresh before its next command list
  (and any game after 32 lists in a refresh). A 3DS holds such games back by how long its GPU takes;
  here a list is done at once, and Monster Hunter 3G submitted 35 lists a refresh where the console
  manages 5 — 43 a second at 4x on an Adreno 740, 15 in its opening film; 60 with this. Games that
  wait for the screen themselves never ask twice and are untouched (a first rule — more than 4 lists
  with a frame waiting — slowed Captain Toad and Crush 3D from 30 to 20).
- `src/citra_libretro/citra_libretro.cpp` — a table of games a 3DS runs at 30 only because its GPU
  needs two refreshes a frame (Luigi's Mansion 2): `delay_game_render_thread_us` for them, 6000.
  Without it Luigi's Mansion 2 drew 60 frames a second at twice the work, 8 a second at 4x; 28–40 with.
- `src/video_core/renderer_vulkan/vk_render_manager.cpp` — a render pass covers all its framebuffer
  has been drawn in so far, not the draw's own rectangle: a moved viewport began a new pass.
  `vk_rasterizer.cpp` — a draw that doesn't use the depth buffer (or the colour buffer) keeps the
  attachments of the pass before it while that pass is open on the same buffers. Together: Luigi's
  Mansion 2 from 82 render passes a frame to 10 (each pass a load and a store on a tiled GPU).
- `src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp`, `vk_pipeline_cache.cpp`,
  `vk_rasterizer.cpp` — a pipeline the driver refuses is logged and never bound (it ended the
  process: `createGraphicsPipelineUnique: ErrorUnknown` on an Adreno 750); its vertex shader is
  remembered and draws that would use it go through the software vertex shader.
- `src/citra_libretro/libretro_vk.cpp`, `citra_libretro.cpp` — a lost Vulkan device no longer ends
  the process: nothing more is submitted, waits are let go, and `retro_run` says
  `Fatal Error: the graphics driver stopped (device lost)` (游典 then opens that game with OpenGL ES).
- `src/common/yd_stats.h` and `YD_COUNT` / `YD_FLAG` where used — what a second of frames cost the
  Vulkan renderer (passes, draws, flushes, downloads, time waited for the GPU, command lists, game
  frames), logged while `/storage/emulated/0/youdian-romtest/stats` exists; nothing otherwise.
  Experiments by a file there: `split_passes`, `no_sticky`, `no_frame_cap`, `skip_shadow`,
  `skip_download`.

游典 sets `citra_shaders_accurate_mul=disabled` (Azahar's Android default; the core's own default is
enabled): with it Luigi's Mansion 2's vertex shaders took 1.5–6 s each to build on an Adreno 740.
- `src/core/hle/service/gsp/gsp_gpu.cpp` — such a game (one that doesn't wait for the screen) is held
  to a frame every two refreshes while the host can't keep up at one a refresh (a refresh taking over
  17.5 ms on the clock for 60 in a row), and tried at the full rate again after 20 s, 40 s, … 160 s:
  what a 3DS's GPU does to it. Ace Attorney 5's 3D scenes at 4x on an Adreno 740: 45 a second of
  emulation at 60 game frames, full speed at 30.

Sources: this branch at github.com/dukewan/azahar (branch `youdian`); its dynarmic change at
github.com/dukewan/dynarmic (branch `youdian`), which `.gitmodules` points at — clone with
`git clone --recursive -b youdian https://github.com/dukewan/azahar.git`.

## The system font holds Chinese (2026-11-15)

Azahar's stand-in for the console's shared font (externals/open_source_archives, from
B3n30/citra_system_archives) lists only the Japanese font's characters, so 汉化 games drawn with the
system font showed boxes for simplified characters (交叉领域 「黄?寺家」 for 黄龙寺家). Regenerated with every
GB2312 character and Big5 level 1 added (11,587 glyphs, drawn from GNU Unifont as before), and the widths
of 293 glyphs drawn wider than their recorded width (the full-width comma, brackets…) corrected. The font
is 4.8 MB, so APT's shared font memory is 5 MB (the console's is 3272 KB). The CHN/KOR/TWN requests
(Luigi's Mansion 2 汉化) get it too. To regenerate: citra_system_archives' shared_font/run.sh with
code_manifest.json extended (GB2312 rows A1–A9 and B0–F7, Big5 A440–C67E, appended from glyph 7505).
- `src/citra_libretro/core_settings.cpp` — `citra_small_screen_position`: where the small screen goes in the
  Large Screen layout (Azahar's own setting, not offered to libretro before) — 游典's 双屏排列 › 小屏位置
  (QQ群: the small screen too low; 「左右布局，主屏大副屏小」).

## Azahar RF (branch `youdian-rf`, 2026-12-04)

This branch is rfandango/azahar-rf (`experimental`, GPL-3.0, an experimental fork of Azahar for Adreno
GPUs) with 游典's libretro changes merged in, built as 游典's second 3DS core (`azaharrf`, offered on
Snapdragon handhelds only). Its renderer and recompiler are the fork's own; on top, for libretro:
the window answers what the fork's renderer asks of an app's window; no native-code runner (an
Android app's program); sound by the game's clock; a frame composed on the fork's decoder thread is
handed over on the thread in retro_run; a run ends with the last frame again after two VBlanks
without a new image; shader caches in `shaders-rf`; a texture copy stops at the end of its memory
region; image memory freed on the device it was made on; the cheat file read again at
retro_cheat_reset (`.live` says so). dynarmic: github.com/dukewan/dynarmic branch `youdian-rf`
(rfandango's plus the coprocessor no-op).

### Branch `youdian-rf6` (2026-12-26)

rfandango's `experimental` of 2026-12-23 merged. On top of what is above:
- `citra_wide_top_screen` — the fork's 16:9 top screen (`WideScreenPolicy`) as a libretro option: 游典's 上屏宽屏.
- A DLC .cia made for the edition whose data the game shares is found for it.
- `src/video_core/renderer_vulkan/vk_rasterizer.cpp` — a pass begins without loading its target only for a draw
  that is drawn. One left out while its pipeline is built left the GPU's tiles as they were: noise over the
  whole picture for as long as a new scene's shaders took.
