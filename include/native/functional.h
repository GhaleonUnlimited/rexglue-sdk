#pragma once

#include <functional>

#include <native/platform.h>

// The libc++ shipped with the open PS5 payload SDK does not expose C++23's
// move_only_function yet. ReXGlue's callbacks used by this port are copyable,
// so std::function is a compatible bridge until the toolchain catches up.
#if REX_PLATFORM_PS5 && !defined(__cpp_lib_move_only_function)
namespace std {
template <typename Signature>
using move_only_function = function<Signature>;
}  // namespace std
#endif
