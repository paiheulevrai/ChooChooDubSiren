#define DR_WAV_IMPLEMENTATION
#define DR_MP3_IMPLEMENTATION
#define DR_FLAC_IMPLEMENTATION
#include "third_party/dr_wav.h"
#include "third_party/dr_mp3.h"
#include "third_party/dr_flac.h"

#include "media_audio.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <utility>

namespace {
constexpr unsigned outputRate = 48000;
constexpr unsigned maxChannels = 8;
constexpr uint64_t maxFrames = outputRate * 60ull * 10ull;
constexpr uint64_t chunkFrames = 4096;

struct Decoder {
  unsigned channels = 0;
  unsigned sampleRate = 0;
  uint64_t frames = 0;
  std::function<uint64_t(uint64_t, float*)> read;
  std::function<void()> close;
  ~Decoder() { if (close) close(); }
};

bool openDecoder(const std::string& filename, Decoder& decoder, std::string& error) {
  const std::filesystem::path path = std::filesystem::u8path(filename);
  std::string extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

  if (extension == ".wav") {
    auto wav = std::make_shared<drwav>();
#ifdef _WIN32
    const bool opened = drwav_init_file_w(wav.get(), path.c_str(), nullptr) != 0;
#else
    const bool opened = drwav_init_file(wav.get(), filename.c_str(), nullptr) != 0;
#endif
    if (!opened) { error = "Cannot decode WAV"; return false; }
    decoder.channels = wav->channels;
    decoder.sampleRate = wav->sampleRate;
    decoder.frames = wav->totalPCMFrameCount;
    decoder.read = [wav](uint64_t count, float* buffer) {
      return drwav_read_pcm_frames_f32(wav.get(), count, buffer);
    };
    decoder.close = [wav] { drwav_uninit(wav.get()); };
  } else if (extension == ".mp3") {
    auto mp3 = std::make_shared<drmp3>();
#ifdef _WIN32
    const bool opened = drmp3_init_file_w(mp3.get(), path.c_str(), nullptr) != 0;
#else
    const bool opened = drmp3_init_file(mp3.get(), filename.c_str(), nullptr) != 0;
#endif
    if (!opened) { error = "Cannot decode MP3"; return false; }
    decoder.channels = mp3->channels;
    decoder.sampleRate = mp3->sampleRate;
    decoder.frames = drmp3_get_pcm_frame_count(mp3.get());
    decoder.read = [mp3](uint64_t count, float* buffer) {
      return drmp3_read_pcm_frames_f32(mp3.get(), count, buffer);
    };
    decoder.close = [mp3] { drmp3_uninit(mp3.get()); };
  } else if (extension == ".flac") {
#ifdef _WIN32
    auto flac = std::shared_ptr<drflac>(drflac_open_file_w(path.c_str(), nullptr), drflac_close);
#else
    auto flac = std::shared_ptr<drflac>(drflac_open_file(filename.c_str(), nullptr), drflac_close);
#endif
    if (!flac) { error = "Cannot decode FLAC"; return false; }
    decoder.channels = flac->channels;
    decoder.sampleRate = flac->sampleRate;
    decoder.frames = flac->totalPCMFrameCount;
    decoder.read = [flac](uint64_t count, float* buffer) {
      return drflac_read_pcm_frames_f32(flac.get(), count, buffer);
    };
  } else {
    error = "Use WAV, MP3 or FLAC";
    return false;
  }
  if (!decoder.channels || decoder.channels > maxChannels ||
      decoder.sampleRate < 8000 || decoder.sampleRate > 192000 || !decoder.frames) {
    error = "Unsupported or invalid audio file";
    return false;
  }
  if (decoder.frames > static_cast<uint64_t>(decoder.sampleRate) * 600) {
    error = "Audio must be under 10 minutes";
    return false;
  }
  return true;
}

int16_t toS16(float value) {
  const float clipped = std::clamp(value, -1.0f, 1.0f);
  return static_cast<int16_t>(std::lrint(clipped * (clipped < 0.0f ? 32768.0f : 32767.0f)));
}
}

bool decodeAudioFile(const std::string& path, AudioBuffer& output, std::string& error) {
  Decoder decoder;
  if (!openDecoder(path, decoder, error)) return false;
  const uint64_t outputFrames = (decoder.frames * outputRate + decoder.sampleRate - 1) /
                                decoder.sampleRate;
  if (outputFrames > maxFrames || outputFrames > std::numeric_limits<std::size_t>::max() / 2) {
    error = "Audio must be under 10 minutes";
    return false;
  }

  try {
    AudioBuffer decoded;
    decoded.stereo.resize(static_cast<std::size_t>(outputFrames) * 2);
    std::vector<float> chunk(static_cast<std::size_t>(chunkFrames) * decoder.channels);
    uint64_t chunkStart = 0, chunkCount = 0;
    auto readFrame = [&](uint64_t frame, std::array<float, maxChannels>& sample) {
      while (frame >= chunkStart + chunkCount) {
        chunkStart += chunkCount;
        chunkCount = decoder.read(chunkFrames, chunk.data());
        if (!chunkCount) return false;
      }
      const float* values = chunk.data() + (frame - chunkStart) * decoder.channels;
      for (unsigned i = 0; i < decoder.channels; ++i) sample[i] = values[i];
      return true;
    };

    for (uint64_t frame = 0; frame < outputFrames; ++frame) {
      const double sourcePosition = static_cast<double>(frame) * decoder.sampleRate / outputRate;
      const uint64_t first = static_cast<uint64_t>(sourcePosition);
      const uint64_t second = std::min(first + 1, decoder.frames - 1);
      std::array<float, maxChannels> a{}, b{};
      if (!readFrame(first, a) || !readFrame(second, b)) {
        error = "Audio ended before its declared length";
        return false;
      }
      const float blend = static_cast<float>(sourcePosition - first);
      const float leftA = a[0], leftB = b[0];
      const float rightA = decoder.channels == 1 ? leftA : a[1];
      const float rightB = decoder.channels == 1 ? leftB : b[1];
      decoded.stereo[static_cast<std::size_t>(frame) * 2] =
          toS16(leftA + (leftB - leftA) * blend);
      decoded.stereo[static_cast<std::size_t>(frame) * 2 + 1] =
          toS16(rightA + (rightB - rightA) * blend);
    }
    output = std::move(decoded);
  } catch (const std::bad_alloc&) {
    error = "Not enough memory to load audio";
    return false;
  }
  error.clear();
  return true;
}
