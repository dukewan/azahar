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
