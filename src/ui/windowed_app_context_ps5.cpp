#include <rex/ui/windowed_app_context_ps5.h>

#include <chrono>
#include <cstdlib>
#include <thread>

namespace rex::ui {

int Ps5WindowedAppContext::RunMainMessageLoop() {
  // No native event loop to wait on: just drain pending UI-thread functions
  // at a steady tick until something requests a quit.
  while (!HasQuitFromUIThread()) {
    ExecutePendingFunctionsFromUIThread();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return EXIT_SUCCESS;
}

}  // namespace rex::ui
