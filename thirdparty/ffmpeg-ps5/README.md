# FFmpeg PS5 configuration

The FFmpeg submodule (`thirdparty/FFmpeg`, wmarti's fork) has no PS5 configuration. These files add one.
They hold only FFmpeg build settings (no game data).

- `config_ps5_x86_64.h`: copy it into `thirdparty/FFmpeg/`. It is the Linux x86-64 configuration adjusted for the PS5 payload toolchain (FreeBSD-derived libc).
- `config-h-ps5.patch`: adds a `__PROSPERO__` branch to `thirdparty/FFmpeg/config.h`. Apply with `git -C thirdparty/FFmpeg apply ../ffmpeg-ps5/config-h-ps5.patch`.

Or run `thirdparty/ffmpeg-ps5/apply.sh` from the repository root. FFmpeg is LGPL/GPL: see `thirdparty/FFmpeg/COPYING.*`.
