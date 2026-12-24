/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 * @modified    2026 - PS5 sceAudioOut backend, derived from holdmysocks/mcla-recomp.
 */

#include <array>
#include <chrono>
#include <cstring>

#include <rex/assert.h>
#include <rex/audio/conversion.h>
#include <rex/audio/downmix.h>
#include <rex/audio/ps5/ps5_audio_driver.h>
#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(audio_mute, false, "Audio", "Mute audio output");

extern "C" {
// Optional: the title's platform layer can silence the game's own audio (e.g. while a movie plays).
extern volatile int gh_mute_game_audio __attribute__((weak));
int sceUserServiceInitialize(const void*);
int sceUserServiceGetInitialUser(int*);
int sceAudioOutInit(void);
int sceAudioOutOpen(int user_id, int type, int index, uint32_t length, uint32_t frequency,
                    uint32_t format);
int sceAudioOutOutput(int handle, const void* data);
int sceAudioOutClose(int handle);
}

namespace rex::audio::ps5 {

// SCE_AUDIO_OUT_PORT_TYPE_MAIN / SCE_AUDIO_OUT_PARAM_FORMAT_FLOAT_STEREO.
constexpr int kMainPort = 0;
constexpr uint32_t kFloatStereo = 4;
constexpr uint32_t kDeviceFrequency = 48000;

Ps5AudioDriver::Ps5AudioDriver(memory::Memory* memory, rex::thread::Semaphore* semaphore)
    : AudioDriver(memory), semaphore_(semaphore) {}

Ps5AudioDriver::~Ps5AudioDriver() {
  assert_true(frames_queued_.empty());
  assert_true(frames_unused_.empty());
}

bool Ps5AudioDriver::Initialize() {
  shutting_down_.store(false, std::memory_order_release);

  sceUserServiceInitialize(nullptr);
  const int init_result = sceAudioOutInit();
  int user_id = -1;
  sceUserServiceGetInitialUser(&user_id);

  // A system-level open (user 255) survives the title's own user not having
  // logged in yet; fall back to the initial user if that's rejected.
  handle_ = sceAudioOutOpen(255, kMainPort, 0, channel_samples_, kDeviceFrequency, kFloatStereo);
  if (handle_ < 0) {
    handle_ = sceAudioOutOpen(user_id, kMainPort, 0, channel_samples_, kDeviceFrequency,
                              kFloatStereo);
  }
  REXAPU_INFO("PS5 audio: init={:08X} user={} handle={:08X} frames={} rate={}",
              static_cast<uint32_t>(init_result), user_id, static_cast<uint32_t>(handle_),
              channel_samples_, kDeviceFrequency);
  if (handle_ < 0) {
    REXAPU_ERROR("sceAudioOutOpen() failed: {:08X}", static_cast<uint32_t>(handle_));
    return false;
  }

  worker_ = std::thread([this] { WorkerMain(); });
  return true;
}

void Ps5AudioDriver::SubmitFrame(uint32_t frame_ptr) {
  const auto input_frame = memory_->TranslateVirtual<float*>(frame_ptr);
  float* output_frame;
  {
    std::unique_lock<std::mutex> guard(frames_mutex_);
    if (frames_unused_.empty()) {
      output_frame = new float[frame_samples_];
    } else {
      output_frame = frames_unused_.top();
      frames_unused_.pop();
    }
  }

  std::memcpy(output_frame, input_frame, frame_samples_ * sizeof(float));

  std::unique_lock<std::mutex> guard(frames_mutex_);
  frames_queued_.push(output_frame);
}

void Ps5AudioDriver::WorkerMain() {
  std::array<float, channel_samples_ * 2> output{};
  while (!shutting_down_.load(std::memory_order_acquire)) {
    float* buffer = nullptr;
    // While the title's movie plays, stop consuming the game's audio: its audio thread then stalls on the
    // semaphore, so the game's music is paused rather than skipped past.
    const bool hold_game_audio = (&gh_mute_game_audio && gh_mute_game_audio);
    {
      std::unique_lock<std::mutex> guard(frames_mutex_);
      if (!hold_game_audio && !frames_queued_.empty()) {
        buffer = frames_queued_.front();
        frames_queued_.pop();
      }
    }

    if (buffer) {
      if (REXCVAR_GET(audio_mute) || (&gh_mute_game_audio && gh_mute_game_audio)) {
        output.fill(0.0f);
      } else {
        const StereoFold fold = GetStereoFold();
        const float gain = GetOutputGain();
        conversion::sequential_6_BE_to_interleaved_2_LE(output.data(), buffer, channel_samples_,
                                                        fold, gain);
      }
    } else {
      output.fill(0.0f);
    }

    // sceAudioOutOutput() blocks until the previous grain finishes playing,
    // which paces this loop to the device's own clock.
    const int result = sceAudioOutOutput(handle_, output.data());

    if (buffer) {
      std::unique_lock<std::mutex> guard(frames_mutex_);
      frames_unused_.push(buffer);
    }

    if (result < 0) {
      REXAPU_WARN("sceAudioOutOutput() failed: {:08X}", static_cast<uint32_t>(result));
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      continue;
    }

    if (buffer) {
      auto ok = semaphore_->Release(1, nullptr);
      assert_true(ok);
    }
  }
}

void Ps5AudioDriver::Shutdown() {
  shutting_down_.store(true, std::memory_order_release);
  if (worker_.joinable()) worker_.join();
  if (handle_ >= 0) {
    sceAudioOutClose(handle_);
    handle_ = -1;
  }

  std::unique_lock<std::mutex> guard(frames_mutex_);
  while (!frames_unused_.empty()) {
    delete[] frames_unused_.top();
    frames_unused_.pop();
  }
  while (!frames_queued_.empty()) {
    delete[] frames_queued_.front();
    frames_queued_.pop();
  }
}

}  // namespace rex::audio::ps5
