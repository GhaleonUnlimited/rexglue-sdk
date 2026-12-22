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

#pragma once

#include <atomic>
#include <mutex>
#include <queue>
#include <stack>
#include <thread>

#include <rex/audio/audio_driver.h>
#include <rex/thread.h>

namespace rex::audio::ps5 {

class Ps5AudioDriver : public AudioDriver {
 public:
  Ps5AudioDriver(memory::Memory* memory, rex::thread::Semaphore* semaphore);
  ~Ps5AudioDriver() override;

  bool Initialize();
  void SubmitFrame(uint32_t frame_ptr) override;
  void Shutdown();

 private:
  void WorkerMain();

  rex::thread::Semaphore* semaphore_ = nullptr;

  int handle_ = -1;
  std::thread worker_;
  std::atomic<bool> shutting_down_{true};

  static constexpr uint32_t frame_channels_ = 6;
  static constexpr uint32_t channel_samples_ = 256;
  static constexpr uint32_t frame_samples_ = frame_channels_ * channel_samples_;
  std::queue<float*> frames_queued_ = {};
  std::stack<float*> frames_unused_ = {};
  std::mutex frames_mutex_ = {};
};

}  // namespace rex::audio::ps5
