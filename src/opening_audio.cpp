// The retail English opening has a mono voice track and a stereo music/effects track.
#include "generated/default/FarCry3_pch.h"
#include <SDL3/SDL_audio.h>
#include <rex/platform/file.h>
#include <array>
#include <cstdio>
#include <mutex>

extern "C" void __imp__sub_83DE5B60(PPCContext&, u8*);

namespace {
constexpr unsigned kSamplesPerFrame = 48000 / 30;
constexpr unsigned kFrameBytes = kSamplesPerFrame * 2 * sizeof(short);

class OpeningSound {
 public:
  void DrawFrame(unsigned frame) {
    std::lock_guard lock(mutex_);
    if (!frame || frame > 1557 || frame == last_frame_) return;
    if (!file_) {
      auto path = rex::platform::GetExecutableFolder().parent_path() / "Resources/opening-en.pcm";
      file_ = std::fopen(path.c_str(), "rb");
      if (!file_) return;
    }
    if (!stream_) {
      SDL_AudioSpec spec{SDL_AUDIO_S16LE, 2, 48000};
      stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
      if (!stream_) return;
      SDL_ResumeAudioStreamDevice(stream_);
    }
    if (frame != last_frame_ + 1 || SDL_GetAudioStreamQueued(stream_) > 3 * int(kFrameBytes)) {
      SDL_ClearAudioStream(stream_);
    }
    std::array<short, kSamplesPerFrame * 2> samples;
    if (std::fseek(file_, (frame - 1) * kFrameBytes, SEEK_SET) != 0) return;
    auto count = std::fread(samples.data(), sizeof(short), samples.size(), file_);
    if (count) SDL_PutAudioStreamData(stream_, samples.data(), int(count * sizeof(short)));
    last_frame_ = frame;
  }
 private:
  std::mutex mutex_;
  FILE* file_ = nullptr;
  SDL_AudioStream* stream_ = nullptr;
  unsigned last_frame_ = 0;
};
}

extern "C" void sub_83DE5B60(PPCContext& ctx, u8* base) {
  // BinkDoFrame receives BINK*. Match dimensions, frame count, rate and track count.
  const u32 movie = ctx.r3.u32;
  if (movie && REX_LOAD_U32(movie) == 1280 && REX_LOAD_U32(movie + 4) == 720 &&
      REX_LOAD_U32(movie + 8) == 1557 && REX_LOAD_U32(movie + 20) == 30 &&
      REX_LOAD_U32(movie + 24) == 1 && REX_LOAD_U32(movie + 56) == 8) {
    static OpeningSound sound;
    sound.DrawFrame(REX_LOAD_U32(movie + 12));
  }
  __imp__sub_83DE5B60(ctx, base);
}
