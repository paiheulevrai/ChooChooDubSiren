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
constexpr int parameterCount = 22, axisCount = 4, triggerCount = 4;
#ifdef __ANDROID__
constexpr int androidAudioSelected = 1, androidAudioError = 2, androidSampleSelected = 3;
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
  "air-horn.wav", "poweron.wav", "rewind.wav", "scratch.wav"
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
  std::shared_ptr<AudioBuffer> preview;
  uint64_t previewPosition = 0;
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
  bool pickerPreviewed = false;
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
  int logicalHeight = height;
  int theme = 0;
  int font = 0;
  int preset = 0;
  unsigned gateSources = 0;
  unsigned triggerHeld = 0;
  bool triggerBlocked = false;
  bool running = true;
  bool assignMode = false;
  bool portraitUi = false;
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
  auto* samples = reinterpret_cast<int16_t*>(stream);
  const int frames = length / 4;
  for (int frame = 0; frame < frames; ++frame) {
    float left = 0.0f, right = 0.0f;
    if (app.track && app.trackPlaying.load(std::memory_order_relaxed)) {
      if (app.trackPosition < app.track->frames()) {
        left += app.track->stereo[app.trackPosition * 2] / 32768.0f * app.trackVolume;
        right += app.track->stereo[app.trackPosition * 2 + 1] / 32768.0f * app.trackVolume;
        ++app.trackPosition;
      } else {
        app.trackPlaying.store(false, std::memory_order_relaxed);
      }
    }
    if (app.preview && app.previewPosition < app.preview->frames()) {
      left += app.preview->stereo[app.previewPosition * 2] / 32768.0f * 0.8f;
      right += app.preview->stereo[app.previewPosition * 2 + 1] / 32768.0f * 0.8f;
      ++app.previewPosition;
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
  app.siren.render(samples, static_cast<std::size_t>(frames), samples);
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

void stopPreview(App& app) {
  SDL_LockAudioDevice(app.audio);
  app.preview.reset();
  app.previewPosition = 0;
  SDL_UnlockAudioDevice(app.audio);
}

void previewPickerFile(App& app) {
  if (app.pickerTarget != 1 || app.pickerIndex < 0 ||
      app.pickerIndex >= static_cast<int>(app.pickerFiles.size())) return;
  stopPreview(app);
  AudioBuffer decoded;
  std::string error;
  if (!decodeAudioFile(app.pickerFiles[app.pickerIndex], decoded, error)) {
    app.status = error;
    app.pickerPreviewed = false;
    return;
  }
  SDL_LockAudioDevice(app.audio);
  app.preview = std::make_shared<AudioBuffer>(std::move(decoded));
  app.previewPosition = 0;
  SDL_UnlockAudioDevice(app.audio);
  app.pickerPreviewed = true;
  app.status = "SAMPLE PREVIEW";
}

void selectPickerIndex(App& app, int index) {
  if (index < 0 || index >= static_cast<int>(app.pickerFiles.size()) ||
      index == app.pickerIndex) return;
  app.pickerIndex = index;
  app.pickerPreviewed = false;
  previewPickerFile(app);
}

#ifdef __ANDROID__
void callAndroidPicker(App& app, const char* method, int pad = -1) {
  JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
  jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
  if (!env || !activity) { app.status = "ANDROID PICKER UNAVAILABLE"; return; }
  jclass activityClass = env->GetObjectClass(activity);
  jmethodID openPicker = env->GetMethodID(activityClass, method, pad < 0 ? "()V" : "(I)V");
  if (openPicker) {
    if (pad < 0) env->CallVoidMethod(activity, openPicker);
    else env->CallVoidMethod(activity, openPicker, static_cast<jint>(pad));
  }
  if (!openPicker || env->ExceptionCheck()) {
    if (env->ExceptionCheck()) env->ExceptionClear();
    app.status = "ANDROID PICKER FAILED";
  }
  env->DeleteLocalRef(activityClass);
  env->DeleteLocalRef(activity);
}
#endif

void openPicker(App& app, int target, int pad = 0) {
  refreshPicker(app);
  if (app.pickerFiles.empty()) {
#ifdef __ANDROID__
    if (target == 1) {
      callAndroidPicker(app, "openSamplePicker", pad);
      return;
    }
#endif
    app.status = "NO AUDIO FILES IN SAMPLES";
    return;
  }
  app.pickerTarget = target;
  app.pickerPad = pad;
  app.pickerOpen = true;
  app.pickerPreviewed = false;
  stopPreview(app);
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
  stopPreview(app);
  if (app.pickerTarget == 0) loadTrack(app, path);
  else loadPad(app, app.pickerPad, path);
}

void tapPickerFile(App& app, int index) {
  if (index < 0 || index >= static_cast<int>(app.pickerFiles.size())) return;
  if (app.pickerTarget == 0) {
    app.pickerIndex = index;
    choosePickerFile(app);
  } else if (index == app.pickerIndex && app.pickerPreviewed) {
    choosePickerFile(app);
  } else {
    app.pickerIndex = index;
    app.pickerPreviewed = false;
    previewPickerFile(app);
  }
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
  callAndroidPicker(app, "openAudioPicker");
#else
  openPicker(app, 0);
#endif
}

#ifdef __ANDROID__
void pushAndroidPickerEvent(int code, JNIEnv* env, jstring value, int pad = 0) {
  const char* text = env->GetStringUTFChars(value, nullptr);
  if (!text) return;
  std::string* payload = new (std::nothrow) std::string(text);
  env->ReleaseStringUTFChars(value, text);
  if (!payload) return;
  SDL_Event event{};
  event.type = SDL_USEREVENT;
  event.user.code = code;
  event.user.data1 = payload;
  event.user.data2 = reinterpret_cast<void*>(static_cast<intptr_t>(pad));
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
  const char* defaults[] = {"air-horn.wav", "poweron.wav", "rewind.wav", "scratch.wav"};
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
  const bool ready = app.pickerFiles.size() >= bundledSampleCount && allPadsLoaded &&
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

SDL_Rect samplePadRect(const App& app, int index) {
  if (app.portraitUi) {
    const int padWidth = (app.logicalWidth - 50) / 2;
    return {20 + (index % 2) * (padWidth + 10), 174 + (index / 2) * 72, padWidth, 62};
  }
  if (app.touchUi) {
    constexpr int margin = 20, gap = 8;
    const int padWidth = (app.logicalWidth - margin * 2 - gap * 3) / 4;
    return {margin + index * (padWidth + gap), 356, padWidth, 30};
  }
  return {20 + index * 151, 386, 145, 82};
}

SDL_Rect portraitSirenRect(const App& app, int index) {
  constexpr int margin = 20, gap = 12;
  const int padWidth = (app.logicalWidth - margin * 2 - gap) / 2;
  return {margin + (index % 2) * (padWidth + gap), 668 + (index / 2) * 164, padWidth, 150};
}

std::string sampleLabel(const std::string& filename, std::size_t maxLength = 8) {
  std::string name = std::filesystem::u8path(filename).stem().u8string();
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
  return name.substr(0, maxLength);
}

void arcadePad(SDL_Renderer* r, const SDL_Rect& pad, bool loaded, bool selected,
               const Palette& p) {
  const bool compact = pad.h < 50;
  const int shadow = compact ? 3 : 7;
  const int inset = compact ? 2 : 3;
  const int lampInset = compact ? 4 : 7;
  rect(r, pad.x, pad.y + shadow, pad.w, pad.h - shadow, p.edge);
  rect(r, pad.x, pad.y, pad.w, pad.h - shadow + 1, selected ? p.focus : p.chassis);
  rect(r, pad.x + inset, pad.y + inset, pad.w - inset * 2,
       pad.h - shadow - inset * 2, p.face);
  const SDL_Color lamp = loaded ? p.accent : p.muted;
  rect(r, pad.x + lampInset, pad.y + lampInset, pad.w - lampInset * 2,
       pad.h - shadow - lampInset * 2, lamp);
  if (!compact && loaded) {
    const SDL_Color shine{
        static_cast<Uint8>(std::min(255, static_cast<int>(lamp.r) + 52)),
        static_cast<Uint8>(std::min(255, static_cast<int>(lamp.g) + 52)),
        static_cast<Uint8>(std::min(255, static_cast<int>(lamp.b) + 52)), 255};
    rect(r, pad.x + lampInset + 2, pad.y + lampInset + 2,
         pad.w - (lampInset + 2) * 2, 3, shine);
  }
}

void sirenPad(SDL_Renderer* r, const SDL_Rect& pad, int index, bool selected,
              const Palette& p) {
  arcadePad(r, pad, true, selected, p);
  const SDL_Color label = p.label.r > 128 ? p.chassis : p.label;
  const bool compact = pad.w < 110;
  const int top = pad.y + (pad.h - (pad.h < 50 ? 3 : 7)) / 2 - 25;
  centeredText(r, pad.x + pad.w / 2, top,
               compact ? triggerNames[index] : "SIREN " + std::to_string(index + 1), label);
  centeredText(r, pad.x + pad.w / 2, top + 26,
               compact ? "PLAY" : "HOLD " + std::string(triggerNames[index]), label);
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
  app.portraitUi = app.touchUi && h > w;
  app.logicalHeight = app.portraitUi ? 1200 : height;
  app.logicalWidth = app.portraitUi ?
      std::clamp(static_cast<int>(std::round(1200.0 * w / h)), 400, 700) :
      (app.touchUi ? touchLogicalWidth(w, h) : width);
  return SDL_RenderSetLogicalSize(app.renderer, app.logicalWidth, app.logicalHeight) == 0;
}

void drawPortrait(App& app, SDL_Renderer* r, const Palette& p) {
  const int w = app.logicalWidth, h = app.logicalHeight;
  const SDL_Color title = p.label.r > 128 ? p.label : SDL_Color{230, 230, 220, 255};
  SDL_SetRenderDrawColor(r, p.background.r, p.background.g, p.background.b, 255);
  SDL_RenderClear(r);
  rect(r, 8, 8, w - 16, h - 16, p.edge);
  rect(r, 12, 12, w - 24, h - 24, p.chassis);
  rect(r, 12, 12, w - 24, 144, p.face);
  text(r, 24, 14, "CHOOCHOO DUB SIREN", title);
  text(r, 24, 38, std::string("PART ") + triggerNames[app.selectedInstrument], rastaGold);
  const char* names[] = {"INST", "COMMON", "STICKS", "MEDIA"};
  const int active = app.assignMode ? 2 : (app.page == 2 ? 3 : app.page);
  const int tabWidth = (w - 50) / 2;
  for (int i = 0; i < 4; ++i) {
    const int x = 20 + (i % 2) * (tabWidth + 10);
    const int y = 66 + (i / 2) * 42;
    panel(r, x, y, tabWidth, 38, i == active, p);
    centeredText(r, x + tabWidth / 2, y + 7, names[i], p.label);
  }
  const int stripeWidth = w - 24;
  const int redWidth = stripeWidth / 3, goldWidth = (stripeWidth + 2) / 3;
  rect(r, 12, 160, redWidth, 4, rastaRed);
  rect(r, 12 + redWidth, 160, goldWidth, 4, rastaGold);
  rect(r, 12 + redWidth + goldWidth, 160, stripeWidth - redWidth - goldWidth, 4, rastaGreen);

  if (app.assignMode) {
    const int innerWidth = w - 60;
    const int assignWidth = innerWidth * 45 / 100;
    const int rateWidth = 85;
    const int invertWidth = innerWidth - assignWidth - rateWidth - 16;
    for (int i = 0; i < axisCount; ++i) {
      const int y = 174 + i * 194;
      panel(r, 20, y, w - 40, 174, false, p);
      text(r, 32, y + 10, axisNames[i], p.label);
      const int assignX = 30, rateX = assignX + assignWidth + 8;
      const int invertX = rateX + rateWidth + 8;
      panel(r, assignX, y + 48, assignWidth, 112,
            app.selectedAxis == i && app.selectedAxisField == 0, p);
      panel(r, rateX, y + 48, rateWidth, 112,
            app.selectedAxis == i && app.selectedAxisField == 1, p);
      panel(r, invertX, y + 48, invertWidth, 112,
            app.selectedAxis == i && app.selectedAxisField == 2, p);
      centeredText(r, assignX + assignWidth / 2, y + 57, "ASSIGN", p.label);
      centeredText(r, assignX + assignWidth / 2, y + 103,
                   assignmentNames[app.assignments[i]], p.accent);
      centeredText(r, rateX + rateWidth / 2, y + 57, "RATE", p.label);
      centeredText(r, rateX + rateWidth / 2, y + 103,
                   std::to_string(app.axisRate[i]) + "%", p.accent);
      centeredText(r, invertX + invertWidth / 2, y + 57, "INVERT", p.label);
      centeredText(r, invertX + invertWidth / 2, y + 103,
                   app.axisInvert[i] ? "ON" : "OFF", p.accent);
    }
  } else if (app.page == 0) {
    for (int i = 0; i < triggerCount; ++i)
      sirenPad(r, portraitSirenRect(app, i), i,
               app.selection == 3 + i || app.triggers[i] != 0 ||
               app.selectedInstrument == i, p);
    panel(r, 20, 326, w - 40, 218, false, p);
    const char* controlNames[] = {"PITCH", "LFO RATE", "DEPTH"};
    const float values[] = {
        (app.patch.instruments[app.selectedInstrument].pitch - 80.0f) / 2920.0f,
        (app.patch.instruments[app.selectedInstrument].rate - 0.1f) / 29.9f,
        app.patch.instruments[app.selectedInstrument].depth / 3.0f};
    const int controlWidth = (w - 60) / 3;
    for (int i = 0; i < 3; ++i) {
      const int cx = 30 + i * controlWidth + controlWidth / 2;
      centeredText(r, cx, 338, controlNames[i], p.label);
      dial(r, cx, 418, values[i], p);
      centeredText(r, cx, 468, value(app, i), p.label);
    }
    const int optionWidth = (w - 52) / 3;
    const int optionIds[] = {16, 7, 8};
    const char* optionNames[] = {"WAVEFORM", "LFO WAVE", "RETRIG"};
    for (int i = 0; i < 3; ++i) {
      const int x = 20 + i * (optionWidth + 6);
      panel(r, x, 558, optionWidth, 90, app.selection == optionIds[i], p);
      centeredText(r, x + optionWidth / 2, 570, optionNames[i], p.label);
      centeredText(r, x + optionWidth / 2, 610, value(app, optionIds[i]), p.accent);
    }
    for (int i = 0; i < 4; ++i) {
      const SDL_Rect pad = samplePadRect(app, i);
      const bool loaded = !app.padNames[i].empty();
      arcadePad(r, pad, loaded, app.selection == 18 + i, p);
      const std::size_t maxLength = static_cast<std::size_t>(std::max(1, pad.w / 16 - 3));
      const std::string name = loaded ? sampleLabel(app.padNames[i], maxLength) : "EMPTY";
      const SDL_Color labelColor = loaded ? (app.theme == 0 ? p.chassis : p.label) : p.label;
      centeredText(r, pad.x + pad.w / 2, pad.y + 15,
                   std::to_string(i + 1) + " " + name, labelColor);
    }
  } else if (app.page == 1) {
    panel(r, 20, 174, w - 40, 145, app.selection == 9, p);
    centeredText(r, w / 2, 184, "MASTER VOLUME", p.label);
    dial(r, w / 2, 250, app.patch.volume / 0.5f, p);
    centeredText(r, w / 2, 288, value(app, 9), p.label);

    panel(r, 20, 337, w - 40, 230, false, p);
    centeredText(r, w / 2, 346, "COMMON DELAY", p.label);
    const int controlWidth = (w - 60) / 3;
    const int ids[] = {11, 12, 13};
    const char* controlNames[] = {"TIME", "FEEDBACK", "MIX"};
    const float controlValues[] = {(app.patch.echoTime - 0.05f) / 1.45f,
                                   app.patch.feedback / 0.85f, app.patch.echoMix / 0.75f};
    for (int i = 0; i < 3; ++i) {
      const int cx = 30 + i * controlWidth + controlWidth / 2;
      centeredText(r, cx, 376, controlNames[i], p.label);
      dial(r, cx, 443, controlValues[i], p);
      centeredText(r, cx, 490, value(app, ids[i]), p.label);
    }
    const int echoWidth = (w - 50) / 2;
    panel(r, 20, 578, echoWidth, 58, app.selection == 10, p);
    centeredText(r, 20 + echoWidth / 2, 595, std::string("ECHO ") + value(app, 10), p.accent);
    panel(r, 30 + echoWidth, 578, echoWidth, 58, false, p);
    centeredText(r, 30 + echoWidth + echoWidth / 2, 595, "TAP TEMPO", p.accent);
    panel(r, 20, 654, w - 40, 112, app.selection == 14, p);
    centeredText(r, w / 2, 666, "PRESET", p.label);
    centeredText(r, w / 2, 714, value(app, 14), p.accent);
    const int halfWidth = (w - 50) / 2;
    panel(r, 20, 784, halfWidth, 100, app.selection == 15, p);
    panel(r, 30 + halfWidth, 784, halfWidth, 100, app.selection == 17, p);
    centeredText(r, 20 + halfWidth / 2, 796, "THEME", p.label);
    centeredText(r, 20 + halfWidth / 2, 842, value(app, 15), p.accent);
    centeredText(r, 30 + halfWidth + halfWidth / 2, 796, "FONT", p.label);
    centeredText(r, 30 + halfWidth + halfWidth / 2, 842, value(app, 17), p.accent);
#ifdef __ANDROID__
    panel(r, 20, 904, w - 40, 60, false, p);
    centeredText(r, w / 2, 922, "SAMPLE FOLDER", p.label);
#endif
  } else {
    const int controlWidth = (w - 50) / 2;
    panel(r, 20, 174, w - 40, 294, false, p);
    text(r, 32, 188, "TRACK PLAYER", p.label);
    const std::size_t trackNameLength = static_cast<std::size_t>(std::max(1, (w - 64) / 16));
    text(r, 32, 220, app.trackName.substr(0, trackNameLength), p.accent);
    panel(r, 30, 260, controlWidth, 52, app.selection == 0, p);
    panel(r, 40 + controlWidth, 260, controlWidth, 52, app.selection == 1, p);
    centeredText(r, 30 + controlWidth / 2, 274, "OPEN TRACK", p.label);
    centeredText(r, 40 + controlWidth + controlWidth / 2, 274,
                 app.trackPlaying.load(std::memory_order_relaxed) ? "PAUSE" : "PLAY", p.label);
    panel(r, 30, 326, w - 60, 52, app.selection == 2, p);
    centeredText(r, w / 2, 340, "STOP", p.label);
    text(r, 30, 392, "VOLUME", p.label);
    rect(r, 30, 426, w - 60, 22, p.muted);
    rect(r, 30, 426, static_cast<int>((w - 60) * app.trackVolume), 22, p.accent);

    const int padWidth = (w - 50) / 2;
    for (int i = 0; i < 4; ++i) {
      const int x = 20 + (i % 2) * (padWidth + 10);
      const int y = 492 + (i / 2) * 184;
      panel(r, x, y, padWidth, 170, app.selection == 3 + i, p);
      centeredText(r, x + padWidth / 2, y + 18, "PAD " + std::to_string(i + 1), p.label);
      const std::string name = app.padNames[i].empty() ? "NO SAMPLE" :
          sampleLabel(app.padNames[i], static_cast<std::size_t>(std::max(1, padWidth / 16 - 2)));
      centeredText(r, x + padWidth / 2, y + 58, name, p.accent);
      panel(r, x + 8, y + 112, padWidth - 16, 42, app.selection == 3 + i, p);
      centeredText(r, x + padWidth / 2, y + 121, "LOAD", p.label);
    }
  }

  text(r, 24, h - 126, app.status, p.accent);
  const char* actions[] = {"PANIC", "EXIT", "LOAD", "SAVE"};
  const int actionWidth = (w - 58) / 4;
  const int actionY = h - 88;
  for (int i = 0; i < 4; ++i) {
    const int x = 20 + i * (actionWidth + 6);
    panel(r, x, actionY, actionWidth, 64, false, p);
    centeredText(r, x + actionWidth / 2, actionY + 19, actions[i], p.label);
  }
  if (app.pickerOpen) {
    const int boxWidth = w - 40;
    rect(r, 16, 218, boxWidth + 8, 544, p.edge);
    rect(r, 20, 222, boxWidth, 536, p.inset);
    centeredText(r, w / 2, 238, app.pickerTarget == 0 ? "SELECT TRACK" : "SELECT SAMPLE", p.label);
    const int visible = std::min(10, static_cast<int>(app.pickerFiles.size()));
    for (int row = 0; row < visible; ++row) {
      const int index = app.pickerOffset + row;
      if (index >= static_cast<int>(app.pickerFiles.size())) break;
      panel(r, 28, 274 + row * 42, w - 56, 38, index == app.pickerIndex, p);
      const std::string name = std::filesystem::u8path(app.pickerFiles[index]).filename().u8string();
      text(r, 38, 281 + row * 42, name.substr(0, static_cast<std::size_t>((w - 76) / 16)), p.accent);
    }
#ifdef __ANDROID__
    if (app.pickerTarget == 1) {
      panel(r, 28, 700, w - 56, 44, false, p);
      centeredText(r, w / 2, 710, "BROWSE DEVICE FILES", p.label);
    } else
#endif
      centeredText(r, w / 2, 704, app.pickerTarget == 1 ?
                   "TAP PREVIEW / TAP AGAIN LOAD" : "TAP A FILE  B CANCEL", p.label);
  }
  SDL_RenderPresent(r);
}

void draw(App& app) {
  SDL_Renderer* r = app.renderer;
  renderedFont = app.font;
  const Palette p = palette(app.theme);
  if (app.portraitUi) {
    drawPortrait(app, r, p);
    return;
  }
  SDL_SetRenderDrawColor(r, p.background.r, p.background.g, p.background.b, 255);
  SDL_RenderClear(r);
  rect(r, 8, 8, app.logicalWidth - 16, app.logicalHeight - 16, p.edge);
  rect(r, 12, 12, app.logicalWidth - 24, app.logicalHeight - 24, p.chassis);
  rect(r, 12, 12, app.logicalWidth - 24, 52, p.face);
  text(r, 24, 12, "CHOOCHOO DUB SIREN", p.label.r > 128 ? p.label : SDL_Color{230, 230, 220, 255});
  const SDL_Color headerAccent = rastaGold;
  if (app.touchUi) {
    const char* names[] = {"INST", "COMMON", "STICKS", "MEDIA"};
    const int active = app.assignMode ? 2 : (app.page == 2 ? 3 : app.page);
    for (int i = 0; i < 4; ++i) {
      const int x = 20 + i * 118;
      panel(r, x, 35, 114, 28, i == active, p);
      centeredText(r, x + 57, 38, names[i], p.label);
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
      sirenPad(r, {x, 70, 145, 55}, i,
               app.selection == 3 + i || app.triggers[i] != 0 ||
               app.selectedInstrument == i, p);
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
    for (int i = 0; i < 4; ++i) {
      const SDL_Rect pad = samplePadRect(app, i);
      const bool loaded = !app.padNames[i].empty();
      arcadePad(r, pad, loaded, app.selection == 18 + i, p);
      const std::size_t maxLabelLength = app.touchUi ?
          static_cast<std::size_t>(std::max(1, pad.w / 16 - 2)) : 8;
      const std::string name = app.padNames[i].empty() ? "EMPTY" :
                               sampleLabel(app.padNames[i], maxLabelLength);
      const SDL_Color labelColor = loaded ? (app.theme == 0 ? p.chassis : p.label) : p.label;
      if (app.touchUi) {
        centeredText(r, pad.x + pad.w / 2, pad.y + 3,
                     std::to_string(i + 1) + " " + name, labelColor);
      } else {
        centeredText(r, pad.x + pad.w / 2, pad.y + 7,
                     ("PAD " + std::to_string(i + 1)).c_str(), labelColor);
        centeredText(r, pad.x + pad.w / 2, pad.y + 32, name, labelColor);
        centeredText(r, pad.x + pad.w / 2, pad.y + 55, "A PLAY", labelColor);
      }
    }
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
    panel(r, 187, 251, 205, 29, app.selection == 10, p);
    text(r, 202, 253, "ECHO", p.label);
    text(r, 320, 253, value(app, 10), p.accent);
    panel(r, 402, 251, 205, 29, false, p);
    centeredText(r, 504, 253, "TAP TEMPO", p.accent);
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
#ifdef __ANDROID__
    panel(r, 20, 356, 250, 29, false, p);
    centeredText(r, 145, 359, "SAMPLE FOLDER", p.label);
#endif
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
    text(r, 26, 188, "VOL", p.label);
    rect(r, 80, 190, 517, 16, p.muted);
    rect(r, 80, 190, static_cast<int>(517 * app.trackVolume), 16, p.accent);
    panel(r, 20, 222, 600, 126, false, p);
    centeredText(r, 320, 224, "SAMPLE PADS - LOAD / REPLACE", p.label);
    for (int i = 0; i < 4; ++i) {
      const int x = 23 + i * 150;
      panel(r, x, 246, 145, 98, app.selection == 3 + i, p);
      centeredText(r, x + 72, 250, ("PAD " + std::to_string(i + 1)).c_str(), p.label);
      centeredText(r, x + 72, 275, app.padNames[i].empty() ? "NO SAMPLE" :
                   sampleLabel(app.padNames[i]), p.accent);
      panel(r, x + 7, 310, 131, 28, app.selection == 3 + i, p);
      centeredText(r, x + 72, 313, "LOAD", p.label);
    }
  }

  if (app.touchUi && app.logicalWidth >= 800) {
    panel(r, 640, 70, app.logicalWidth - 660, 284, false, p);
    if (app.logicalWidth >= 800 + 84)
      centeredText(r, (app.logicalWidth + 620) / 2, 77, "LIVE PADS", p.label);
    for (int i = 0; i < triggerCount; ++i) {
      const SDL_Rect pad = livePadRect(app, i);
      sirenPad(r, pad, i, app.triggers[i] != 0, p);
    }
  }

  if (!app.touchUi || app.page != 0) {
#ifdef __ANDROID__
    if (!app.assignMode && app.page == 1) text(r, 280, 359, app.status.substr(0, 22), p.accent);
    else
#endif
      text(r, 24, 359, app.status, p.accent);
  }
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
#ifdef __ANDROID__
    if (app.pickerTarget == 1) {
      panel(r, 150, 326, 340, 24, false, p);
      centeredText(r, 320, 326, "BROWSE DEVICE FILES", p.label);
    } else
#endif
      centeredText(r, 320, 336, app.pickerTarget == 1 ?
                   (app.touchUi ? "TAP PREVIEW / AGAIN LOAD" : "UP/DOWN PREVIEW  A LOAD  B CANCEL") :
                   "UP/DOWN SELECT  A LOAD  B CANCEL", p.label);
  }
  if (app.touchUi) {
    for (int i = 0; i < triggerCount; ++i) {
      const int x = 20 + i * 70;
      sirenPad(r, {x, 389, 65, 72}, i, app.triggers[i] != 0, p);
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
  } else if (app.page != 0) {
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
    {10, 15, 14, 17}, {0, 18, 16, 7}, {10, 17, 15, 17},
    {16, 18, 18, 19}, {7, 19, 18, 20}, {8, 20, 19, 21}, {8, 21, 20, 21}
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
#ifdef __ANDROID__
  if (down && app.pickerOpen && app.pickerTarget == 1 && button == SDL_CONTROLLER_BUTTON_X) {
    stopPreview(app);
    app.pickerPreviewed = false;
    callAndroidPicker(app, "openSamplePicker", app.pickerPad);
    return;
  }
#endif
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
      else if (app.selection >= 3 && app.selection <= 6) openPicker(app, 1, app.selection - 3);
    } else if (app.page == 0 && app.selection >= 18 && app.selection <= 21)
      playPad(app, app.selection - 18);
    else if (app.selection == 14) {
      if (!app.editWithSelect && !app.selectSources) recall(app);
      else saveSelectedPreset(app);
    } else if (app.selection == 8 || app.selection == 10 || app.selection == 15 || app.selection == 17)
      adjust(app, app.selection, 1);
    return;
  }
  if (!down) return;
  if (button == SDL_CONTROLLER_BUTTON_B) {
    if (app.pickerOpen) {
      app.pickerOpen = false;
      stopPreview(app);
    }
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
    selectPickerIndex(app, std::clamp(app.pickerIndex + delta, 0,
                                      static_cast<int>(app.pickerFiles.size()) - 1));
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
      if (app.page == 0 && app.selection >= 18) return;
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

void portraitPointerDown(App& app, Pointer& pointer, unsigned source, float x, float y) {
  const int w = app.logicalWidth;
  if (inside(x, y, 20, 66, w - 40, 80)) {
    const int tabWidth = (w - 50) / 2;
    const int col = static_cast<int>((x - 20) / (tabWidth + 10));
    const int row = static_cast<int>((y - 66) / 42);
    if (col < 2 && row < 2 &&
        inside(x, y, 20 + col * (tabWidth + 10), 66 + row * 42, tabWidth, 38))
      selectScreen(app, row * 2 + col);
    return;
  }

  const int actionWidth = (w - 58) / 4;
  const int actionY = app.logicalHeight - 88;
  if (inside(x, y, 20, actionY, w - 40, 64)) {
    const int index = std::clamp(static_cast<int>((x - 20) / (actionWidth + 6)), 0, 3);
    if (index == 0) panic(app);
    else if (index == 1) app.running = false;
    else if (index == 2) recall(app);
    else saveSelectedPreset(app);
    return;
  }

  if (app.assignMode) {
    const int innerWidth = w - 60;
    const int assignWidth = innerWidth * 45 / 100;
    const int rateWidth = 85;
    const int rateX = 30 + assignWidth + 8;
    const int invertX = rateX + rateWidth + 8;
    for (int i = 0; i < axisCount; ++i) {
      const int yRow = 174 + i * 194;
      if (!inside(x, y, 20, yRow, w - 40, 174)) continue;
      app.selectedAxis = i;
      if (inside(x, y, 30, yRow + 48, assignWidth, 112)) {
        app.selectedAxisField = 0;
        adjustAxis(app, i, 0, 1);
      } else if (inside(x, y, rateX, yRow + 48, rateWidth, 112)) {
        app.selectedAxisField = 1;
        adjustAxis(app, i, 1, 1);
      } else if (inside(x, y, invertX, yRow + 48, innerWidth - assignWidth - rateWidth - 16, 112)) {
        app.selectedAxisField = 2;
        adjustAxis(app, i, 2, 1);
      }
      return;
    }
    return;
  }

  if (app.page == 0) {
    for (int i = 0; i < triggerCount; ++i) {
      const SDL_Rect pad = portraitSirenRect(app, i);
      if (inside(x, y, pad.x, pad.y, pad.w, pad.h)) {
        app.selection = 3 + i;
        pointer.trigger = i;
        trigger(app, i, source, true);
        return;
      }
    }
    for (int i = 0; i < 4; ++i) {
      const SDL_Rect pad = samplePadRect(app, i);
      if (inside(x, y, pad.x, pad.y, pad.w, pad.h)) {
        app.selection = 18 + i;
        playPad(app, i);
        return;
      }
    }
    if (inside(x, y, 20, 326, w - 40, 218)) {
      const int colWidth = (w - 60) / 3;
      const int index = std::clamp(static_cast<int>((x - 30) / colWidth), 0, 2);
      app.selection = index;
      pointer.control = index;
      return;
    }
    const int optionWidth = (w - 52) / 3;
    for (int i = 0; i < 3; ++i) {
      const int xOption = 20 + i * (optionWidth + 6);
      if (inside(x, y, xOption, 558, optionWidth, 90)) {
        const int options[] = {16, 7, 8};
        app.selection = options[i];
        adjust(app, options[i], 1);
        return;
      }
    }
  } else if (app.page == 1) {
#ifdef __ANDROID__
    if (inside(x, y, 20, 904, w - 40, 60)) {
      callAndroidPicker(app, "openSampleFolderPicker");
      return;
    }
#endif
    if (inside(x, y, 20, 174, w - 40, 145)) {
      app.selection = pointer.control = 9;
    } else if (inside(x, y, 20, 337, w - 40, 230)) {
      const int controlWidth = (w - 60) / 3;
      const int index = std::clamp(static_cast<int>((x - 30) / controlWidth), 0, 2);
      app.selection = pointer.control = 11 + index;
    } else if (inside(x, y, 30 + (w - 50) / 2, 578, (w - 50) / 2, 58)) {
      app.selection = 11;
      tapTempo(app, SDL_GetTicks());
    } else if (inside(x, y, 20, 578, (w - 50) / 2, 58)) {
      app.selection = 10;
      adjust(app, 10, 1);
    } else if (inside(x, y, 20, 654, w - 40, 112)) {
      app.selection = 14;
      if (x < 20 + (w - 40) / 3) adjust(app, 14, -1);
      else if (x >= w - 20 - (w - 40) / 3) adjust(app, 14, 1);
      else recall(app);
    } else if (inside(x, y, 20, 784, (w - 50) / 2, 100)) {
      app.selection = 15;
      adjust(app, 15, 1);
    } else if (inside(x, y, 30 + (w - 50) / 2, 784, (w - 50) / 2, 100)) {
      app.selection = 17;
      adjust(app, 17, 1);
    }
  } else if (app.page == 2) {
    const int controlWidth = (w - 50) / 2;
    if (inside(x, y, 30, 260, controlWidth, 52)) {
      app.selection = 0;
      openTrackPicker(app);
    } else if (inside(x, y, 40 + controlWidth, 260, controlWidth, 52)) {
      app.selection = 1;
      toggleTrack(app);
    } else if (inside(x, y, 30, 326, w - 60, 52)) {
      app.selection = 2;
      stopTrack(app);
    } else if (inside(x, y, 30, 426, w - 60, 22)) {
      SDL_LockAudioDevice(app.audio);
      app.trackVolume = std::clamp((x - 30) / static_cast<float>(w - 60), 0.0f, 1.0f);
      SDL_UnlockAudioDevice(app.audio);
    } else {
      const int padWidth = (w - 50) / 2;
      for (int i = 0; i < 4; ++i) {
        const int xPad = 20 + (i % 2) * (padWidth + 10);
        const int yPad = 492 + (i / 2) * 184;
        if (inside(x, y, xPad, yPad, padWidth, 170)) {
          app.selection = 3 + i;
          openPicker(app, 1, i);
          return;
        }
      }
    }
  }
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
#ifdef __ANDROID__
    if (app.pickerTarget == 1 &&
        ((app.portraitUi && inside(x, y, 28, 700, app.logicalWidth - 56, 44)) ||
         (!app.portraitUi && inside(x, y, 150, 326, 340, 24)))) {
      stopPreview(app);
      app.pickerPreviewed = false;
      callAndroidPicker(app, "openSamplePicker", app.pickerPad);
      return;
    }
#endif
    if (app.portraitUi && inside(x, y, 28, 274, app.logicalWidth - 56, 420)) {
      const int row = static_cast<int>((y - 274) / 42);
      const int index = app.pickerOffset + row;
      if (row >= 0 && row < 10 && index < static_cast<int>(app.pickerFiles.size())) {
        tapPickerFile(app, index);
      }
    } else if (!app.portraitUi && inside(x, y, 84, 104, 472, 220)) {
      const int row = static_cast<int>((y - 104) / 22);
      const int index = app.pickerOffset + row;
      if (row >= 0 && row < 10 && index < static_cast<int>(app.pickerFiles.size())) {
        tapPickerFile(app, index);
      }
    } else {
      app.pickerOpen = false;
      stopPreview(app);
    }
    return;
  }

  if (app.portraitUi) {
    portraitPointerDown(app, pointer, source, x, y);
    return;
  }

#ifdef __ANDROID__
  if (!app.assignMode && app.page == 1 && inside(x, y, 20, 356, 250, 29)) {
    callAndroidPicker(app, "openSampleFolderPicker");
    return;
  }
#endif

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

  if (app.page == 0) {
    for (int i = 0; i < 4; ++i) {
      const SDL_Rect pad = samplePadRect(app, i);
      if (inside(x, y, pad.x, pad.y, pad.w, pad.h)) {
        app.selection = 18 + i;
        playPad(app, i);
        return;
      }
    }
  }

  if (app.touchUi && inside(x, y, 20, 35, 382, 28)) {
    const int screen = static_cast<int>((x - 20) / 118);
    if (screen < 4 && inside(x, y, 20 + screen * 118, 35, 114, 28) &&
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
    } else if (inside(x, y, 80, 190, 517, 16)) {
      SDL_LockAudioDevice(app.audio);
      app.trackVolume = std::clamp((x - 80) / 517.0f, 0.0f, 1.0f);
      SDL_UnlockAudioDevice(app.audio);
    } else {
      for (int i = 0; i < 4; ++i) {
        const int xPad = 23 + i * 150;
        if (inside(x, y, xPad, 246, 145, 98)) {
          app.selection = 3 + i;
          openPicker(app, 1, i);
          return;
        }
      }
    }
  } else if (app.page == 0) {
    for (int i = 0; i < 4; ++i) {
      const SDL_Rect pad = samplePadRect(app, i);
      if (inside(x, y, pad.x, pad.y, pad.w, pad.h)) {
        app.selection = 18 + i;
        playPad(app, i);
        return;
      }
    }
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
    if (inside(x, y, 187, 251, 205, 29)) { app.selection = 10; adjust(app, 10, 1); }
    else if (inside(x, y, 402, 251, 205, 29)) { app.selection = 11; tapTempo(app, SDL_GetTicks()); }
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

extern "C" JNIEXPORT void JNICALL
Java_org_libsdl_app_SirenActivity_nativeSampleFileSelected(JNIEnv* env, jclass, jstring path, jint pad) {
  pushAndroidPickerEvent(androidSampleSelected, env, path, pad);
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
  Uint32 windowFlags = (app.touchUi || std::getenv("DUBSIREN_HANDHELD")) ?
                       SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_RESIZABLE;
#ifdef __ANDROID__
  // SDL otherwise locks a fullscreen window to its initial orientation.
  windowFlags |= SDL_WINDOW_RESIZABLE;
#endif
  app.window = SDL_CreateWindow("ChooChoo Dub Siren", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                width, height, windowFlags);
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
               (event.user.code == androidAudioSelected || event.user.code == androidAudioError ||
                event.user.code == androidSampleSelected)) {
        std::unique_ptr<std::string> payload(static_cast<std::string*>(event.user.data1));
        if (event.user.code == androidAudioSelected) loadTrack(app, *payload);
        else if (event.user.code == androidSampleSelected) {
          const intptr_t pad = reinterpret_cast<intptr_t>(event.user.data2);
          if (pad >= 0 && pad < 4) {
            app.pickerOpen = false;
            stopPreview(app);
            loadPad(app, static_cast<int>(pad), *payload);
          } else app.status = "INVALID SAMPLE PAD";
        }
        else app.status = *payload;
      }
#endif
      else if (event.type == SDL_FINGERDOWN || event.type == SDL_FINGERMOTION ||
               event.type == SDL_FINGERUP) {
        const SDL_TouchFingerEvent& finger = event.tfinger;
        if (finger.touchId == SDL_MOUSE_TOUCHID) continue;
        if (event.type == SDL_FINGERDOWN)
          pointerDown(app, false, finger.touchId, finger.fingerId,
                      finger.x * app.logicalWidth, finger.y * app.logicalHeight);
        else if (event.type == SDL_FINGERMOTION)
          pointerMove(app, false, finger.touchId, finger.fingerId,
                      finger.y * app.logicalHeight);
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
