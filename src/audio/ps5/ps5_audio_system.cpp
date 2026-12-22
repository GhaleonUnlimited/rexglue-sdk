/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 * @modified    2026 - PS5 sceAudioOut backend
 */

#include <rex/assert.h>
#include <rex/audio/ps5/ps5_audio_driver.h>
#include <rex/audio/ps5/ps5_audio_system.h>

namespace rex::audio::ps5 {

std::unique_ptr<AudioSystem> Ps5AudioSystem::Create(
    runtime::FunctionDispatcher* function_dispatcher) {
  return std::make_unique<Ps5AudioSystem>(function_dispatcher);
}

Ps5AudioSystem::Ps5AudioSystem(runtime::FunctionDispatcher* function_dispatcher)
    : AudioSystem(function_dispatcher) {}

Ps5AudioSystem::~Ps5AudioSystem() {}

void Ps5AudioSystem::Initialize() { AudioSystem::Initialize(); }

X_STATUS Ps5AudioSystem::CreateDriver([[maybe_unused]] size_t index,
                                      rex::thread::Semaphore* semaphore, AudioDriver** out_driver) {
  assert_not_null(out_driver);
  auto driver = new Ps5AudioDriver(memory_, semaphore);
  if (!driver->Initialize()) {
    driver->Shutdown();
    delete driver;
    return X_STATUS_UNSUCCESSFUL;
  }

  *out_driver = driver;
  return X_STATUS_SUCCESS;
}

void Ps5AudioSystem::DestroyDriver(AudioDriver* driver) {
  assert_not_null(driver);
  auto ps5driver = dynamic_cast<Ps5AudioDriver*>(driver);
  assert_not_null(ps5driver);
  ps5driver->Shutdown();
  delete ps5driver;
}

}  // namespace rex::audio::ps5
