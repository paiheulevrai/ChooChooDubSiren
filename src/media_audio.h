#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct AudioBuffer {
  std::vector<int16_t> stereo;
  std::size_t frames() const { return stereo.size() / 2; }
};

bool decodeAudioFile(const std::string& path, AudioBuffer& output, std::string& error);
