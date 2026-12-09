#include <native/ui/window_ps5.h>

#include <rex/ui/surface_ps5.h>

namespace rex::ui {

std::unique_ptr<Window> Window::Create(WindowedAppContext& app_context,
                                       std::string_view title,
                                       uint32_t width, uint32_t height) {
  return std::make_unique<Ps5Window>(app_context, title, width, height);
}

bool Ps5Window::OpenImpl() {
  WindowDestructionReceiver receiver(this);
  OnActualSizeUpdate(GetDesiredLogicalWidth(), GetDesiredLogicalHeight(), receiver);
  if (!receiver.IsWindowDestroyed()) {
    OnFocusUpdate(true, receiver);
  }
  return !receiver.IsWindowDestroyed();
}

void Ps5Window::RequestCloseImpl() {
  WindowDestructionReceiver receiver(this);
  OnBeforeClose(receiver);
  if (!receiver.IsWindowDestroyed()) {
    OnAfterClose();
  }
}

std::unique_ptr<Surface> Ps5Window::CreateSurfaceImpl(
    Surface::TypeFlags allowed_types) {
  if (!(allowed_types & Surface::kTypeFlag_Ps5Display)) return nullptr;
  return std::make_unique<Ps5DisplaySurface>(GetActualPhysicalWidth(),
                                             GetActualPhysicalHeight());
}

void Ps5Window::RequestPaintImpl() {
  OnPaint(true);
}

}  // namespace rex::ui
