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
