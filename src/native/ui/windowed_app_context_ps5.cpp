#include <native/ui/windowed_app_context_ps5.h>

#include <chrono>
#include <thread>

namespace rex::ui {

void Ps5WindowedAppContext::RunMainMessageLoop() {
  while (!HasQuitFromUIThread()) {
    ExecutePendingFunctionsFromUIThread();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

}  // namespace rex::ui
