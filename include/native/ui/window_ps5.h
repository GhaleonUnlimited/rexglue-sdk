#pragma once

#include <native/ui/window.h>

namespace rex::ui {

class Ps5Window final : public Window {
 public:
  Ps5Window(WindowedAppContext& app_context, std::string_view title,
            uint32_t width, uint32_t height)
      : Window(app_context, title, width, height) {}
  ~Ps5Window() override { EnterDestructor(); }

 protected:
  bool OpenImpl() override;
  void RequestCloseImpl() override;
  std::unique_ptr<Surface> CreateSurfaceImpl(
      Surface::TypeFlags allowed_types) override;
  void RequestPaintImpl() override;
};

}  // namespace rex::ui
