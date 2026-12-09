#include <rex/platform.h>
#include <rex/platform/dynlib.h>

static_assert(REX_PLATFORM_LINUX || REX_PLATFORM_MAC || REX_PLATFORM_PS5, "This file is POSIX-only");

#include <dlfcn.h>

namespace rex::platform {

DynamicLibrary::~DynamicLibrary() {
  Close();
}

DynamicLibrary::DynamicLibrary(DynamicLibrary&& other) noexcept : handle_(other.handle_) {
  other.handle_ = nullptr;
}

DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& other) noexcept {
  if (this != &other) {
    Close();
    handle_ = other.handle_;
    other.handle_ = nullptr;
  }
  return *this;
}

bool DynamicLibrary::Load(const std::filesystem::path& path, SymbolResolution mode) {
  Close();
<<<<<<< ours
  int flags = (mode == SymbolResolution::kImmediate) ? RTLD_NOW : RTLD_LAZY;
  handle_ = dlopen(path.c_str(), flags);
=======
#if REX_PLATFORM_PS5
  (void)path;
  return false;
#else
  handle_ = dlopen(path.c_str(), RTLD_LAZY);
  return handle_ != nullptr;
#endif
}

bool DynamicLibrary::LoadIfAlreadyLoaded(const std::filesystem::path& path) {
  Close();
#if REX_PLATFORM_PS5
  (void)path;
  return false;
#else
  handle_ = dlopen(path.c_str(), RTLD_LAZY | RTLD_NOLOAD);
>>>>>>> theirs
  return handle_ != nullptr;
#endif
}

void DynamicLibrary::Close() {
#if !REX_PLATFORM_PS5
  if (handle_) {
    dlclose(handle_);
    handle_ = nullptr;
  }
#endif
}

void* DynamicLibrary::GetRawSymbol(const char* name) const {
#if REX_PLATFORM_PS5
  (void)name;
  return nullptr;
#else
  if (!handle_)
    return nullptr;
  return dlsym(handle_, name);
#endif
}

}  // namespace rex::platform
