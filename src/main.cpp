#ifndef __ANDROID__
#define SDL_MAIN_HANDLED
#endif
#include <SDL2/SDL.h>

#include "siren.h"
#include "media_audio.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#else
#include <cerrno>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __ANDROID__
#include <jni.h>
#include <SDL2/SDL_system.h>
#endif

extern const uint8_t fonts16x24[9][95 * 48];

namespace {
constexpr int width = 640, height = 480;
constexpr int parameterCount = 18, axisCount = 4, triggerCount = 4;
#ifdef __ANDROID__
constexpr int androidAudioSelected = 1, androidAudioError = 2;
#endif
constexpr int leftTrigger = SDL_CONTROLLER_BUTTON_MAX;
constexpr int rightTrigger = SDL_CONTROLLER_BUTTON_MAX + 1;
const char* waves[] = {"SINE", "TRIANGLE", "SQUARE", "SAW UP", "SAW DOWN", "PULSE", "LOFI TRI"};
const char* lfoWaves[] = {"SINE", "TRIANGLE", "SQUARE", "SAW UP", "SAW DOWN"};
const char* axisNames[] = {"LX", "LY", "RX", "RY"};
const char* assignmentNames[] = {"OFF", "PITCH", "LFO RATE", "LFO DEPTH"};
const char* triggerNames[] = {"L1", "L2", "R1", "R2"};
const char* factoryNames[] = {"DUB", "REGGAE", "STEPPER", "DANCEHALL"};
const char* fontNames[] = {"DEFAULT", "CONSOLE", "ELEKTRON", "IBM VGA", "CAMCORDER",
                           "PSGCAPITAL", "C64", "SEGMENT", "ROBOTO"};
constexpr int fontCount = sizeof(fontNames) / sizeof(fontNames[0]);
int renderedFont = 0;
const char* bundledSamples[] = {
  "air-horn.wav", "chiptune-bling.wav", "kick-scratch.wav", "tom-dub.wav",
  "cc0-cricket-chirp.wav", "cc0-deep-boom.wav", "cc0-gong-hit.wav",
  "cc0-group-ooh.wav", "cc0-vinyl-scratch.wav", "cc0-metal-clang.wav"
};
constexpr int bundledSampleCount = sizeof(bundledSamples) / sizeof(bundledSamples[0]);

struct Instrument {
  float pitch = 600.0f, rate = 4.0f, depth = 1.0f;
  int wave = 0, lfoWave = 0;
  bool retrig = true;
};

struct Sound {
  std::array<Instrument, triggerCount> instruments{{
      {600, 4, 1, 2, 0, true}, {600, 4, 1, 1, 0, true},
      {600, 4, 1, 0, 0, true}, {600, 4, 1, 5, 0, true}}};
  float volume = 0.25f, echoTime = 0.35f, feedback = 0.45f, echoMix = 0.35f;
  bool echo = false;
};

SirenPatch voicePatch(const Sound& sound, int instrument) {
  const Instrument& voice = sound.instruments[instrument];
  SirenPatch patch;
  patch.pitch = voice.pitch;
  patch.rate = voice.rate;
  patch.depth = voice.depth;
  patch.wave = voice.wave;
  patch.lfoWave = voice.lfoWave;
  patch.retrig = voice.retrig;
  patch.volume = sound.volume;
  patch.echoTime = sound.echoTime;
  patch.feedback = sound.feedback;
  patch.echoMix = sound.echoMix;
  patch.echo = sound.echo;
  return patch;
}

bool validSound(const Sound& sound) {
  for (int i = 0; i < triggerCount; ++i)
    if (!Siren::valid(voicePatch(sound, i))) return false;
  return true;
}

Sound factoryPreset(int index);

struct Pointer {
  bool active = false, mouse = false;
  SDL_TouchID device = 0;
  SDL_FingerID finger = 0;
  int trigger = -1, control = -1, axis = -1, field = -1;
  float startY = 0.0f, lastY = 0.0f, remainder = 0.0f;
};

struct App {
  Siren siren{48000};
  Sound patch = factoryPreset(0);
  SDL_AudioDeviceID audio = 0;
  SDL_GameController* controller = nullptr;
  SDL_Window* window = nullptr;
  SDL_Renderer* renderer = nullptr;
  std::string folder;
  std::string sampleDirectory;
  std::string trackPath;
  std::string trackName = "NO TRACK LOADED";
  std::string mediaError;
  std::shared_ptr<AudioBuffer> track;
  std::array<std::shared_ptr<AudioBuffer>, 4> pads{};
  std::array<std::string, 4> padNames{};
  std::array<uint64_t, 4> padPositions{};
  std::vector<std::string> pickerFiles;
  std::atomic<bool> trackPlaying{false};
  uint64_t trackPosition = 0;
  float trackVolume = 0.8f;
  bool pickerOpen = false;
  int pickerTarget = 0;
  int pickerPad = 0;
  int pickerIndex = 0;
  int pickerOffset = 0;
  std::string status = "READY";
  std::array<int, axisCount> assignments{{1, 2, 3, 0}};
  std::array<int, axisCount> axisRate{{100, 100, 100, 100}};
  std::array<bool, axisCount> axisInvert{{false, true, false, false}};
  std::array<unsigned, SDL_CONTROLLER_BUTTON_MAX> heldButtons{};
  std::array<unsigned, triggerCount> triggers{};
  std::array<uint64_t, triggerCount> triggerOrder{};
  std::array<Pointer, 8> pointers{};
  uint64_t nextTriggerOrder = 0;
  int activeTrigger = -1;
  int selectedInstrument = 0;
  std::atomic<int> peak{0};
  int selection = 0;
  int page = 0;
  int logicalWidth = width;
  int theme = 0;
  int font = 0;
  int preset = 0;
  unsigned gateSources = 0;
  unsigned triggerHeld = 0;
  bool triggerBlocked = false;
  bool running = true;
  bool assignMode = false;
#ifdef __ANDROID__
  bool touchUi = true;
#else
  bool touchUi = false;
#endif
  bool editUsed = false;
  bool editWithSelect = false;
  bool selectUsed = false;
  unsigned selectSources = 0;
  bool powerHeld = false;
  Uint32 powerPressed = 0;
  int selectedAxis = 0;
  int selectedAxisField = 0;
  std::array<Uint32, 4> tapTimes{};
  int tapCount = 0;
};

void audioCallback(void* user, Uint8* stream, int length) {
  App& app = *static_cast<App*>(user);
  app.siren.render(reinterpret_cast<int16_t*>(stream), static_cast<std::size_t>(length) / 4);
  auto* samples = reinterpret_cast<int16_t*>(stream);
  const int frames = length / 4;
  for (int frame = 0; frame < frames; ++frame) {
    float left = samples[frame * 2] / 32768.0f;
    float right = samples[frame * 2 + 1] / 32768.0f;
    if (app.track && app.trackPlaying.load(std::memory_order_relaxed)) {
      if (app.trackPosition < app.track->frames()) {
        left += app.track->stereo[app.trackPosition * 2] / 32768.0f * app.trackVolume;
        right += app.track->stereo[app.trackPosition * 2 + 1] / 32768.0f * app.trackVolume;
        ++app.trackPosition;
      } else {
        app.trackPlaying.store(false, std::memory_order_relaxed);
      }
    }
    for (int pad = 0; pad < 4; ++pad) {
      const auto& clip = app.pads[pad];
      if (clip && app.padPositions[pad] < clip->frames()) {
        left += clip->stereo[app.padPositions[pad] * 2] / 32768.0f;
        right += clip->stereo[app.padPositions[pad] * 2 + 1] / 32768.0f;
        ++app.padPositions[pad];
      }
    }
    samples[frame * 2] = static_cast<int16_t>(std::lrint(std::clamp(left, -1.0f, 1.0f) * 32767.0f));
    samples[frame * 2 + 1] = static_cast<int16_t>(std::lrint(std::clamp(right, -1.0f, 1.0f) * 32767.0f));
  }
  int peak = 0;
  for (int i = 0; i < length / 2; ++i)
    peak = std::max(peak, std::abs(static_cast<int>(samples[i])));
  app.peak.store(peak, std::memory_order_relaxed);
}

void updateAudio(App& app) {
  const SirenPatch sounding = voicePatch(app.patch,
      app.activeTrigger >= 0 ? app.activeTrigger : app.selectedInstrument);
  SDL_LockAudioDevice(app.audio);
  app.siren.setPatch(sounding);
  SDL_UnlockAudioDevice(app.audio);
}

void panic(App& app);

void trigger(App& app, int index, unsigned source, bool down) {
  const bool wasDown = app.triggers[index] != 0;
  if (down) app.triggers[index] |= source;
  else app.triggers[index] &= ~source;
  const bool isDown = app.triggers[index] != 0;
  const bool pressed = !wasDown && isDown;
  if (pressed) app.triggerOrder[index] = ++app.nextTriggerOrder;
  app.triggerHeld = 0;
  for (unsigned held : app.triggers) app.triggerHeld |= held;
  if (app.triggerBlocked) {
    if (!app.triggerHeld) app.triggerBlocked = false;
    return;
  }
  const int previousTrigger = app.activeTrigger;
  app.activeTrigger = -1;
  for (int i = 0; i < triggerCount; ++i)
    if (app.triggers[i] && (app.activeTrigger < 0 ||
        app.triggerOrder[i] > app.triggerOrder[app.activeTrigger])) app.activeTrigger = i;
  app.gateSources = app.activeTrigger >= 0 ? 1 : 0;
  if (pressed) app.selectedInstrument = index;
  else if (app.activeTrigger >= 0 && app.activeTrigger != previousTrigger)
    app.selectedInstrument = app.activeTrigger;
  if (app.page == 0 && app.selection >= 3 && app.selection <= 6 &&
      (pressed || app.activeTrigger != previousTrigger) && app.activeTrigger >= 0)
    app.selection = 3 + app.selectedInstrument;
  const SirenPatch sounding = voicePatch(app.patch,
      app.activeTrigger >= 0 ? app.activeTrigger : app.selectedInstrument);
  SDL_LockAudioDevice(app.audio);
  app.siren.setPatch(sounding);
  app.siren.setGate(app.gateSources != 0, pressed);
  SDL_UnlockAudioDevice(app.audio);
}

void triggerAxis(App& app, int index, int value) {
  const bool held = (app.triggers[index] & 2u) != 0;
  const bool down = value > (held ? 12000 : 16000);
  if (held != down) trigger(app, index, 2, down);
}

void panic(App& app) {
  app.gateSources = 0;
  app.activeTrigger = -1;
  app.triggerBlocked = app.triggerHeld != 0;
  SDL_LockAudioDevice(app.audio);
  app.siren.panic();
  app.trackPlaying.store(false, std::memory_order_relaxed);
  app.trackPosition = app.track ? app.track->frames() : 0;
  for (int i = 0; i < 4; ++i)
    if (app.pads[i]) app.padPositions[i] = app.pads[i]->frames();
  SDL_UnlockAudioDevice(app.audio);
  app.status = "PANIC: AUDIO STOPPED";
}

bool audioExtension(const std::filesystem::path& path) {
  std::string extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return extension == ".wav" || extension == ".mp3" || extension == ".flac";
}

void refreshPicker(App& app) {
  app.pickerFiles.clear();
  std::error_code error;
  for (std::filesystem::directory_iterator it(std::filesystem::u8path(app.sampleDirectory), error), end;
       !error && it != end; it.increment(error)) {
    std::error_code entryError;
    if (it->is_regular_file(entryError) && !entryError && audioExtension(it->path()))
      app.pickerFiles.push_back(it->path().u8string());
  }
  std::sort(app.pickerFiles.begin(), app.pickerFiles.end());
  app.pickerIndex = app.pickerOffset = 0;
  if (error) app.status = "CANNOT READ SAMPLES FOLDER";
}

void openPicker(App& app, int target, int pad = 0) {
  refreshPicker(app);
  if (app.pickerFiles.empty()) {
    app.status = "NO AUDIO FILES IN SAMPLES";
    return;
  }
  app.pickerTarget = target;
  app.pickerPad = pad;
  app.pickerOpen = true;
}

void loadTrack(App& app, const std::string& path) {
  AudioBuffer decoded;
  std::string error;
  if (!decodeAudioFile(path, decoded, error)) {
    app.status = error;
    return;
  }
  const std::string name = std::filesystem::u8path(path).filename().u8string();
  SDL_LockAudioDevice(app.audio);
  app.track = std::make_shared<AudioBuffer>(std::move(decoded));
  app.trackPosition = 0;
  app.trackPlaying.store(false, std::memory_order_relaxed);
  SDL_UnlockAudioDevice(app.audio);
  app.trackPath = path;
  app.trackName = name;
  app.status = "TRACK READY";
}

bool loadPad(App& app, int pad, const std::string& path) {
  AudioBuffer decoded;
  std::string error;
  if (!decodeAudioFile(path, decoded, error)) {
    app.status = error;
    return false;
  }
  const std::string name = std::filesystem::u8path(path).filename().u8string();
  SDL_LockAudioDevice(app.audio);
  app.pads[pad] = std::make_shared<AudioBuffer>(std::move(decoded));
  app.padPositions[pad] = app.pads[pad]->frames();
  SDL_UnlockAudioDevice(app.audio);
  app.padNames[pad] = name;
  app.status = "PAD " + std::to_string(pad + 1) + " LOADED";
  return true;
}

void choosePickerFile(App& app) {
  if (app.pickerIndex < 0 || app.pickerIndex >= static_cast<int>(app.pickerFiles.size())) return;
  const std::string path = app.pickerFiles[app.pickerIndex];
  app.pickerOpen = false;
  if (app.pickerTarget == 0) loadTrack(app, path);
  else loadPad(app, app.pickerPad, path);
}

void playPad(App& app, int pad) {
  if (!app.pads[pad]) { app.status = "PICK A SAMPLE FIRST"; return; }
  SDL_LockAudioDevice(app.audio);
  app.padPositions[pad] = 0;
  SDL_UnlockAudioDevice(app.audio);
}

void toggleTrack(App& app) {
  if (!app.track) { app.status = "OPEN A TRACK FIRST"; return; }
  SDL_LockAudioDevice(app.audio);
  if (app.trackPlaying.load(std::memory_order_relaxed)) {
    app.trackPlaying.store(false, std::memory_order_relaxed);
    app.status = "TRACK PAUSED";
  } else {
    if (app.trackPosition >= app.track->frames()) app.trackPosition = 0;
    app.trackPlaying.store(true, std::memory_order_relaxed);
    app.status = "TRACK PLAYING";
  }
  SDL_UnlockAudioDevice(app.audio);
}

void stopTrack(App& app) {
  SDL_LockAudioDevice(app.audio);
  app.trackPlaying.store(false, std::memory_order_relaxed);
  app.trackPosition = 0;
  SDL_UnlockAudioDevice(app.audio);
  app.status = "TRACK STOPPED";
}

void openTrackPicker(App& app) {
#ifdef _WIN32
  std::array<wchar_t, 32768> selected{};
  const std::filesystem::path initial = std::filesystem::u8path(app.sampleDirectory);
  const wchar_t filter[] = L"Audio files (*.wav;*.mp3;*.flac)\0*.wav;*.mp3;*.flac\0WAV (*.wav)\0*.wav\0MP3 (*.mp3)\0*.mp3\0FLAC (*.flac)\0*.flac\0All files (*.*)\0*.*\0\0";
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = selected.data();
  dialog.nMaxFile = static_cast<DWORD>(selected.size());
  dialog.lpstrInitialDir = initial.c_str();
  dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
  if (GetOpenFileNameW(&dialog)) loadTrack(app, std::filesystem::path(selected.data()).u8string());
  else if (CommDlgExtendedError()) app.status = "FILE PICKER ERROR";
#elif defined(__ANDROID__)
  JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
  jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
  if (!env || !activity) { app.status = "ANDROID PICKER UNAVAILABLE"; return; }
  jclass activityClass = env->GetObjectClass(activity);
  jmethodID openPicker = env->GetMethodID(activityClass, "openAudioPicker", "()V");
  if (openPicker) env->CallVoidMethod(activity, openPicker);
  if (!openPicker || env->ExceptionCheck()) {
    if (env->ExceptionCheck()) env->ExceptionClear();
    app.status = "ANDROID PICKER FAILED";
  }
  env->DeleteLocalRef(activityClass);
  env->DeleteLocalRef(activity);
#else
  openPicker(app, 0);
#endif
}

#ifdef __ANDROID__
void pushAndroidPickerEvent(int code, JNIEnv* env, jstring value) {
  const char* text = env->GetStringUTFChars(value, nullptr);
  if (!text) return;
  std::string* payload = new (std::nothrow) std::string(text);
  env->ReleaseStringUTFChars(value, text);
  if (!payload) return;
  SDL_Event event{};
  event.type = SDL_USEREVENT;
  event.user.code = code;
  event.user.data1 = payload;
  if (SDL_PushEvent(&event) != 1) delete payload;
}
#endif

#ifdef __ANDROID__
bool copyAndroidSample(const std::string& filename, const std::string& destination) {
  const std::string assetPath = "samples/" + filename;
  SDL_RWops* source = SDL_RWFromFile(assetPath.c_str(), "rb");
  if (!source) return false;
  SDL_RWops* target = SDL_RWFromFile(destination.c_str(), "wb");
  if (!target) { SDL_RWclose(source); return false; }
  const Sint64 expected = SDL_RWsize(source);
  std::array<Uint8, 8192> bytes{};
  bool ok = true;
  Sint64 total = 0;
  for (;;) {
    const std::size_t count = SDL_RWread(source, bytes.data(), 1, bytes.size());
    if (!count) break;
    if (SDL_RWwrite(target, bytes.data(), 1, count) != count) { ok = false; break; }
    total += static_cast<Sint64>(count);
  }
  if (SDL_RWclose(source) != 0) ok = false;
  if (SDL_RWclose(target) != 0) ok = false;
  if (expected >= 0 && total != expected) ok = false;
  return ok;
}
#endif

void initializeMedia(App& app) {
#ifdef __ANDROID__
  app.sampleDirectory = (std::filesystem::u8path(app.folder) / "samples").u8string();
  std::error_code error;
  std::filesystem::create_directories(std::filesystem::u8path(app.sampleDirectory), error);
  if (error) { app.status = "CANNOT CREATE SAMPLES FOLDER"; return; }
  for (int i = 0; i < bundledSampleCount; ++i) {
    const auto target = std::filesystem::u8path(app.sampleDirectory) / bundledSamples[i];
    if (!std::filesystem::exists(target, error) && !copyAndroidSample(bundledSamples[i], target.u8string())) {
      app.status = "CANNOT INSTALL SAMPLE ASSETS";
      return;
    }
  }
#else
  char* basePath = SDL_GetBasePath();
  if (!basePath) { app.status = "CANNOT FIND APP FOLDER"; return; }
  app.sampleDirectory = (std::filesystem::u8path(basePath) / "samples").u8string();
  SDL_free(basePath);
  std::error_code error;
  if (!std::filesystem::is_directory(std::filesystem::u8path(app.sampleDirectory), error)) {
    app.sampleDirectory = (std::filesystem::current_path(error) / "samples").u8string();
  }
#endif
  refreshPicker(app);
  const char* defaults[] = {"air-horn.wav", "kick-scratch.wav", "tom-dub.wav", "chiptune-bling.wav"};
  bool allPadsLoaded = true;
  bool loadFailed = false;
  for (int pad = 0; pad < 4; ++pad) {
    const std::string path = (std::filesystem::u8path(app.sampleDirectory) / defaults[pad]).u8string();
    std::error_code fileError;
    if (std::filesystem::is_regular_file(std::filesystem::u8path(path), fileError))
      loadFailed = !loadPad(app, pad, path) || loadFailed;
    else {
      allPadsLoaded = false;
      if (app.status == "READY") app.status = "SAMPLES MISSING";
    }
  }
  const bool ready = app.pickerFiles.size() >= 10 && allPadsLoaded &&
      std::all_of(app.pads.begin(), app.pads.end(), [](const auto& pad) { return !!pad; });
  if (ready) app.status = "SAMPLES READY";
  else if (!loadFailed) app.status = "SAMPLES MISSING";
}

#ifndef _WIN32
void suspendNextUI(App& app) {
  const char* system = std::getenv("SYSTEM_PATH");
  if (!system) { app.status = "SUSPEND UNAVAILABLE"; return; }
  const std::string executable = std::string(system) + "/bin/suspend";
  if (access(executable.c_str(), X_OK) != 0) { app.status = "SUSPEND UNAVAILABLE"; return; }
  panic(app);
  SDL_PauseAudioDevice(app.audio, 1);
  sync();
  const pid_t child = fork();
  int status = -1;
  if (child == 0) {
    execl(executable.c_str(), executable.c_str(), static_cast<char*>(nullptr));
    _exit(127);
  }
  if (child > 0) {
    pid_t waited;
    do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited < 0) status = -1;
  }
  SDL_FlushEvents(SDL_KEYDOWN, SDL_KEYUP);
  SDL_FlushEvents(SDL_CONTROLLERBUTTONDOWN, SDL_CONTROLLERBUTTONUP);
  SDL_FlushEvent(SDL_CONTROLLERAXISMOTION);
  app.selectSources = 0;
  app.triggerHeld = 0;
  app.triggerBlocked = false;
  app.triggers.fill(0);
  app.heldButtons.fill(0);
  app.pointers.fill(Pointer{});
  app.powerHeld = false;
  SDL_PauseAudioDevice(app.audio, 0);
  app.status = status == 0 ? "RESUMED" : "SUSPEND FAILED";
}
#endif

bool replaceFile(const std::string& from, const std::string& to) {
#ifdef _WIN32
  return MoveFileExW(std::filesystem::u8path(from).c_str(), std::filesystem::u8path(to).c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
  return std::rename(from.c_str(), to.c_str()) == 0;
#endif
}

bool writeFile(const std::string& path, const std::string& data) {
  const std::string temporary = path + ".tmp";
  std::ofstream out(std::filesystem::u8path(temporary), std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out << data;
  out.flush();
  if (!out) return false;
  out.close();
  if (!out) return false;
  return replaceFile(temporary, path);
}

std::string presetPath(const App& app, int slot) {
  return app.folder + "preset" + std::to_string(slot + 1) + ".txt";
}

bool savePreset(const App& app, int slot) {
  std::ostringstream s;
  const auto& p = app.patch;
  s.precision(9);
  s << "DUBSIREN3\n" << p.volume << ' ' << p.echoTime << ' '
    << p.feedback << ' ' << p.echoMix << ' ' << p.echo << '\n';
  for (const Instrument& voice : p.instruments)
    s << voice.pitch << ' ' << voice.rate << ' ' << voice.depth << ' '
      << voice.wave << ' ' << voice.lfoWave << ' ' << voice.retrig << '\n';
  return writeFile(presetPath(app, slot), s.str());
}

bool loadPreset(const App& app, int slot, Sound& result) {
  std::ifstream in(std::filesystem::u8path(presetPath(app, slot)), std::ios::binary);
  std::string header, extra;
  int retrig, echo;
  Sound p;
  if (!(in >> header)) return false;
  if (header == "DUBSIREN3") {
    if (!(in >> p.volume >> p.echoTime >> p.feedback >> p.echoMix >> echo) ||
        (echo != 0 && echo != 1)) return false;
    for (Instrument& voice : p.instruments) {
      if (!(in >> voice.pitch >> voice.rate >> voice.depth >> voice.wave >> voice.lfoWave >> retrig) ||
          (retrig != 0 && retrig != 1)) return false;
      voice.retrig = retrig != 0;
    }
  } else if (header == "DUBSIREN1" || header == "DUBSIREN2") {
    Instrument legacy;
    if (!(in >> legacy.pitch >> legacy.rate >> legacy.depth >> p.volume >> p.echoTime >>
          p.feedback >> p.echoMix >> legacy.wave >> legacy.lfoWave >> retrig >> echo) ||
        (retrig != 0 && retrig != 1) || (echo != 0 && echo != 1) ||
        legacy.wave < 0 || legacy.wave > 6) return false;
    legacy.retrig = retrig != 0;
    const std::array<int, triggerCount> defaultWaves{{2, 1, legacy.wave, 5}};
    for (int i = 0; i < triggerCount; ++i) {
      p.instruments[i] = legacy;
      if (header == "DUBSIREN1") p.instruments[i].wave = defaultWaves[i];
      else if (!(in >> p.instruments[i].wave)) return false;
    }
  } else return false;
  if (in >> extra) return false;
  p.echo = echo != 0;
  if (!validSound(p)) return false;
  result = p;
  return true;
}

bool saveAssignments(const App& app) {
  std::ostringstream s;
  s << "DUBAXIS2";
  for (int i = 0; i < axisCount; ++i)
    s << ' ' << app.assignments[i] << ' ' << app.axisRate[i] << ' ' << app.axisInvert[i];
  s << '\n';
  return writeFile(app.folder + "axes.txt", s.str());
}

void loadAssignments(App& app) {
  const std::string path = app.folder + "axes.txt";
  std::ifstream in(std::filesystem::u8path(path));
  if (!in) {
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::u8path(path), error) || error)
      app.status = "CANNOT READ AXIS FILE";
    return;
  }
  std::string header, extra;
  std::array<int, axisCount> assignments{}, rates{{100, 100, 100, 100}};
  std::array<bool, axisCount> inverted{};
  bool invalid = !(in >> header) || (header != "DUBAXIS1" && header != "DUBAXIS2");
  bool removed = false;
  for (int i = 0; i < axisCount && !invalid; ++i) {
    int invert = 0;
    if (!(in >> assignments[i]) || assignments[i] < 0 ||
        assignments[i] > (header == "DUBAXIS1" ? 7 : 3)) {
      invalid = true;
    } else if (header == "DUBAXIS1") {
      inverted[i] = assignments[i] == 2;
      if (assignments[i] > 3) { assignments[i] = 0; removed = true; }
    } else if (!(in >> rates[i] >> invert) || rates[i] < 10 || rates[i] > 300 ||
               (invert != 0 && invert != 1)) {
      invalid = true;
    } else {
      inverted[i] = invert != 0;
    }
  }
  if (invalid || (in >> extra)) {
    app.status = "INVALID AXIS FILE";
    return;
  }
  app.assignments = assignments;
  app.axisRate = rates;
  app.axisInvert = inverted;
  if (removed) app.status = "COMMON AXES DISABLED";
}

bool saveTheme(const App& app) {
  return writeFile(app.folder + "theme.txt", std::string("DUBTHEME1 ") +
                   std::to_string(app.theme) + "\n");
}

void loadTheme(App& app) {
  const std::string path = app.folder + "theme.txt";
  std::ifstream in(std::filesystem::u8path(path));
  if (!in) {
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::u8path(path), error) || error)
      app.status = "CANNOT READ THEME FILE";
    return;
  }
  std::string header, extra;
  int theme;
  if (!(in >> header >> theme) || header != "DUBTHEME1" ||
      (theme != 0 && theme != 1) || (in >> extra)) {
    app.status = "INVALID THEME FILE";
    return;
  }
  app.theme = theme;
}

bool saveFont(const App& app) {
  return writeFile(app.folder + "font.txt", "DUBFONT1 " + std::to_string(app.font) + "\n");
}

void loadFont(App& app) {
  const std::string path = app.folder + "font.txt";
  std::ifstream in(std::filesystem::u8path(path));
  if (!in) {
    std::error_code error;
    if (std::filesystem::exists(std::filesystem::u8path(path), error) || error)
      app.status = "CANNOT READ FONT FILE";
    return;
  }
  std::string header, extra;
  int font;
  if (!(in >> header >> font) || header != "DUBFONT1" ||
      font < 0 || font >= fontCount || (in >> extra)) {
    app.status = "INVALID FONT FILE";
    return;
  }
  app.font = font;
}

Sound factoryPreset(int index) {
  Sound p;
  switch (index) {
    case 0:
      p.instruments = {{{420, 2.2f, 1.2f, 0, 0, true}, {650, 5, 1.8f, 2, 1, true},
                        {800, 0.7f, 0.7f, 1, 0, false}, {360, 9, 1.1f, 5, 4, true}}};
      p.echo = true; p.echoTime = 0.38f; p.feedback = 0.55f; p.echoMix = 0.38f; break;
    case 1:
      p.instruments = {{{560, 3.2f, 0.8f, 1, 0, true}, {740, 6, 1.1f, 0, 1, true},
                        {480, 1.2f, 1.4f, 6, 3, false}, {950, 4, 0.6f, 5, 0, true}}};
      p.echo = true; p.echoTime = 0.3f; p.feedback = 0.4f; p.echoMix = 0.3f; break;
    case 2:
      p.instruments = {{{330, 7, 1.5f, 2, 2, true}, {480, 12, 0.8f, 5, 1, true},
                        {720, 4, 2, 3, 4, true}, {270, 2, 1.2f, 6, 0, false}}};
      p.echo = true; p.echoTime = 0.24f; p.feedback = 0.5f; p.echoMix = 0.32f; break;
    case 3:
      p.instruments = {{{900, 8, 1.2f, 5, 3, true}, {1200, 14, 0.6f, 2, 2, true},
                        {620, 5, 1.7f, 4, 1, true}, {760, 0.8f, 0.9f, 1, 4, false}}};
      p.echo = true; p.echoTime = 0.19f; p.feedback = 0.32f; p.echoMix = 0.25f; break;
  }
  return p;
}

void recall(App& app) {
  if (app.triggerHeld) {
    app.status = "RELEASE TRIGGER FIRST";
    return;
  }
  Sound loaded;
  if (app.preset < 4) loaded = factoryPreset(app.preset);
  else if (!loadPreset(app, app.preset - 4, loaded)) {
    app.status = "PRESET MISSING OR INVALID";
    return;
  }
  app.patch = loaded;
  updateAudio(app);
  app.status = "PRESET LOADED";
}

void tapTempo(App& app, Uint32 now) {
  if (app.tapCount == 0) {
    app.tapTimes[0] = now;
    app.tapCount = 1;
    app.status = "TAP AGAIN";
    return;
  }
  const Uint32 previous = app.tapTimes[app.tapCount - 1];
  const Uint32 interval = now - previous;
  if (interval < 50 || interval > 2500) {
    app.tapTimes[0] = now;
    app.tapCount = 1;
    app.status = "TAP TEMPO RESET";
    return;
  }
  if (app.tapCount < 4) {
    app.tapTimes[app.tapCount++] = now;
  } else {
    app.tapTimes[0] = app.tapTimes[1];
    app.tapTimes[1] = app.tapTimes[2];
    app.tapTimes[2] = app.tapTimes[3];
    app.tapTimes[3] = now;
  }

  Uint32 total = 0;
  const int intervalCount = app.tapCount - 1;
  for (int i = 1; i <= intervalCount; ++i)
    total += app.tapTimes[i] - app.tapTimes[i - 1];
  if (intervalCount > 0) {
    app.patch.echoTime = std::clamp(static_cast<float>(total) /
                                    static_cast<float>(intervalCount) / 1000.0f,
                                    0.05f, 1.5f);
    updateAudio(app);
    app.status = "TAP TEMPO " + std::to_string(static_cast<int>(std::round(app.patch.echoTime * 1000))) + " MS";
  }
}

void adjust(App& app, int index, float direction) {
  Sound& p = app.patch;
  Instrument& voice = p.instruments[app.selectedInstrument];
  switch (index) {
    case 0: voice.pitch = std::clamp(voice.pitch + direction * 30.0f, 80.0f, 3000.0f); break;
    case 1: voice.rate = std::clamp(voice.rate + direction * 0.2f, 0.1f, 30.0f); break;
    case 2: voice.depth = std::clamp(voice.depth + direction * 0.05f, 0.0f, 3.0f); break;
    case 3: case 4: case 5: case 6:
      p.instruments[index - 3].wave = (p.instruments[index - 3].wave + (direction > 0 ? 1 : 6)) % 7; break;
    case 7: voice.lfoWave = (voice.lfoWave + (direction > 0 ? 1 : 4)) % 5; break;
    case 8: voice.retrig = !voice.retrig; break;
    case 9: p.volume = std::clamp(p.volume + direction * 0.01f, 0.0f, 0.5f); break;
    case 10: p.echo = !p.echo; break;
    case 11: p.echoTime = std::clamp(p.echoTime + direction * 0.01f, 0.05f, 1.5f); break;
    case 12: p.feedback = std::clamp(p.feedback + direction * 0.01f, 0.0f, 0.85f); break;
    case 13: p.echoMix = std::clamp(p.echoMix + direction * 0.01f, 0.0f, 0.75f); break;
    case 14: app.preset = (app.preset + (direction > 0 ? 1 : 7)) % 8; break;
    case 15:
      app.theme = 1 - app.theme;
      app.status = saveTheme(app) ? "THEME SAVED" : "ERROR SAVING THEME";
      break;
    case 16: voice.wave = (voice.wave + (direction > 0 ? 1 : 6)) % 7; break;
    case 17:
      app.font = (app.font + (direction > 0 ? 1 : fontCount - 1)) % fontCount;
      app.status = saveFont(app) ? "FONT SAVED" : "ERROR SAVING FONT";
      break;
  }
  updateAudio(app);
}

void text(SDL_Renderer* r, int x, int y, const std::string& value, SDL_Color color) {
  SDL_SetRenderDrawColor(r, color.r, color.g, color.b, 255);
  for (unsigned char ch : value) {
    if (ch < 32 || ch > 126) ch = '?';
    const uint8_t* glyph = fonts16x24[renderedFont] + (ch - 32) * 48;
    for (int row = 0; row < 24; ++row)
      for (int col = 0; col < 16; ++col)
        if (glyph[row * 2 + col / 8] & (0x80 >> (col % 8)))
          SDL_RenderDrawPoint(r, x + col, y + row);
    x += 16;
  }
}

void rect(SDL_Renderer* r, int x, int y, int w, int h, SDL_Color c) {
  SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
  SDL_Rect box{x, y, w, h};
  SDL_RenderFillRect(r, &box);
}

struct Palette {
  SDL_Color background, chassis, inset, edge, face, label, muted, accent, focus;
};

constexpr SDL_Color rastaGreen{7, 137, 48, 255};
constexpr SDL_Color rastaGold{252, 221, 9, 255};
constexpr SDL_Color rastaRed{218, 18, 26, 255};

Palette palette(int theme) {
  if (theme == 0)
    return {{39, 42, 36, 255}, {218, 210, 184, 255}, {198, 190, 166, 255},
            {108, 104, 85, 255}, {49, 55, 48, 255}, {31, 35, 28, 255},
            {94, 98, 82, 255}, {20, 77, 30, 255}, rastaRed};
  return {{15, 19, 15, 255}, {43, 51, 42, 255}, {31, 39, 30, 255},
          {105, 113, 98, 255}, {20, 25, 20, 255}, {235, 230, 207, 255},
          {156, 165, 147, 255}, {113, 218, 101, 255}, rastaGold};
}

float dialAngle(float value) {
  constexpr float pi = 3.14159265358979323846f;
  return -5.0f * pi / 6.0f + std::clamp(value, 0.0f, 1.0f) * 5.0f * pi / 3.0f;
}

void disc(SDL_Renderer* r, int cx, int cy, int radius, SDL_Color color) {
  SDL_SetRenderDrawColor(r, color.r, color.g, color.b, 255);
  for (int y = -radius; y <= radius; ++y) {
    const int x = static_cast<int>(std::sqrt(radius * radius - y * y));
    SDL_RenderDrawLine(r, cx - x, cy + y, cx + x, cy + y);
  }
}

void dial(SDL_Renderer* r, int cx, int cy, float value, const Palette& p) {
  value = std::clamp(value, 0.0f, 1.0f);
  const int current = static_cast<int>(std::round(value * 24.0f));
  for (int i = 0; i <= 24; ++i) {
    const float angle = dialAngle(i / 24.0f);
    const SDL_Color tick = i <= current ? p.focus : p.muted;
    SDL_SetRenderDrawColor(r, tick.r, tick.g, tick.b, 255);
    const int inner = 35;
    const int x1 = cx + static_cast<int>(std::sin(angle) * inner);
    const int y1 = cy - static_cast<int>(std::cos(angle) * inner);
    const int x2 = cx + static_cast<int>(std::sin(angle) * 41);
    const int y2 = cy - static_cast<int>(std::cos(angle) * 41);
    const int dx = static_cast<int>(std::round(std::cos(angle)));
    const int dy = static_cast<int>(std::round(std::sin(angle)));
    for (int offset = -1; offset <= 1; ++offset)
      SDL_RenderDrawLine(r, x1 + offset * dx, y1 + offset * dy,
                         x2 + offset * dx, y2 + offset * dy);
  }
  const SDL_Color shine{static_cast<Uint8>(std::min(255, p.face.r + 18)),
                        static_cast<Uint8>(std::min(255, p.face.g + 18)),
                        static_cast<Uint8>(std::min(255, p.face.b + 18)), 255};
  disc(r, cx, cy + 2, 33, p.face);
  disc(r, cx, cy, 33, p.edge);
  disc(r, cx, cy, 31, p.face);
  disc(r, cx, cy, 28, shine);
  disc(r, cx, cy, 26, p.face);
  disc(r, cx, cy, 23, shine);
  const float angle = dialAngle(value);
  const int dx = static_cast<int>(std::round(std::cos(angle)));
  const int dy = static_cast<int>(std::round(std::sin(angle)));
  SDL_SetRenderDrawColor(r, rastaGold.r, rastaGold.g, rastaGold.b, 255);
  for (int offset = -1; offset <= 1; ++offset)
    SDL_RenderDrawLine(r, cx + static_cast<int>(std::sin(angle) * 17) + offset * dx,
                       cy - static_cast<int>(std::cos(angle) * 17) + offset * dy,
                       cx + static_cast<int>(std::sin(angle) * 31) + offset * dx,
                       cy - static_cast<int>(std::cos(angle) * 31) + offset * dy);
}

void panel(SDL_Renderer* r, int x, int y, int w, int h, bool selected, const Palette& p) {
  rect(r, x, y, w, h, selected ? p.focus : p.edge);
  rect(r, x + 3, y + 3, w - 6, h - 6, p.inset);
}

void centeredText(SDL_Renderer* r, int cx, int y, const std::string& value, SDL_Color color) {
  text(r, cx - static_cast<int>(value.size()) * 8, y, value, color);
}

std::string value(const App& app, int index) {
  char buf[64];
  const auto& p = app.patch;
  const Instrument& voice = p.instruments[app.selectedInstrument];
  switch (index) {
    case 0: std::snprintf(buf, sizeof buf, "%.0f HZ", voice.pitch); break;
    case 1: std::snprintf(buf, sizeof buf, "%.1f HZ", voice.rate); break;
    case 2: std::snprintf(buf, sizeof buf, "%.2f OCT", voice.depth); break;
    case 3: case 4: case 5: case 6: return waves[p.instruments[index - 3].wave];
    case 7: return lfoWaves[voice.lfoWave];
    case 8: return voice.retrig ? "ON" : "OFF";
    case 9: std::snprintf(buf, sizeof buf, "%.0f %%", p.volume * 200); break;
    case 10: return p.echo ? "ON" : "OFF";
    case 11: std::snprintf(buf, sizeof buf, "%.0f MS", p.echoTime * 1000); break;
    case 12: std::snprintf(buf, sizeof buf, "%.0f %%", p.feedback * 100); break;
    case 13: std::snprintf(buf, sizeof buf, "%.0f %%", p.echoMix * 100); break;
    case 14:
      if (app.preset < 4) return factoryNames[app.preset];
      std::snprintf(buf, sizeof buf, "USER %d", app.preset - 3); break;
    case 15: return app.theme == 0 ? "DAY" : "NIGHT";
    case 17: return fontNames[app.font];
    default: return waves[voice.wave];
  }
  return buf;
}

SDL_Rect livePadRect(const App& app, int index) {
  const int w = (app.logicalWidth - 688) / 2;
  return {650 + (index % 2) * (w + 8), 105 + (index / 2) * 120, w, 104};
}

int touchLogicalWidth(int outputWidth, int outputHeight) {
  if (outputWidth <= 0 || outputHeight <= 0) return width;
  return std::clamp(static_cast<int>(std::round(
      static_cast<double>(height) * outputWidth / outputHeight)), width, 1600);
}

bool configureViewport(App& app) {
  int w = width, h = height;
  if (app.touchUi && SDL_GetRendererOutputSize(app.renderer, &w, &h) != 0) return false;
  if (w <= 0 || h <= 0) return true;
  app.logicalWidth = app.touchUi ? touchLogicalWidth(w, h) : width;
  return SDL_RenderSetLogicalSize(app.renderer, app.logicalWidth, height) == 0;
}

void draw(App& app) {
  SDL_Renderer* r = app.renderer;
  renderedFont = app.font;
  const Palette p = palette(app.theme);
  SDL_SetRenderDrawColor(r, p.background.r, p.background.g, p.background.b, 255);
  SDL_RenderClear(r);
  rect(r, 8, 8, app.logicalWidth - 16, 464, p.edge);
  rect(r, 12, 12, app.logicalWidth - 24, 456, p.chassis);
  rect(r, 12, 12, app.logicalWidth - 24, 52, p.face);
  text(r, 24, 12, "CHOOCHOO DUB SIREN", p.label.r > 128 ? p.label : SDL_Color{230, 230, 220, 255});
  const SDL_Color headerAccent = rastaGold;
  if (app.touchUi) {
    const char* names[] = {"INST", "COMMON", "STICKS", "MEDIA"};
    const int active = app.assignMode ? 2 : (app.page == 2 ? 3 : app.page);
    for (int i = 0; i < 4; ++i) {
      const int x = 20 + i * 96;
      panel(r, x, 35, 92, 28, i == active, p);
      centeredText(r, x + 46, 38, names[i], p.label);
    }
    text(r, 510, 37, std::string("PART ") + triggerNames[app.selectedInstrument], headerAccent);
  } else {
    text(r, 24, 37, app.assignMode ? "03 STICKS" :
         (app.page == 0 ? "01 INSTRUMENT" : (app.page == 1 ? "02 COMMON" : "03 MEDIA")),
         headerAccent);
    text(r, 408, 37, std::string("PART ") + triggerNames[app.selectedInstrument], headerAccent);
  }
  const int peak = app.peak.load(std::memory_order_relaxed);
  for (int i = 0; i < 16; ++i)
    rect(r, 444 + i * 8, 24, 5, 6, peak * 16 / 32768 > i ? headerAccent : p.muted);
  rect(r, 584, 20, 20, 14, app.gateSources ? headerAccent : p.muted);
  const int stripeWidth = app.logicalWidth - 24;
  const int redWidth = stripeWidth / 3, goldWidth = (stripeWidth + 2) / 3;
  rect(r, 12, 64, redWidth, 4, rastaRed);
  rect(r, 12 + redWidth, 64, goldWidth, 4, rastaGold);
  rect(r, 12 + redWidth + goldWidth, 64, stripeWidth - redWidth - goldWidth, 4, rastaGreen);

  if (app.assignMode) {
    text(r, 24, 72, "AXIS", p.label);
    text(r, 100, 72, "ASSIGN", p.label);
    text(r, 352, 72, "RATE", p.label);
    text(r, 474, 72, "INVERT", p.label);
    for (int i = 0; i < axisCount; ++i) {
      const int y = 103 + i * 58;
      text(r, 24, y + 10, axisNames[i], p.label);
      panel(r, 83, y, 252, 44, app.selectedAxis == i && app.selectedAxisField == 0, p);
      text(r, 95, y + 10, assignmentNames[app.assignments[i]], p.accent);
      panel(r, 340, y, 112, 44, app.selectedAxis == i && app.selectedAxisField == 1, p);
      text(r, 350, y + 10, std::to_string(app.axisRate[i]) + "%", p.accent);
      panel(r, 457, y, 163, 44, app.selectedAxis == i && app.selectedAxisField == 2, p);
      text(r, 468, y + 10, app.axisInvert[i] ? "ON" : "OFF", p.accent);
    }
    centeredText(r, 320, 333, app.touchUi ? "TAP OR DRAG TO EDIT" : "DPAD SELECT A+DPAD EDIT", p.label);
  } else if (app.page == 0) {
    for (int i = 0; i < triggerCount; ++i) {
      const int x = 20 + i * 151;
      panel(r, x, 70, 145, 55, app.selection == 3 + i, p);
      text(r, x + 8, 74, triggerNames[i], p.label);
      rect(r, x + 116, 77, 14, 14, app.selectedInstrument == i ? p.accent : p.muted);
      centeredText(r, x + 72, 97, value(app, 3 + i), p.label);
    }
    const Instrument& voice = app.patch.instruments[app.selectedInstrument];
    const float values[] = {(voice.pitch - 80.0f) / 2920.0f,
                            (voice.rate - 0.1f) / 29.9f, voice.depth / 3.0f};
    const char* names[] = {"PITCH", "LFO RATE", "LFO DEPTH"};
    for (int i = 0; i < 3; ++i) {
      const int x = 20 + i * 201, cx = x + 97;
      panel(r, x, 130, 195, 154, app.selection == i, p);
      centeredText(r, cx, 135, names[i], p.label);
      dial(r, cx, 207, values[i], p);
      centeredText(r, cx, 255, value(app, i), p.label);
    }
    panel(r, 20, 290, 195, 64, app.selection == 16, p);
    text(r, 30, 295, "WAVEFORM", p.label);
    text(r, 30, 323, value(app, 16), p.accent);
    panel(r, 221, 290, 195, 64, app.selection == 7, p);
    text(r, 231, 295, "LFO SHAPE", p.label);
    text(r, 231, 323, value(app, 7), p.accent);
    panel(r, 422, 290, 195, 64, app.selection == 8, p);
    text(r, 432, 295, "RETRIG", p.label);
    text(r, 432, 323, value(app, 8), p.accent);
  } else if (app.page == 1) {
    panel(r, 20, 78, 146, 205, app.selection == 9, p);
    centeredText(r, 93, 91, "MASTER", p.label);
    centeredText(r, 93, 115, "VOLUME", p.label);
    dial(r, 93, 184, app.patch.volume / 0.5f, p);
    centeredText(r, 93, 244, value(app, 9), p.label);
    rect(r, 176, 70, 444, 213, p.edge);
    rect(r, 179, 73, 438, 207, p.inset);
    centeredText(r, 398, 77, "COMMON DELAY", p.label);
    const int ids[] = {11, 12, 13};
    const char* names[] = {"TIME", "FEEDBACK", "MIX"};
    const float values[] = {(app.patch.echoTime - 0.05f) / 1.45f,
                            app.patch.feedback / 0.85f, app.patch.echoMix / 0.75f};
    for (int i = 0; i < 3; ++i) {
      const int x = 187 + i * 142, cx = x + 68;
      panel(r, x, 104, 136, 142, app.selection == ids[i], p);
      centeredText(r, cx, 108, names[i], p.label);
      dial(r, cx, 177, values[i], p);
      centeredText(r, cx, 219, value(app, ids[i]), p.label);
    }
    panel(r, 187, 251, 420, 29, app.selection == 10, p);
    text(r, 202, 253, "ECHO", p.label);
    text(r, 500, 253, value(app, 10), p.accent);
    panel(r, 20, 290, 195, 64, app.selection == 14, p);
    text(r, 30, 295, "PRESET", p.label);
    text(r, 25, 323, "<", p.accent);
    centeredText(r, 117, 323, value(app, 14), p.accent);
    text(r, 193, 323, ">", p.accent);
    panel(r, 221, 290, 195, 64, app.selection == 15, p);
    text(r, 231, 295, "THEME", p.label);
    text(r, 231, 323, value(app, 15), p.accent);
    panel(r, 422, 290, 195, 64, app.selection == 17, p);
    text(r, 432, 295, "FONT", p.label);
    text(r, 432, 323, value(app, 17), p.accent);
  } else {
    panel(r, 20, 78, 600, 104, false, p);
    text(r, 32, 85, "TRACK PLAYER", p.label);
    text(r, 32, 108, app.trackName.substr(0, 62), p.accent);
    panel(r, 20, 130, 185, 42, app.selection == 0, p);
    centeredText(r, 112, 137, "OPEN TRACK", p.label);
    panel(r, 217, 130, 185, 42, app.selection == 1, p);
    centeredText(r, 309, 137,
                 app.trackPlaying.load(std::memory_order_relaxed) ? "PAUSE" : "PLAY", p.label);
    panel(r, 414, 130, 185, 42, app.selection == 2, p);
    centeredText(r, 506, 137, "STOP", p.label);
    text(r, 26, 188, "TRACK VOL", p.label);
    rect(r, 131, 190, 466, 16, p.muted);
    rect(r, 131, 190, static_cast<int>(466 * app.trackVolume), 16, p.accent);
    panel(r, 20, 222, 600, 126, false, p);
    centeredText(r, 320, 224, "SAMPLE PADS - TAP PAD TO PLAY", p.label);
    for (int i = 0; i < 4; ++i) {
      const int x = 23 + i * 150;
      panel(r, x, 246, 145, 98, app.selection == 3 + i, p);
      centeredText(r, x + 72, 250, ("PAD " + std::to_string(i + 1)).c_str(), p.label);
      centeredText(r, x + 72, 275, app.padNames[i].empty() ? "NO SAMPLE" :
                   app.padNames[i].substr(0, 16).c_str(), p.accent);
      panel(r, x + 7, 310, 131, 28, false, p);
      centeredText(r, x + 72, 313, "PICK", p.label);
    }
    centeredText(r, 320, 350, "ARROWS SELECT  A PLAY  X PICK  OPEN TRACK: S", p.label);
  }

  if (app.touchUi && app.logicalWidth >= 800) {
    panel(r, 640, 70, app.logicalWidth - 660, 284, false, p);
    if (app.logicalWidth >= 800 + 84)
      centeredText(r, (app.logicalWidth + 620) / 2, 77, "LIVE PADS", p.label);
    for (int i = 0; i < triggerCount; ++i) {
      const SDL_Rect pad = livePadRect(app, i);
      panel(r, pad.x, pad.y, pad.w, pad.h, app.triggers[i] != 0, p);
      centeredText(r, pad.x + pad.w / 2, pad.y + 23, triggerNames[i], p.label);
      const char* wave = waves[app.patch.instruments[i].wave];
      if (static_cast<int>(std::strlen(wave)) * 16 + 12 <= pad.w)
        centeredText(r, pad.x + pad.w / 2, pad.y + 57, wave, p.accent);
    }
  }

  text(r, 24, 359, app.status, p.accent);
  if (app.pickerOpen) {
    rect(r, 70, 76, 500, 280, p.edge);
    rect(r, 74, 80, 492, 272, p.inset);
    centeredText(r, 320, 84, app.pickerTarget == 0 ? "SELECT TRACK" : "SELECT SAMPLE", p.label);
    const int visible = std::min(10, static_cast<int>(app.pickerFiles.size()));
    for (int row = 0; row < visible; ++row) {
      const int index = app.pickerOffset + row;
      if (index >= static_cast<int>(app.pickerFiles.size())) break;
      panel(r, 84, 104 + row * 22, 472, 20, index == app.pickerIndex, p);
      const std::string name = std::filesystem::u8path(app.pickerFiles[index]).filename().u8string();
      text(r, 94, 105 + row * 22, name.substr(0, 54), p.accent);
    }
    centeredText(r, 320, 336, "UP/DOWN SELECT  A LOAD  B CANCEL", p.label);
  }
  if (app.touchUi) {
    for (int i = 0; i < triggerCount; ++i) {
      const int x = 20 + i * 70;
      panel(r, x, 389, 65, 72, app.triggers[i] != 0, p);
      centeredText(r, x + 32, 411, triggerNames[i], p.label);
    }
    const char* names[] = {"PANIC", "EXIT", "LOAD", "SAVE"};
    for (int i = 0; i < 4; ++i) {
      const int x = 305 + (i % 2) * 157, y = 389 + (i / 2) * 36;
      panel(r, x, y, 150, 34, false, p);
      centeredText(r, x + 75, y + 5, names[i], p.label);
    }
  } else if (app.assignMode) {
    text(r, 24, 387, "SELECT PAGE  B/START BACK", p.label);
    text(r, 24, 412, "A TOGGLE INVERT  SELECT+B PANIC", p.label);
    text(r, 24, 437, "L1 L2 R1 R2 PLAY", p.label);
  } else {
    text(r, 24, 387, "DPAD NAV A+DPAD EDIT SELECT PAGE", p.label);
    text(r, 24, 412, "L1 L2 R1 R2 PLAY B PANIC START STICKS", p.label);
    text(r, 24, 437, "X LOAD Y SAVE SELECT+START EXIT", p.label);
  }
  SDL_RenderPresent(r);
}

int nextSelection(int selection, int button) {
  static const int neighbors[parameterCount][4] = {
    {3, 16, 0, 1}, {4, 7, 0, 2}, {6, 8, 1, 2},
    {3, 0, 3, 4}, {4, 1, 3, 5}, {5, 1, 4, 6}, {6, 2, 5, 6},
    {1, 4, 16, 8}, {2, 6, 7, 8}, {9, 14, 9, 11}, {12, 15, 9, 10},
    {11, 10, 9, 12}, {12, 10, 11, 13}, {13, 10, 12, 13}, {9, 14, 14, 15},
    {10, 15, 14, 17}, {0, 3, 16, 7}, {10, 17, 15, 17}
  };
  const int direction = button == SDL_CONTROLLER_BUTTON_DPAD_UP ? 0 :
                        button == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? 1 :
                        button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? 2 : 3;
  return neighbors[selection][direction];
}

void adjustAxis(App& app, int axis, int field, int step) {
  if (field == 0) {
    int& assignment = app.assignments[axis];
    assignment = (assignment + (step > 0 ? 1 : 3)) % 4;
  } else if (field == 1) {
    int& rate = app.axisRate[axis];
    rate = std::clamp(rate + step * 10, 10, 300);
  } else {
    app.axisInvert[axis] = !app.axisInvert[axis];
  }
  app.status = saveAssignments(app) ? "AXES SAVED" : "ERROR SAVING AXES";
}

void selectScreen(App& app, int screen) {
  if (screen == 2) {
    app.assignMode = true;
  } else {
    app.assignMode = false;
    app.page = screen == 3 ? 2 : screen;
    app.selection = app.page == 0 ? 3 + app.selectedInstrument :
                    (app.page == 2 ? 0 : 9);
  }
}

void saveSelectedPreset(App& app) {
  if (app.preset < 4) app.status = "SELECT A USER SLOT";
  else app.status = savePreset(app, app.preset - 4) ? "PRESET SAVED" : "ERROR SAVING PRESET";
}

void action(App& app, int button, bool down, unsigned source) {
  if (down && button != SDL_CONTROLLER_BUTTON_A && button != SDL_CONTROLLER_BUTTON_BACK &&
      app.heldButtons[SDL_CONTROLLER_BUTTON_A]) app.editUsed = true;
  if (button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER || button == leftTrigger ||
      button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER || button == rightTrigger) {
    const int index = button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ? 0 :
                      button == leftTrigger ? 1 : button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER ? 2 : 3;
    trigger(app, index, source, down);
    return;
  }
  if (button < 0 || button >= SDL_CONTROLLER_BUTTON_MAX) return;
  const bool wasDown = app.heldButtons[button] != 0;
  if (down) app.heldButtons[button] |= source;
  else app.heldButtons[button] &= ~source;
  if (wasDown == (app.heldButtons[button] != 0)) return;
  down = app.heldButtons[button] != 0;
  if (button == SDL_CONTROLLER_BUTTON_BACK) {
    app.selectSources = app.heldButtons[button];
    if (down) {
      app.selectUsed = app.heldButtons[SDL_CONTROLLER_BUTTON_A] ||
                       app.heldButtons[SDL_CONTROLLER_BUTTON_B] ||
                       app.heldButtons[SDL_CONTROLLER_BUTTON_START];
      if (app.heldButtons[SDL_CONTROLLER_BUTTON_A]) app.editWithSelect = true;
    } else if (!app.selectUsed) {
      selectScreen(app, app.assignMode ? 3 : (app.page == 0 ? 1 : (app.page == 1 ? 2 : 0)));
    }
    return;
  }
  if (down && app.selectSources) app.selectUsed = true;
  if (button == SDL_CONTROLLER_BUTTON_A) {
    if (down) {
      app.editUsed = app.heldButtons[SDL_CONTROLLER_BUTTON_DPAD_UP] ||
                     app.heldButtons[SDL_CONTROLLER_BUTTON_DPAD_DOWN] ||
                     app.heldButtons[SDL_CONTROLLER_BUTTON_DPAD_LEFT] ||
                     app.heldButtons[SDL_CONTROLLER_BUTTON_DPAD_RIGHT];
      app.editWithSelect = app.selectSources != 0;
      return;
    }
    if (app.editUsed) return;
    if (app.pickerOpen) {
      choosePickerFile(app);
    } else if (app.assignMode) {
      if (app.selectedAxisField == 2) adjustAxis(app, app.selectedAxis, 2, 1);
    }
    else if (app.page == 1 && app.selection == 11)
      tapTempo(app, SDL_GetTicks());
    else if (app.page == 2) {
      if (app.selection == 0) openTrackPicker(app);
      else if (app.selection == 1) toggleTrack(app);
      else if (app.selection == 2) stopTrack(app);
      else if (app.selection >= 3 && app.selection <= 6) playPad(app, app.selection - 3);
    }
    else if (app.selection == 14) {
      if (!app.editWithSelect && !app.selectSources) recall(app);
      else saveSelectedPreset(app);
    } else if (app.selection == 8 || app.selection == 10 || app.selection == 15 || app.selection == 17)
      adjust(app, app.selection, 1);
    return;
  }
  if (!down) return;
  if (button == SDL_CONTROLLER_BUTTON_B) {
    if (app.pickerOpen) app.pickerOpen = false;
    else if (app.assignMode && !app.selectSources) app.assignMode = false;
    else panic(app);
    return;
  }
  if (button == SDL_CONTROLLER_BUTTON_START) {
    if (app.selectSources) app.running = false;
    else app.assignMode = !app.assignMode;
    return;
  }
  const bool direction = button == SDL_CONTROLLER_BUTTON_DPAD_UP ||
                         button == SDL_CONTROLLER_BUTTON_DPAD_DOWN ||
                         button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ||
                         button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
  if (app.pickerOpen && direction) {
    const int delta = button == SDL_CONTROLLER_BUTTON_DPAD_UP ||
                      button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : 1;
    app.pickerIndex = std::clamp(app.pickerIndex + delta, 0,
                                 static_cast<int>(app.pickerFiles.size()) - 1);
    if (app.pickerIndex < app.pickerOffset) app.pickerOffset = app.pickerIndex;
    if (app.pickerIndex >= app.pickerOffset + 10) app.pickerOffset = app.pickerIndex - 9;
    return;
  }
  if (app.page == 2 && direction) {
    const int delta = button == SDL_CONTROLLER_BUTTON_DPAD_UP ||
                      button == SDL_CONTROLLER_BUTTON_DPAD_LEFT ? -1 : 1;
    app.selection = std::clamp(app.selection + delta, 0, 6);
    return;
  }
  if (app.assignMode) {
    if (direction && app.heldButtons[SDL_CONTROLLER_BUTTON_A]) {
      const int step = button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT ||
                       button == SDL_CONTROLLER_BUTTON_DPAD_UP ? 1 : -1;
      adjustAxis(app, app.selectedAxis, app.selectedAxisField, step);
    } else if (button == SDL_CONTROLLER_BUTTON_DPAD_UP && app.selectedAxis > 0) --app.selectedAxis;
    else if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN && app.selectedAxis < axisCount - 1) ++app.selectedAxis;
    else if (button == SDL_CONTROLLER_BUTTON_DPAD_LEFT && app.selectedAxisField > 0) --app.selectedAxisField;
    else if (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT && app.selectedAxisField < 2) ++app.selectedAxisField;
    return;
  }
  if (direction) {
    if (app.heldButtons[SDL_CONTROLLER_BUTTON_A]) {
      const int magnitude = button == SDL_CONTROLLER_BUTTON_DPAD_UP ||
                            button == SDL_CONTROLLER_BUTTON_DPAD_DOWN ? 10 : 1;
      adjust(app, app.selection,
             (button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT || button == SDL_CONTROLLER_BUTTON_DPAD_UP) ?
             magnitude : -magnitude);
    } else {
      app.selection = nextSelection(app.selection, button);
      if (app.page == 0 && app.selection >= 3 && app.selection <= 6)
        app.selectedInstrument = app.selection - 3;
    }
    return;
  }
  switch (button) {
    case SDL_CONTROLLER_BUTTON_X:
      if (app.page == 2 && app.selection >= 3 && app.selection <= 6)
        openPicker(app, 1, app.selection - 3);
      else if (app.page == 2) openTrackPicker(app);
      else recall(app);
      break;
    case SDL_CONTROLLER_BUTTON_Y: saveSelectedPreset(app); break;
  }
}

bool inside(float x, float y, int left, int top, int w, int h) {
  return x >= left && x < left + w && y >= top && y < top + h;
}

int pointerIndex(const App& app, bool mouse, SDL_TouchID device, SDL_FingerID finger) {
  for (int i = 0; i < static_cast<int>(app.pointers.size()); ++i) {
    const Pointer& pointer = app.pointers[i];
    if (pointer.active && pointer.mouse == mouse &&
        (mouse || (pointer.device == device && pointer.finger == finger))) return i;
  }
  return -1;
}

void pointerDown(App& app, bool mouse, SDL_TouchID device, SDL_FingerID finger, float x, float y) {
  if (!std::isfinite(x) || !std::isfinite(y) || pointerIndex(app, mouse, device, finger) >= 0) return;
  int slot = 0;
  while (slot < static_cast<int>(app.pointers.size()) && app.pointers[slot].active) ++slot;
  if (slot == static_cast<int>(app.pointers.size())) { app.status = "TOO MANY TOUCHES"; return; }
  Pointer& pointer = app.pointers[slot];
  pointer = Pointer{};
  pointer.active = true;
  pointer.mouse = mouse;
  pointer.device = device;
  pointer.finger = finger;
  pointer.startY = y;
  pointer.lastY = y;
  const unsigned source = 1u << (slot + 2);

  if (app.pickerOpen) {
    if (inside(x, y, 84, 104, 472, 220)) {
      const int row = static_cast<int>((y - 104) / 22);
      const int index = app.pickerOffset + row;
      if (row >= 0 && row < 10 && index < static_cast<int>(app.pickerFiles.size())) {
        app.pickerIndex = index;
        choosePickerFile(app);
      }
    } else app.pickerOpen = false;
    return;
  }

  if (app.touchUi && app.logicalWidth >= 800) {
    for (int i = 0; i < triggerCount; ++i) {
      const SDL_Rect pad = livePadRect(app, i);
      if (inside(x, y, pad.x, pad.y, pad.w, pad.h)) {
        pointer.trigger = i;
        trigger(app, i, source, true);
        return;
      }
    }
  }

  if (app.touchUi && inside(x, y, 20, 35, 382, 28)) {
    const int screen = static_cast<int>((x - 20) / 96);
    if (screen < 4 && inside(x, y, 20 + screen * 96, 35, 92, 28) &&
        screen != (app.assignMode ? 2 : (app.page == 2 ? 3 : app.page)))
      selectScreen(app, screen);
    return;
  } else if (app.touchUi && inside(x, y, 20, 389, 275, 72)) {
    const int index = static_cast<int>((x - 20) / 70);
    if (index < triggerCount && inside(x, y, 20 + index * 70, 389, 65, 72)) {
      pointer.trigger = index;
      trigger(app, index, source, true);
    }
    return;
  } else if (app.touchUi && inside(x, y, 305, 389, 307, 72)) {
    const int col = static_cast<int>((x - 305) / 157);
    const int row = static_cast<int>((y - 389) / 36);
    if (col < 2 && row < 2 && inside(x, y, 305 + col * 157, 389 + row * 36, 150, 34)) {
      if (row == 0 && col == 0) panic(app);
      else if (row == 0) app.running = false;
      else if (col == 0) recall(app);
      else saveSelectedPreset(app);
    }
    return;
  } else if (!app.touchUi && inside(x, y, 24, 35, 300, 28)) {
    action(app, SDL_CONTROLLER_BUTTON_BACK, true, source);
    action(app, SDL_CONTROLLER_BUTTON_BACK, false, source);
  } else if (!app.touchUi && inside(x, y, 24, app.assignMode ? 437 : 412, 192, 24)) {
    pointer.trigger = static_cast<int>((x - 24) / 48);
    trigger(app, pointer.trigger, source, true);
    return;
  } else if (app.assignMode) {
    for (int i = 0; i < axisCount; ++i) {
      const int top = 103 + i * 58;
      const int field = inside(x, y, 83, top, 252, 44) ? 0 :
                        inside(x, y, 340, top, 112, 44) ? 1 :
                        inside(x, y, 457, top, 163, 44) ? 2 : -1;
      if (field >= 0) {
        app.selectedAxis = i;
        app.selectedAxisField = field;
        if (field == 1) { pointer.axis = i; pointer.field = field; }
        else adjustAxis(app, i, field, 1);
        return;
      }
    }
  } else if (app.page == 2) {
    if (inside(x, y, 20, 130, 185, 42)) {
      app.selection = 0;
      openTrackPicker(app);
    } else if (inside(x, y, 217, 130, 185, 42)) {
      app.selection = 1;
      toggleTrack(app);
    } else if (inside(x, y, 414, 130, 185, 42)) {
      app.selection = 2;
      stopTrack(app);
    } else if (inside(x, y, 131, 190, 466, 16)) {
      SDL_LockAudioDevice(app.audio);
      app.trackVolume = std::clamp((x - 131) / 466.0f, 0.0f, 1.0f);
      SDL_UnlockAudioDevice(app.audio);
    } else {
      for (int i = 0; i < 4; ++i) {
        const int xPad = 23 + i * 150;
        if (inside(x, y, xPad, 246, 145, 98)) {
          app.selection = 3 + i;
          if (y >= 310) openPicker(app, 1, i);
          else playPad(app, i);
          return;
        }
      }
    }
  } else if (app.page == 0) {
    for (int i = 0; i < triggerCount; ++i) {
      if (inside(x, y, 20 + i * 151, 70, 145, 55)) {
        pointer.trigger = i;
        trigger(app, i, source, true);
        return;
      }
    }
    for (int i = 0; i < 3; ++i) {
      if (inside(x, y, 20 + i * 201, 130, 195, 154)) {
        app.selection = i;
        pointer.control = i;
        return;
      }
    }
    const int control = inside(x, y, 20, 290, 195, 64) ? 16 :
                        inside(x, y, 221, 290, 195, 64) ? 7 :
                        inside(x, y, 422, 290, 195, 64) ? 8 : -1;
    if (control >= 0) { app.selection = control; adjust(app, control, 1); }
  } else {
    if (inside(x, y, 20, 78, 146, 205)) { app.selection = pointer.control = 9; return; }
    for (int i = 0; i < 3; ++i) {
      if (inside(x, y, 187 + i * 142, 104, 136, 142)) {
        app.selection = pointer.control = 11 + i;
        return;
      }
    }
    if (inside(x, y, 187, 251, 420, 29)) { app.selection = 10; adjust(app, 10, 1); }
    else if (inside(x, y, 20, 290, 195, 64)) {
      app.selection = 14;
      if (x < 60) adjust(app, 14, -1);
      else if (x >= 175) adjust(app, 14, 1);
      else recall(app);
    } else if (inside(x, y, 221, 290, 195, 64)) {
      app.selection = 15;
      adjust(app, 15, 1);
    } else if (inside(x, y, 422, 290, 195, 64)) {
      app.selection = 17;
      adjust(app, 17, x < 450 ? -1 : 1);
    }
  }
  if (!app.touchUi && !app.assignMode && inside(x, y, 296, 412, 112, 24)) panic(app);
  else if (!app.touchUi && !app.assignMode && inside(x, y, 24, 437, 96, 24)) recall(app);
  else if (!app.touchUi && !app.assignMode && inside(x, y, 136, 437, 96, 24))
    saveSelectedPreset(app);
}

void pointerMove(App& app, bool mouse, SDL_TouchID device, SDL_FingerID finger, float y) {
  const int slot = pointerIndex(app, mouse, device, finger);
  if (slot < 0 || !std::isfinite(y)) return;
  Pointer& pointer = app.pointers[slot];
  const float delta = pointer.lastY - y;
  pointer.lastY = y;
  if (pointer.control >= 0) {
    const float scales[] = {2920.0f / 30.0f, 29.9f / 0.2f, 3.0f / 0.05f};
    float steps = 0.0f;
    if (pointer.control <= 2) steps = scales[pointer.control];
    else if (pointer.control == 9) steps = 0.5f / 0.01f;
    else if (pointer.control == 11) steps = 1.45f / 0.01f;
    else if (pointer.control == 12) steps = 0.85f / 0.01f;
    else if (pointer.control == 13) steps = 0.75f / 0.01f;
    if (delta != 0.0f) adjust(app, pointer.control, delta * steps / 200.0f);
  } else if (pointer.field == 1) {
    pointer.remainder += delta / 10.0f;
    const int steps = static_cast<int>(pointer.remainder);
    if (steps) {
      adjustAxis(app, pointer.axis, pointer.field, steps);
      pointer.remainder -= steps;
    }
  }
}

void pointerUp(App& app, bool mouse, SDL_TouchID device, SDL_FingerID finger) {
  const int slot = pointerIndex(app, mouse, device, finger);
  if (slot < 0) return;
  Pointer& pointer = app.pointers[slot];
  if (pointer.control == 11 && std::fabs(pointer.lastY - pointer.startY) < 8.0f)
    tapTempo(app, SDL_GetTicks());
  const int held = app.pointers[slot].trigger;
  app.pointers[slot] = Pointer{};
  if (held >= 0) trigger(app, held, 1u << (slot + 2), false);
}

int keyButton(SDL_Keycode key) {
  switch (key) {
    case SDLK_x: return SDL_CONTROLLER_BUTTON_A;
    case SDLK_z: return SDL_CONTROLLER_BUTTON_B;
    case SDLK_s: return SDL_CONTROLLER_BUTTON_X;
    case SDLK_a: return SDL_CONTROLLER_BUTTON_Y;
    case SDLK_SPACE: return SDL_CONTROLLER_BUTTON_START;
    case SDLK_LSHIFT: return SDL_CONTROLLER_BUTTON_BACK;
    case SDLK_q: return SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
    case SDLK_w: return leftTrigger;
    case SDLK_r: return SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
    case SDLK_e: return rightTrigger;
    case SDLK_UP: return SDL_CONTROLLER_BUTTON_DPAD_UP;
    case SDLK_DOWN: return SDL_CONTROLLER_BUTTON_DPAD_DOWN;
    case SDLK_LEFT: return SDL_CONTROLLER_BUTTON_DPAD_LEFT;
    case SDLK_RIGHT: return SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
    default: return -1;
  }
}

void openController(App& app) {
  if (app.controller) return;
  for (int i = 0; i < SDL_NumJoysticks(); ++i)
    if (SDL_IsGameController(i) && (app.controller = SDL_GameControllerOpen(i))) return;
}

void applyAxis(App& app, int axis, float value, float dt) {
  const int targets[] = {-1, 0, 1, 2};
  if (std::fabs(value) > 0.2f && app.assignments[axis])
    adjust(app, targets[app.assignments[axis]],
           value * dt * 30.0f * app.axisRate[axis] / 100.0f * (app.axisInvert[axis] ? -1.0f : 1.0f));
}

void axes(App& app, float dt) {
  if (!app.controller || app.assignMode) return;
  for (int i = 0; i < axisCount; ++i) {
    const int raw = SDL_GameControllerGetAxis(app.controller, static_cast<SDL_GameControllerAxis>(i));
    applyAxis(app, i, raw / 32768.0f, dt);
  }
}
}

#ifdef __ANDROID__
extern "C" JNIEXPORT void JNICALL
Java_org_libsdl_app_SirenActivity_nativeAudioFileSelected(JNIEnv* env, jclass, jstring path) {
  pushAndroidPickerEvent(androidAudioSelected, env, path);
}

extern "C" JNIEXPORT void JNICALL
Java_org_libsdl_app_SirenActivity_nativeAudioFileError(JNIEnv* env, jclass, jstring message) {
  pushAndroidPickerEvent(androidAudioError, env, message);
}
#endif

int main(int argc, char** argv) {
  const bool smoke = argc == 3 && std::strcmp(argv[1], "--smoke") == 0;
  SDL_SetMainReady();
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
    std::fprintf(stderr, "SDL initialization failed: %s\n", SDL_GetError());
    return 1;
  }
  App app;
  char* pref = SDL_GetPrefPath("ChooChoo", "DubSiren");
  if (!pref) { std::fprintf(stderr, "Cannot open settings folder: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
  app.folder = pref;
  SDL_free(pref);
  loadAssignments(app);
  loadTheme(app);
  loadFont(app);
#ifdef __ANDROID__
  SDL_SetHint(SDL_HINT_ORIENTATIONS, "Portrait PortraitUpsideDown LandscapeLeft LandscapeRight");
#endif
  app.window = SDL_CreateWindow("ChooChoo Dub Siren", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                width, height, (app.touchUi || std::getenv("DUBSIREN_HANDHELD")) ?
                                SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_RESIZABLE);
  if (app.window) app.renderer = SDL_CreateRenderer(app.window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (app.window && !app.renderer) app.renderer = SDL_CreateRenderer(app.window, -1, SDL_RENDERER_SOFTWARE);
  if (!app.renderer) { std::fprintf(stderr, "Video initialization failed: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
  if (!configureViewport(app)) {
    std::fprintf(stderr, "Viewport initialization failed: %s\n", SDL_GetError());
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
    return 1;
  }
  SDL_AudioSpec desired{}, obtained{};
  desired.freq = 48000; desired.format = AUDIO_S16SYS; desired.channels = 2;
  desired.samples = 512; desired.callback = audioCallback; desired.userdata = &app;
  app.audio = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
  const char* audioFallback = std::getenv("DUBSIREN_AUDIODEV_FALLBACK");
  if (!app.audio && audioFallback && *audioFallback && !std::getenv("AUDIODEV")) {
    std::fprintf(stderr, "Default audio unavailable (%s); retrying %s\n", SDL_GetError(), audioFallback);
    if (SDL_setenv("AUDIODEV", audioFallback, 1) == 0)
      app.audio = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
  }
  if (!app.audio) { std::fprintf(stderr, "Audio initialization failed: %s\n", SDL_GetError()); SDL_Quit(); return 1; }
  initializeMedia(app);
  updateAudio(app);
  openController(app);
  SDL_PauseAudioDevice(app.audio, 0);
  Uint32 last = SDL_GetTicks();
  int smokeFrame = 0;
  while (app.running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_QUIT) app.running = false;
#ifdef __ANDROID__
      else if (event.type == SDL_USEREVENT &&
               (event.user.code == androidAudioSelected || event.user.code == androidAudioError)) {
        std::unique_ptr<std::string> payload(static_cast<std::string*>(event.user.data1));
        if (event.user.code == androidAudioSelected) loadTrack(app, *payload);
        else app.status = *payload;
      }
#endif
      else if (event.type == SDL_FINGERDOWN || event.type == SDL_FINGERMOTION ||
               event.type == SDL_FINGERUP) {
        const SDL_TouchFingerEvent& finger = event.tfinger;
        if (finger.touchId == SDL_MOUSE_TOUCHID) continue;
        if (event.type == SDL_FINGERDOWN)
          pointerDown(app, false, finger.touchId, finger.fingerId, finger.x * app.logicalWidth, finger.y * height);
        else if (event.type == SDL_FINGERMOTION)
          pointerMove(app, false, finger.touchId, finger.fingerId, finger.y * height);
        else pointerUp(app, false, finger.touchId, finger.fingerId);
      } else if (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP) {
        if (event.button.which == SDL_TOUCH_MOUSEID || event.button.button != SDL_BUTTON_LEFT) continue;
        if (event.type == SDL_MOUSEBUTTONDOWN)
          pointerDown(app, true, 0, 0, static_cast<float>(event.button.x), static_cast<float>(event.button.y));
        else pointerUp(app, true, 0, 0);
      } else if (event.type == SDL_MOUSEMOTION) {
        if (event.motion.which != SDL_TOUCH_MOUSEID)
          pointerMove(app, true, 0, 0, static_cast<float>(event.motion.y));
      }
      else if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
        if (event.key.repeat) continue;
#ifndef _WIN32
        if (std::getenv("DUBSIREN_NEXTUI") && event.key.keysym.scancode == SDL_SCANCODE_POWER) {
          if (event.type == SDL_KEYDOWN) {
            app.powerHeld = true;
            app.powerPressed = SDL_GetTicks();
          } else {
            if (app.powerHeld && SDL_GetTicks() - app.powerPressed < 1000) suspendNextUI(app);
            app.powerHeld = false;
          }
          continue;
        }
#endif
        if (event.key.keysym.sym == SDLK_ESCAPE && event.type == SDL_KEYDOWN) app.running = false;
        const int button = keyButton(event.key.keysym.sym);
        if (button >= 0) action(app, button, event.type == SDL_KEYDOWN, 1);
      } else if (event.type == SDL_CONTROLLERBUTTONDOWN || event.type == SDL_CONTROLLERBUTTONUP) {
        if (app.controller && event.cbutton.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(app.controller)))
          action(app, event.cbutton.button, event.type == SDL_CONTROLLERBUTTONDOWN, 2);
      } else if (event.type == SDL_CONTROLLERAXISMOTION && app.controller &&
                 event.caxis.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(app.controller)) &&
                 (event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) {
        const int index = event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 1 : 3;
        triggerAxis(app, index, event.caxis.value);
      } else if (event.type == SDL_CONTROLLERDEVICEADDED) openController(app);
      else if (event.type == SDL_CONTROLLERDEVICEREMOVED && app.controller &&
               event.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(app.controller))) {
        for (int i = 0; i < triggerCount; ++i) trigger(app, i, 2, false);
        for (auto& held : app.heldButtons) held &= ~2u;
        app.selectSources &= ~2u;
        SDL_GameControllerClose(app.controller);
        app.controller = nullptr;
        openController(app);
      } else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && app.touchUi) {
        if (!configureViewport(app)) SDL_Log("Viewport resize failed: %s", SDL_GetError());
      } else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        panic(app);
        app.triggerHeld = 0;
        app.triggerBlocked = false;
        app.triggers.fill(0);
        app.heldButtons.fill(0);
        app.pointers.fill(Pointer{});
        app.selectSources = 0;
      }
    }
    const Uint32 now = SDL_GetTicks();
    axes(app, std::min((now - last) / 1000.0f, 0.1f));
    last = now;
    if (smoke && smokeFrame == 2) trigger(app, 0, 1, true);
    if (smoke && smokeFrame == 15) trigger(app, 0, 1, false);
    draw(app);
    if (smoke && smokeFrame == 10) {
      int outputWidth = 0, outputHeight = 0;
      SDL_Surface* image = nullptr;
      if (SDL_GetRendererOutputSize(app.renderer, &outputWidth, &outputHeight) == 0)
        image = SDL_CreateRGBSurfaceWithFormat(0, outputWidth, outputHeight, 32, SDL_PIXELFORMAT_ARGB8888);
      if (!image || SDL_RenderReadPixels(app.renderer, nullptr, image->format->format, image->pixels, image->pitch) != 0 ||
          SDL_SaveBMP(image, argv[2]) != 0) {
        std::fprintf(stderr, "Smoke capture failed: %s\n", SDL_GetError());
        if (image) SDL_FreeSurface(image);
        SDL_CloseAudioDevice(app.audio);
        SDL_Quit();
        return 1;
      }
      SDL_FreeSurface(image);
    }
    if (smoke && ++smokeFrame == 25) app.running = false;
    SDL_Delay(8);
  }
  SDL_CloseAudioDevice(app.audio);
  if (app.controller) SDL_GameControllerClose(app.controller);
  SDL_DestroyRenderer(app.renderer);
  SDL_DestroyWindow(app.window);
  SDL_Quit();
  return 0;
}
