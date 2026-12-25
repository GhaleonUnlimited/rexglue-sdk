#!/bin/sh
# Applies the PS5 FFmpeg configuration to the thirdparty/FFmpeg submodule. Run from the repository root.
set -e
d="$(cd "$(dirname "$0")" && pwd)"
cp "$d/config_ps5_x86_64.h" "$d/../FFmpeg/"
git -C "$d/../FFmpeg" apply --ignore-whitespace "$d/config-h-ps5.patch" 2>/dev/null || echo "config.h already patched (or apply manually)"
