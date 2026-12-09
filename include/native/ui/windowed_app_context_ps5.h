#pragma once

#include <native/ui/windowed_app_context.h>

namespace rex::ui {

class Ps5WindowedAppContext final : public WindowedAppContext {
 public:
  bool Initialize() { return true; }
  void RunMainMessageLoop();

 protected:
  void NotifyUILoopOfPendingFunctions() override {}
  void PlatformQuitFromUIThread() override {}
};

}  // namespace rex::ui
