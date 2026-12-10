#include "launcher/game_api.hpp"
#include "recomp_input.h"
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#ifndef GAME_LAUNCHER_PROJECT_NAME
#define GAME_LAUNCHER_PROJECT_NAME "Oink2600Recomp"
#endif

namespace {
constexpr std::size_t kActionCount = 18;
constexpr std::size_t kGamepadActionCount = 10;
constexpr std::uint32_t kConsoleSwitchPulseMaxFrames=180;
constexpr std::uint32_t kConsoleSwitchPulseFramesAfterRead=8;
constexpr std::uint32_t kStartupResetDelayFrames=60;
constexpr const char* kActionNames[kActionCount] = {
  "Joystick 1 Up","Joystick 1 Down","Joystick 1 Left","Joystick 1 Right","Joystick 1 Fire",
  "Joystick 2 Up","Joystick 2 Down","Joystick 2 Left","Joystick 2 Right","Joystick 2 Fire",
  "Paddle 1 Decrease","Paddle 1 Increase","Paddle 2 Decrease","Paddle 2 Increase",
  "Paddle 3 Decrease","Paddle 3 Increase","Paddle 4 Decrease","Paddle 4 Increase"
};
constexpr SDL_Scancode kDefaultKeys[kActionCount] = {
  SDL_SCANCODE_UP,SDL_SCANCODE_DOWN,SDL_SCANCODE_LEFT,SDL_SCANCODE_RIGHT,SDL_SCANCODE_SPACE,
  SDL_SCANCODE_W,SDL_SCANCODE_S,SDL_SCANCODE_A,SDL_SCANCODE_D,SDL_SCANCODE_F,
  SDL_SCANCODE_J,SDL_SCANCODE_L,SDL_SCANCODE_I,SDL_SCANCODE_K,
  SDL_SCANCODE_KP_4,SDL_SCANCODE_KP_6,SDL_SCANCODE_KP_8,SDL_SCANCODE_KP_2
};
// This must stay at 10 entries: Settings::buttons has 10 entries.
constexpr SDL_GamepadButton kDefaultButtons[kGamepadActionCount] = {
  SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,
  SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
  SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
  SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,SDL_GAMEPAD_BUTTON_BACK,
  SDL_GAMEPAD_BUTTON_START,SDL_GAMEPAD_BUTTON_EAST
};
constexpr SDL_GamepadAxis kDefaultPaddleAxes[4] = {
  SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,
  SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY
};
constexpr SDL_DialogFileFilter kRomFileFilters[] = {
  {"Atari 2600 ROM files","a26;bin;rom"},{"All files","*"}
};

struct Settings {
  bool integer_scale{false};
  bool linear_filter{false};
  bool scanlines{false};
  bool fullscreen{false};
  bool muted{false};
  bool left_difficulty_b{true};
  bool right_difficulty_b{true};
  float volume{0.8F};
  std::array<SDL_Scancode,kActionCount> keys{};
  std::array<SDL_GamepadButton,kGamepadActionCount> buttons{};
  std::array<int,kGamepadActionCount> joystick_buttons{};
  std::array<SDL_GamepadAxis,4> paddle_axes{};
};
struct FileDialogResult {
  std::mutex mutex;
  bool ready{false};
  std::string path;
  std::string error;
};
struct AppState {
  std::unique_ptr<recomp::Game> game;
  SDL_Window* window{};
  SDL_Gamepad* gamepad{};
  SDL_Joystick* joystick{};
  SDL_Texture* texture{};
  std::uint32_t texture_width{};
  std::uint32_t texture_height{};
  Settings settings;
  std::array<bool,kActionCount> key_down{};
  // Preserve a tap until one emulated frame consumes it. SDL can deliver a
  // down+up pair between two 60 Hz game frames, which held-state alone loses.
  std::array<bool,kActionCount> action_pressed_latch{};
  std::array<std::uint8_t,4> paddle_values{128,128,128,128};
  ri_context* input_core{};
  std::uint32_t last_host_actions{};
  std::array<bool,5> last_sdl_player1_keys{};
  std::uint32_t last_sdl_device_buttons{};
  std::string input_device_name{"Keyboard"};
  recomp::InputDiagnostics input_trace{};
  int capture_key{-1};
  int capture_button{-1};
  int capture_joystick_button{-1};
  bool running{true};
  bool in_game{false};
  bool show_menu{true};
  bool game_started{false};
  bool paused{false};
  // The Atari Reset switch is a software-readable SWCHB input, not a CPU
  // reset line. Let the ROM finish booting before asserting it.
  std::uint32_t startup_reset_delay_frames{};
  std::uint32_t reset_frames_remaining{};
  std::uint64_t reset_asserted_reads_before{};
  bool reset_seen_by_rom{false};
  bool reset_timed_out{false};
  bool pending_select_pulse{false};
  bool rom_valid{false};
  std::string rom_path;
  std::string rom_status{"No game dump selected."};
  std::string runtime_error;
  std::filesystem::path preferences_file;
  FileDialogResult dialog_result;
};

std::filesystem::path preferences_path() {
  char* base = SDL_GetPrefPath("OinkRecomp",GAME_LAUNCHER_PROJECT_NAME);
  if (!base) return {};
  const auto result = std::filesystem::path(base)/"settings.ini";
  SDL_free(base);
  return result;
}
void request_console_reset(AppState& state) {
  // Hold Reset until Oink actually samples SWCHB bit 0 low. Allow up to
  // three seconds in case the game polls the console switches infrequently.
  state.reset_asserted_reads_before=state.input_trace.reset_asserted_reads;
  state.reset_seen_by_rom=false;
  state.reset_timed_out=false;
  state.reset_frames_remaining=kConsoleSwitchPulseMaxFrames;
}
void set_default_controls(Settings& settings) {
  std::copy(std::begin(kDefaultKeys),std::end(kDefaultKeys),settings.keys.begin());
  std::copy(std::begin(kDefaultButtons),std::end(kDefaultButtons),settings.buttons.begin());
  settings.joystick_buttons.fill(-1);
  settings.joystick_buttons[4]=0; // First raw joystick button is the conventional fire button.
  std::copy(std::begin(kDefaultPaddleAxes),std::end(kDefaultPaddleAxes),settings.paddle_axes.begin());
}
void save_settings(const AppState& state) {
  if (state.preferences_file.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(state.preferences_file.parent_path(),ec);
  std::ofstream out(state.preferences_file,std::ios::trunc);
  if (!out) return;
  out << "integer_scale=" << state.settings.integer_scale << '\n'
      << "linear_filter=" << state.settings.linear_filter << '\n'
      << "scanlines=" << state.settings.scanlines << '\n'
      << "fullscreen=" << state.settings.fullscreen << '\n'
      << "muted=" << state.settings.muted << '\n'
      << "left_difficulty_b=" << state.settings.left_difficulty_b << '\n'
      << "right_difficulty_b=" << state.settings.right_difficulty_b << '\n'
      << "volume=" << state.settings.volume << '\n'
      << "game_file=" << state.rom_path << '\n';
  for (std::size_t i=0;i<state.settings.keys.size();++i)
    out << "key_" << i << '=' << static_cast<int>(state.settings.keys[i]) << '\n';
  for (std::size_t i=0;i<state.settings.buttons.size();++i)
    out << "button_" << i << '=' << static_cast<int>(state.settings.buttons[i]) << '\n';
  for (std::size_t i=0;i<state.settings.joystick_buttons.size();++i)
    out << "joystick_button_" << i << '=' << state.settings.joystick_buttons[i] << '\n';
  for (std::size_t i=0;i<state.settings.paddle_axes.size();++i)
    out << "paddle_axis_" << i << '=' << static_cast<int>(state.settings.paddle_axes[i]) << '\n';
}
void load_settings(AppState& state) {
  set_default_controls(state.settings);
  state.preferences_file = preferences_path();
  std::ifstream in(state.preferences_file);
  std::string line;
  while (std::getline(in,line)) {
    const auto sep=line.find('=');
    if (sep==std::string::npos) continue;
    const auto key=line.substr(0,sep);
    const auto value=line.substr(sep+1);
    try {
      if (key=="integer_scale") state.settings.integer_scale=std::stoi(value)!=0;
      else if (key=="linear_filter") state.settings.linear_filter=std::stoi(value)!=0;
      else if (key=="scanlines") state.settings.scanlines=std::stoi(value)!=0;
      else if (key=="fullscreen") state.settings.fullscreen=std::stoi(value)!=0;
      else if (key=="muted") state.settings.muted=std::stoi(value)!=0;
      else if (key=="left_difficulty_b") state.settings.left_difficulty_b=std::stoi(value)!=0;
      else if (key=="right_difficulty_b") state.settings.right_difficulty_b=std::stoi(value)!=0;
      else if (key=="volume") state.settings.volume=std::clamp(std::stof(value),0.0F,2.0F);
      else if (key=="game_file") state.rom_path=value;
      else if (key.rfind("key_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(4)));
        const auto v=std::stoi(value);
        if (i<state.settings.keys.size() && v>=0 && v<SDL_SCANCODE_COUNT)
          state.settings.keys[i]=static_cast<SDL_Scancode>(v);
      } else if (key.rfind("button_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(7)));
        const auto v=std::stoi(value);
        if (i<state.settings.buttons.size() && v>=0 && v<SDL_GAMEPAD_BUTTON_COUNT)
          state.settings.buttons[i]=static_cast<SDL_GamepadButton>(v);
      } else if (key.rfind("joystick_button_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(16)));
        const auto v=std::stoi(value);
        if (i<state.settings.joystick_buttons.size() && v>=-1 && v<256)
          state.settings.joystick_buttons[i]=v;
      } else if (key.rfind("paddle_axis_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(12)));
        const auto v=std::stoi(value);
        if (i<state.settings.paddle_axes.size() && v>=0 && v<SDL_GAMEPAD_AXIS_COUNT)
          state.settings.paddle_axes[i]=static_cast<SDL_GamepadAxis>(v);
      }
    } catch (...) {}
  }
}
const char* button_name(SDL_GamepadButton button) {
  switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:return "South";
    case SDL_GAMEPAD_BUTTON_EAST:return "East";
    case SDL_GAMEPAD_BUTTON_WEST:return "West";
    case SDL_GAMEPAD_BUTTON_NORTH:return "North";
    case SDL_GAMEPAD_BUTTON_BACK:return "Back";
    case SDL_GAMEPAD_BUTTON_START:return "Start";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:return "L3";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:return "R3";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:return "L1";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:return "R1";
    case SDL_GAMEPAD_BUTTON_DPAD_UP:return "D-pad Up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:return "D-pad Down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:return "D-pad Left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:return "D-pad Right";
    default:return "Unmapped";
  }
}
bool axis_negative(Sint16 value) { return value < -12000; }
bool axis_positive(Sint16 value) { return value > 12000; }
std::uint8_t axis_to_paddle(Sint16 value,SDL_GamepadAxis axis) {
  if (axis==SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis==SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
    return static_cast<std::uint8_t>(
      (static_cast<std::uint32_t>(std::max<Sint16>(0,value))*255U)/32767U);
  return static_cast<std::uint8_t>(
    (static_cast<std::uint32_t>(static_cast<int>(value)+32768)*255U)/65535U);
}
void configure_input_profile(AppState& state,bool has_device) {
  if (!state.input_core) return;
  ri_player profile{};
  if (!ri_get_player(state.input_core,0,&profile)) return;
  profile.sources=RI_SOURCE_KEYBOARD|(has_device?RI_SOURCE_GAMEPAD:RI_SOURCE_NONE);
  profile.deadzone_pct=25;
  profile.deadzone_raw=0;
  for (std::size_t i=0;i<kActionCount;++i) {
    const auto key=static_cast<unsigned>(state.settings.keys[i]);
    profile.key_binding[i]=key<RI_MAX_KEYS?static_cast<std::uint16_t>(key):0;
    profile.pad_binding[i]=0;
    if (i<kGamepadActionCount) {
      if (state.gamepad) {
        const auto button=static_cast<unsigned>(state.settings.buttons[i]);
        if (button<32U) profile.pad_binding[i]=RI_BUTTON(button);
      } else if (state.joystick) {
        const int button=state.settings.joystick_buttons[i];
        if (button>=0&&button<32) profile.pad_binding[i]=RI_BUTTON(static_cast<unsigned>(button));
      }
    }
  }
  (void)ri_configure(state.input_core,0,&profile);
}
std::size_t update_input_snapshot(AppState& state,std::array<ri_device,1>& devices,
                                  std::array<std::uint8_t,RI_MAX_KEYS>& keys) {
  int key_count=0;
  const bool* physical_keys=SDL_GetKeyboardState(&key_count);
  if (physical_keys&&key_count>0) {
    const auto count=std::min<std::size_t>(static_cast<std::size_t>(key_count),keys.size());
    for (std::size_t i=0;i<count;++i) keys[i]=physical_keys[i]?1U:0U;
  }
  for (std::size_t i=0;i<state.last_sdl_player1_keys.size();++i) {
    const auto key=static_cast<unsigned>(state.settings.keys[i]);
    state.last_sdl_player1_keys[i]=physical_keys&&key<static_cast<unsigned>(key_count)&&
        key<SDL_SCANCODE_COUNT&&physical_keys[key]!=0;
  }
  state.last_sdl_device_buttons=0;
  // Preserve short key taps and gamepad-button taps that happen between two
  // emulated frames. The core consumes the resulting host-owned snapshot.
  for (std::size_t i=0;i<kActionCount;++i) {
    const auto key=static_cast<unsigned>(state.settings.keys[i]);
    if ((state.key_down[i]||state.action_pressed_latch[i])&&key<keys.size())
      keys[key]=1;
  }

  std::size_t count=0;
  ri_device device{};
  if (state.gamepad) {
    const SDL_JoystickID id=SDL_GetGamepadID(state.gamepad);
    if (id>=0) {
      device.id=static_cast<std::uint32_t>(id);
      const char* name=SDL_GetGamepadName(state.gamepad);
      if (name) SDL_strlcpy(device.name,name,sizeof(device.name));
      const SDL_GUID guid=SDL_GetGamepadGUIDForID(id);
      SDL_GUIDToString(guid,device.guid,static_cast<int>(sizeof(device.guid)));
      for (unsigned button=0;button<static_cast<unsigned>(SDL_GAMEPAD_BUTTON_COUNT)&&button<32U;++button) {
        if (SDL_GetGamepadButton(state.gamepad,static_cast<SDL_GamepadButton>(button)))
          device.buttons|=1U<<button;
      }
      for (unsigned axis=0;axis<RI_MAX_AXES&&axis<static_cast<unsigned>(SDL_GAMEPAD_AXIS_COUNT);++axis)
        device.axes[axis]=static_cast<std::int16_t>(
          SDL_GetGamepadAxis(state.gamepad,static_cast<SDL_GamepadAxis>(axis)));
      devices[0]=device;
      count=1;
      state.last_sdl_device_buttons=device.buttons;
      state.input_device_name=name?name:"Gamepad";
    }
  } else if (state.joystick) {
    const SDL_JoystickID id=SDL_GetJoystickID(state.joystick);
    if (id>=0) {
      device.id=static_cast<std::uint32_t>(id);
      const char* name=SDL_GetJoystickName(state.joystick);
      if (name) SDL_strlcpy(device.name,name,sizeof(device.name));
      const SDL_GUID guid=SDL_GetJoystickGUID(state.joystick);
      SDL_GUIDToString(guid,device.guid,static_cast<int>(sizeof(device.guid)));
      const int button_count=std::min(SDL_GetNumJoystickButtons(state.joystick),32);
      for (int button=0;button<button_count;++button) {
        if (SDL_GetJoystickButton(state.joystick,button))
          device.buttons|=1U<<static_cast<unsigned>(button);
      }
      const int axis_count=std::min(SDL_GetNumJoystickAxes(state.joystick),RI_MAX_AXES);
      for (int axis=0;axis<axis_count;++axis)
        device.axes[static_cast<std::size_t>(axis)]=static_cast<std::int16_t>(
          SDL_GetJoystickAxis(state.joystick,axis));
      devices[0]=device;
      count=1;
      state.last_sdl_device_buttons=device.buttons;
      state.input_device_name=name?name:"Raw controller";
    }
  } else {
    state.input_device_name="Keyboard";
  }

  if (!state.input_core) return count;
  ri_update(state.input_core,count?devices.data():nullptr,count,keys.data(),keys.size());
  ri_player profile{};
  if (ri_get_player(state.input_core,0,&profile)) {
    std::uint32_t selected_id=0;
    const bool assigned=ri_player_device_id(state.input_core,0,&selected_id)!=0;
    const bool same_device=count&&assigned&&selected_id==devices[0].id;
    if (count&&!same_device)
      (void)ri_assign(state.input_core,0,RI_SOURCE_KEYBOARD|RI_SOURCE_GAMEPAD,devices[0].id);
    else if (!count&&profile.sources!=(RI_SOURCE_KEYBOARD))
      (void)ri_assign(state.input_core,0,RI_SOURCE_KEYBOARD,0);
  }
  configure_input_profile(state,count!=0);
  return count;
}
recomp::InputState make_input(AppState& state) {
  recomp::InputState input;
  std::array<ri_device,1> devices{};
  std::array<std::uint8_t,RI_MAX_KEYS> keys{};
  (void)update_input_snapshot(state,devices,keys);
  // Read the mapped controls directly from the live SDL snapshot as well as
  // the shared input core. This keeps the native Atari game responsive even
  // when a platform's SDL device/source assignment differs from the core's
  // preferred source policy.
  std::uint32_t actions=state.input_core?ri_sample(state.input_core,0):0U;
  for (std::size_t i=0;i<kActionCount;++i) {
    const auto key=static_cast<unsigned>(state.settings.keys[i]);
    bool pressed=state.key_down[i]||state.action_pressed_latch[i]||
        (key<keys.size()&&keys[key]!=0);
    if (i<kGamepadActionCount) {
      if (state.gamepad) {
        const auto button=state.settings.buttons[i];
        if (button>=0&&button<SDL_GAMEPAD_BUTTON_COUNT)
          pressed=pressed||SDL_GetGamepadButton(state.gamepad,button);
      } else if (state.joystick) {
        const int button=state.settings.joystick_buttons[i];
        if (button>=0&&button<SDL_GetNumJoystickButtons(state.joystick))
          pressed=pressed||SDL_GetJoystickButton(state.joystick,button);
      }
    }
    if (pressed) actions|=1U<<i;
  }
  state.last_host_actions=actions;

  const auto axis=[&state](SDL_GamepadAxis selected)->Sint16 {
    return state.gamepad ? SDL_GetGamepadAxis(state.gamepad,selected) : 0;
  };
  const auto raw_axis=[&state](int index)->Sint16 {
    return state.joystick&&index<SDL_GetNumJoystickAxes(state.joystick)
        ?SDL_GetJoystickAxis(state.joystick,index):0;
  };
  Uint8 raw_hat=0;
  if (state.joystick&&SDL_GetNumJoystickHats(state.joystick)>0)
    raw_hat=SDL_GetJoystickHat(state.joystick,0);
  const bool raw_up=(raw_hat&SDL_HAT_UP)!=0||axis_negative(raw_axis(1));
  const bool raw_down=(raw_hat&SDL_HAT_DOWN)!=0||axis_positive(raw_axis(1));
  const bool raw_left=(raw_hat&SDL_HAT_LEFT)!=0||axis_negative(raw_axis(0));
  const bool raw_right=(raw_hat&SDL_HAT_RIGHT)!=0||axis_positive(raw_axis(0));
  auto& p0=input.joysticks[0];
  auto& p1=input.joysticks[1];
  p0={
    (actions& (1U<<0))!=0||axis_negative(axis(SDL_GAMEPAD_AXIS_LEFTY))||raw_up,
    (actions& (1U<<1))!=0||axis_positive(axis(SDL_GAMEPAD_AXIS_LEFTY))||raw_down,
    (actions& (1U<<2))!=0||axis_negative(axis(SDL_GAMEPAD_AXIS_LEFTX))||raw_left,
    (actions& (1U<<3))!=0||axis_positive(axis(SDL_GAMEPAD_AXIS_LEFTX))||raw_right,
    (actions& (1U<<4))!=0
  };
  p1={
    (actions&(1U<<5))!=0||axis_negative(axis(SDL_GAMEPAD_AXIS_RIGHTY)),
    (actions&(1U<<6))!=0||axis_positive(axis(SDL_GAMEPAD_AXIS_RIGHTY)),
    (actions&(1U<<7))!=0||axis_negative(axis(SDL_GAMEPAD_AXIS_RIGHTX)),
    (actions&(1U<<8))!=0||axis_positive(axis(SDL_GAMEPAD_AXIS_RIGHTX)),
    (actions&(1U<<9))!=0
  };
  if (state.gamepad) {
    for (std::size_t i=0;i<state.settings.paddle_axes.size();++i) {
      const auto selected=state.settings.paddle_axes[i];
      state.paddle_values[i]=axis_to_paddle(axis(selected),selected);
    }
  } else if (state.joystick) {
    for (int i=0;i<SDL_GetNumJoystickAxes(state.joystick)&&i<4;++i) {
      const auto raw=SDL_GetJoystickAxis(state.joystick,i);
      state.paddle_values[static_cast<std::size_t>(i)]=static_cast<std::uint8_t>(
        (static_cast<std::uint32_t>(static_cast<int>(raw)+32768)*255U)/65535U);
    }
  }
  for (std::size_t i=0;i<4;++i) {
    const auto decrease=10U+i*2U,increase=11U+i*2U;
    if ((actions&(1U<<decrease))&&!((actions&(1U<<increase)))&&state.paddle_values[i]>0)
      --state.paddle_values[i];
    if ((actions&(1U<<increase))&&!((actions&(1U<<decrease)))&&state.paddle_values[i]<255)
      ++state.paddle_values[i];
  }
  input.paddles=state.paddle_values;
  input.paddle_fire={p0.fire,p1.fire};
  input.reset_pressed=(state.reset_frames_remaining>0);
  input.select_pressed=state.pending_select_pulse;
  input.color_pressed=keys[SDL_SCANCODE_F1]!=0;
  input.left_difficulty_b=state.settings.left_difficulty_b;
  input.right_difficulty_b=state.settings.right_difficulty_b;
  return input;
}

void SDLCALL rom_file_selected(void* userdata,const char* const* filelist,int) {
  auto* result=static_cast<FileDialogResult*>(userdata);
  if (!result) return;
  std::lock_guard lock(result->mutex);
  if (!filelist) {
    result->error=SDL_GetError();
    result->path.clear();
  } else if (filelist[0]) {
    result->path=filelist[0];
    result->error.clear();
  } else {
    result->path.clear();
    result->error.clear();
  }
  result->ready=true;
}
void request_rom_file(AppState& state) {
  SDL_ShowOpenFileDialog(&rom_file_selected,&state.dialog_result,state.window,
    kRomFileFilters,static_cast<int>(std::size(kRomFileFilters)),
    state.rom_path.empty()?nullptr:state.rom_path.c_str(),false);
}
void process_file_dialog_result(AppState& state) {
  std::string selected_path,dialog_error;
  {
    std::lock_guard lock(state.dialog_result.mutex);
    if (!state.dialog_result.ready) return;
    selected_path.swap(state.dialog_result.path);
    dialog_error.swap(state.dialog_result.error);
    state.dialog_result.ready=false;
  }
  if (!dialog_error.empty()) {
    state.rom_status="The file picker failed: "+dialog_error;
    return;
  }
  if (!selected_path.empty()) {
    state.rom_path=selected_path;
    state.rom_valid=state.game->load_game_file(std::filesystem::u8path(selected_path));
    state.rom_status=state.rom_valid
      ? "Verified. This dump matches the native Oink! build."
      : std::string(state.game->last_error());
    state.game_started=false;
    state.startup_reset_delay_frames=0;
    state.reset_frames_remaining=0;
    state.reset_seen_by_rom=false;
    state.reset_timed_out=false;
    state.runtime_error.clear();
    save_settings(state);
  }
}
void load_saved_rom(AppState& state) {
  if (state.rom_path.empty()) return;
  state.rom_valid=state.game->load_game_file(std::filesystem::u8path(state.rom_path));
  state.rom_status=state.rom_valid
    ? "Verified. Your saved dump path is ready."
    : std::string(state.game->last_error());
}
void apply_fullscreen(AppState& state) {
  SDL_SetWindowFullscreen(state.window,state.settings.fullscreen);
}

// SDL3 uses different native coordinate models across platforms. macOS and
// Wayland commonly expose logical window coordinates with a higher-density
// renderer target; Windows and X11 commonly expose physical window coordinates
// and communicate the preferred UI size through the display scale. Keep the
// renderer in window coordinates, and scale ImGui's sizes by the remaining
// content scale so both models fill the same client area at a readable size.
void apply_display_scaling(SDL_Window* window, SDL_Renderer* renderer,
                           const ImGuiStyle& base_style, float base_font_scale) {
  float pixel_density=SDL_GetWindowPixelDensity(window);
  if (!std::isfinite(pixel_density)||pixel_density<=0.0F) pixel_density=1.0F;
  if (!SDL_SetRenderScale(renderer,pixel_density,pixel_density)) {
    SDL_Log("Could not apply renderer pixel-density scale %.3f: %s",
      pixel_density,SDL_GetError());
  }

  float display_scale=SDL_GetWindowDisplayScale(window);
  if (!std::isfinite(display_scale)||display_scale<=0.0F)
    display_scale=pixel_density;
  const float content_scale=display_scale/pixel_density;

  ImGui::GetStyle()=base_style;
  ImGui::GetStyle().ScaleAllSizes(content_scale);
  ImGui::GetIO().FontGlobalScale=base_font_scale*content_scale;

  int window_width=0,window_height=0,pixel_width=0,pixel_height=0;
  SDL_GetWindowSize(window,&window_width,&window_height);
  SDL_GetWindowSizeInPixels(window,&pixel_width,&pixel_height);
  SDL_Log("Display scaling: window=%dx%d pixels=%dx%d pixel-density=%.3f display-scale=%.3f ui-scale=%.3f",
    window_width,window_height,pixel_width,pixel_height,
    pixel_density,display_scale,content_scale);
}
void draw_video_settings(AppState& state) {
  ImGui::TextWrapped("The game is presented in a corrected 4:3 view. Nearest-neighbour scaling keeps the original pixels crisp.");
  if (ImGui::Checkbox("Integer scaling",&state.settings.integer_scale)) save_settings(state);
  if (ImGui::Checkbox("Smooth pixel filtering",&state.settings.linear_filter)) {
    if (state.texture) SDL_SetTextureScaleMode(state.texture,
      state.settings.linear_filter?SDL_SCALEMODE_LINEAR:SDL_SCALEMODE_NEAREST);
    save_settings(state);
  }
  if (ImGui::Checkbox("Scanline overlay",&state.settings.scanlines)) save_settings(state);
  if (ImGui::Checkbox("Fullscreen",&state.settings.fullscreen)) {
    apply_fullscreen(state);
    save_settings(state);
  }
}
void draw_audio_settings(AppState& state) {
  if (ImGui::Checkbox("Mute game audio",&state.settings.muted)) save_settings(state);
  if (ImGui::SliderFloat("Volume",&state.settings.volume,0.0F,2.0F,"%.0f%%"))
    save_settings(state);
}
void draw_controls(AppState& state) {
  ImGui::TextWrapped("Oink! uses the left controller port for Player 1. Choose a binding, then press a key, SDL gamepad button, or raw joystick button.");
  if (state.gamepad) ImGui::Text("Gamepad detected: %s",SDL_GetGamepadName(state.gamepad));
  else if (state.joystick) ImGui::Text("Raw controller detected: %s",SDL_GetJoystickName(state.joystick));
  else ImGui::TextDisabled("No controller detected. Keyboard input works independently; connect a USB/Bluetooth controller to use it.");
  if (ImGui::BeginTable("oink_bindings",4,
      ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("Action",ImGuiTableColumnFlags_WidthStretch,1.15F);
    ImGui::TableSetupColumn("Keyboard",ImGuiTableColumnFlags_WidthStretch,0.9F);
    ImGui::TableSetupColumn("SDL Gamepad",ImGuiTableColumnFlags_WidthStretch,0.9F);
    ImGui::TableSetupColumn("Raw joystick",ImGuiTableColumnFlags_WidthStretch,0.9F);
    ImGui::TableHeadersRow();
    for (std::size_t i=0;i<kActionCount;++i) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextUnformatted(kActionNames[i]);
      ImGui::TableSetColumnIndex(1);
      ImGui::PushID(static_cast<int>(i));
      const auto* key_name=SDL_GetScancodeName(state.settings.keys[i]);
      const std::string key_label=state.capture_key==static_cast<int>(i)
        ? "Press a key..." : (key_name[0]?key_name:"Unmapped");
      if (ImGui::Button(key_label.c_str(),ImVec2(-1,32))) {
        state.capture_key=static_cast<int>(i);
        state.capture_button=-1;
        state.capture_joystick_button=-1;
      }
      ImGui::PopID();
      ImGui::TableSetColumnIndex(2);
      if (i<kGamepadActionCount) {
        ImGui::PushID(static_cast<int>(100+i));
        const std::string button_label=state.capture_button==static_cast<int>(i)
          ? "Press a button..." : button_name(state.settings.buttons[i]);
        if (ImGui::Button(button_label.c_str(),ImVec2(-1,32))) {
          state.capture_button=static_cast<int>(i);
          state.capture_key=-1;
          state.capture_joystick_button=-1;
        }
        ImGui::PopID();
      } else ImGui::TextDisabled("Keyboard / analog");
      ImGui::TableSetColumnIndex(3);
      if (i<kGamepadActionCount) {
        ImGui::PushID(static_cast<int>(200+i));
        const int mapped=state.settings.joystick_buttons[i];
        const std::string raw_label=state.capture_joystick_button==static_cast<int>(i)
          ? "Press a button..." : (mapped<0 ? "Unmapped" : "Button "+std::to_string(mapped+1));
        if (ImGui::Button(raw_label.c_str(),ImVec2(-1,32))) {
          state.capture_joystick_button=static_cast<int>(i);
          state.capture_key=-1;
          state.capture_button=-1;
        }
        ImGui::PopID();
      } else ImGui::TextDisabled("Keyboard / analog");
    }
    ImGui::EndTable();
  }
  ImGui::Spacing();
  ImGui::TextUnformatted("Analog paddle axes");
  const char* axes[]={"Left Stick X","Left Stick Y","Right Stick X","Right Stick Y",
                      "Left Trigger","Right Trigger"};
  for (std::size_t i=0;i<state.settings.paddle_axes.size();++i) {
    ImGui::PushID(static_cast<int>(300+i));
    ImGui::Text("Paddle %zu",i+1);
    ImGui::SameLine(150);
    int selected=static_cast<int>(state.settings.paddle_axes[i]);
    if (ImGui::Combo("##paddle_axis",&selected,axes,SDL_GAMEPAD_AXIS_COUNT)) {
      state.settings.paddle_axes[i]=static_cast<SDL_GamepadAxis>(selected);
      save_settings(state);
    }
    ImGui::PopID();
  }
  ImGui::Spacing();
  if (ImGui::Button("Restore default controls",ImVec2(240,40))) {
    set_default_controls(state.settings);
    state.key_down.fill(false);
    state.paddle_values.fill(128);
    state.capture_key=-1;
    state.capture_button=-1;
    state.capture_joystick_button=-1;
    save_settings(state);
  }
}
void start_or_resume_game(AppState& state) {
  if (!state.rom_valid||!state.game->is_loaded()) return;
  if (!state.game_started) {
    // load_game_file() already performed the one real power-on CPU reset.
    // Do not reboot the CPU here: first let Oink complete its boot/demo
    // initialization, then press the software Reset switch through SWCHB.
    state.game_started=true;
    state.startup_reset_delay_frames=kStartupResetDelayFrames;
    state.reset_frames_remaining=0;
    state.reset_seen_by_rom=false;
    state.reset_timed_out=false;
    state.runtime_error.clear();
  }
  state.paused=false;
  state.in_game=true;
  state.show_menu=false;
}

void draw_launcher_menu(AppState& state) {
  // ImGui's DisplaySize is expressed in SDL window coordinates (points),
  // whereas the main viewport WorkSize may be reduced by platform-specific
  // work-area handling. This app has no docked panels or menu bar, so the
  // launcher surface must cover the complete client area on every platform.
  const ImVec2 display_size=ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos(ImVec2(0.0F,0.0F),ImGuiCond_Always);
  ImGui::SetNextWindowSize(display_size,ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0.0F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(24,18));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(10,8));
  const auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
    ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoBringToFrontOnFocus|
    ImGuiWindowFlags_NoScrollbar;
  ImGui::Begin("##oink_launcher_root",nullptr,flags);

  ImGui::TextColored(ImVec4(1.0F,0.72F,0.24F,1.0F),"OINK!");
  ImGui::SameLine();
  ImGui::TextDisabled("ATARI 2600 RECOMP");
  ImGui::SameLine();
  const float right=ImGui::GetWindowWidth()-ImGui::GetStyle().WindowPadding.x-220.0F;
  ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),right));
  ImGui::TextColored(state.rom_valid?ImVec4(0.30F,0.86F,0.52F,1.0F):
    ImVec4(1.0F,0.68F,0.30F,1.0F),state.rom_valid?"GAME DUMP VERIFIED":"GAME DUMP REQUIRED");
  ImGui::TextDisabled("Choose your cartridge dump and configure the Atari before starting.");
  ImGui::Separator();

  // Keep the primary action in a fixed top action bar. The setup cards below
  // may contain long settings tables, so placing Start Game after them can
  // push it outside the visible window on smaller displays.
  const bool can_start=state.rom_valid&&state.game->is_loaded();
  ImGui::BeginDisabled(!can_start);
  if (ImGui::Button(state.game_started?"RESUME GAME":"START GAME",ImVec2(240,48)))
    start_or_resume_game(state);
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (can_start) {
    ImGui::TextDisabled("Your Oink! dump is ready.");
  } else if (state.rom_valid) {
    ImGui::TextDisabled("The game runtime did not finish loading the selected dump.");
  } else {
    ImGui::TextDisabled("Select and verify your Oink! dump to enable Start Game.");
  }
  ImGui::SameLine();
  if (ImGui::Button("QUIT",ImVec2(110,48))) state.running=false;
  if (!state.runtime_error.empty()) {
    ImGui::TextColored(ImVec4(1.0F,0.35F,0.25F,1.0F),
      "GAME START FAILED: %s",state.runtime_error.c_str());
  }
  ImGui::Separator();

  ImVec2 body_size=ImGui::GetContentRegionAvail();
  body_size.y=std::max(180.0F,body_size.y-12.0F);
  if (ImGui::BeginTable("##oink_setup_layout",2,
      ImGuiTableFlags_BordersInnerV|ImGuiTableFlags_SizingStretchProp,
      ImVec2(0,body_size.y))) {
    ImGui::TableSetupColumn("Game",ImGuiTableColumnFlags_WidthStretch,0.45F);
    ImGui::TableSetupColumn("Settings",ImGuiTableColumnFlags_WidthStretch,0.55F);
    ImGui::TableNextRow(ImGuiTableRowFlags_None,body_size.y);

    ImGui::TableSetColumnIndex(0);
    ImGui::BeginChild("##oink_game_setup_card",ImVec2(0,0),ImGuiChildFlags_Borders);
    ImGui::TextDisabled("YOUR CARTRIDGE");
    ImGui::SetWindowFontScale(1.8F);
    ImGui::TextColored(ImVec4(1.0F,0.74F,0.24F,1.0F),"OINK!");
    ImGui::SetWindowFontScale(1.0F);
    ImGui::TextWrapped("Native recompilation of Oink! (USA) for the Atari 2600.");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("GAME DUMP");
    ImGui::TextWrapped("Select your own raw Oink! (USA) cartridge file. The original game data is not bundled.");
    ImGui::Spacing();
    if (ImGui::Button("CHOOSE GAME DUMP...",ImVec2(-1,54))) request_rom_file(state);
    ImGui::Spacing();
    if (state.rom_valid) {
      ImGui::TextColored(ImVec4(0.30F,0.86F,0.52F,1.0F),"DUMP VERIFIED");
      ImGui::TextWrapped("The selected 4 KB dump matches this native game build.");
    } else {
      ImGui::TextColored(ImVec4(1.0F,0.48F,0.36F,1.0F),"DUMP NOT READY");
      ImGui::TextWrapped("%s",state.rom_status.c_str());
    }
    if (!state.rom_path.empty()) {
      ImGui::Spacing();
      ImGui::TextDisabled("SELECTED FILE");
      ImGui::TextWrapped("%s",state.rom_path.c_str());
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("FILE REQUIREMENTS");
    ImGui::BulletText("Raw .a26, .bin, or .rom");
    ImGui::BulletText("Exactly 4,096 bytes");
    ImGui::BulletText("Matching Oink! (USA) SHA-256");
    ImGui::Spacing();
    ImGui::TextDisabled("Expected SHA-256");
    ImGui::TextWrapped("16c0c373238d0886c442a713f61883e1bbaf00769d190bf42c33f229c08695d6");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("DEFAULT GAME CONTROLS");
    ImGui::BulletText("Move: Arrow keys or left stick / D-pad");
    ImGui::BulletText("Fire / grab: Space or controller button 1");
    ImGui::BulletText("Reset: F2     Select game mode: Tab");
    ImGui::EndChild();

    ImGui::TableSetColumnIndex(1);
    ImGui::BeginChild("##oink_settings_card",ImVec2(0,0),ImGuiChildFlags_Borders);
    ImGui::TextUnformatted("SETTINGS & CONTROLS");
    ImGui::TextDisabled("Your changes are saved locally on this computer.");
    ImGui::Separator();
    if (ImGui::BeginTabBar("oink_setup_tabs",ImGuiTabBarFlags_FittingPolicyScroll)) {
      if (ImGui::BeginTabItem("Controls")) {
        ImGui::Spacing();
        ImGui::TextUnformatted("ATARI CONSOLE SWITCHES");
        if (ImGui::Checkbox("Left difficulty B",&state.settings.left_difficulty_b))
          save_settings(state);
        if (ImGui::Checkbox("Right difficulty B",&state.settings.right_difficulty_b))
          save_settings(state);
        ImGui::TextDisabled("Both should remain at B for Oink!'s standard rules.");
        ImGui::Spacing();
        draw_controls(state);
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Video")) {
        ImGui::Spacing();
        draw_video_settings(state);
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("Audio")) {
        ImGui::Spacing();
        draw_audio_settings(state);
        ImGui::EndTabItem();
      }
      if (ImGui::BeginTabItem("About")) {
        ImGui::Spacing();
        ImGui::TextWrapped("This is a title-specific native recompilation, not a general-purpose Atari emulator.");
        ImGui::Spacing();
        ImGui::TextWrapped("The matching ROM revision is required because the native code is tied to that exact game.");
        ImGui::Spacing();
        ImGui::TextUnformatted("GAMEPLAY");
        ImGui::BulletText("Player 1 uses the left joystick port.");
        ImGui::BulletText("RESET and SELECT are Atari console-switch inputs.");
        ImGui::BulletText("F11 toggles fullscreen; Escape returns here.");
        ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
    }
    ImGui::EndChild();
    ImGui::EndTable();
  }

  ImGui::End();
  ImGui::PopStyleVar(3);
}

void draw_game_hud(AppState& state) {
  ImGui::SetNextWindowPos(ImVec2(18,18),ImGuiCond_Always);
  ImGui::SetNextWindowBgAlpha(0.82F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,8.0F);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(14,10));
  ImGui::Begin("##oink_game_hud",nullptr,ImGuiWindowFlags_AlwaysAutoResize|
    ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);
  ImGui::TextColored(ImVec4(1.0F,0.78F,0.28F,1.0F),"OINK!");
  ImGui::SameLine();
  if (ImGui::Button("Launcher / Settings")) {
    state.in_game=false;
    state.paused=true;
    state.show_menu=true;
  }
  ImGui::SameLine();
  if (ImGui::Button(state.paused?"Resume":"Pause")) state.paused=!state.paused;
  ImGui::SameLine();
  if (ImGui::Button("RESET GAME")) {
    state.startup_reset_delay_frames=0;
    request_console_reset(state);
    state.runtime_error.clear();
    state.paused=false;
  }
  ImGui::SameLine();
  if (ImGui::Button("SELECT MODE")) {
    state.pending_select_pulse=true;
    state.paused=false;
  }
  if (state.paused) ImGui::TextUnformatted("PAUSED");
  if (!state.runtime_error.empty())
    ImGui::TextColored(ImVec4(1.0F,0.35F,0.25F,1.0F),"%s",state.runtime_error.c_str());
  ImGui::Separator();
  if (ImGui::CollapsingHeader("INPUT DIAGNOSTICS",ImGuiTreeNodeFlags_DefaultOpen)) {
    const auto& trace=state.input_trace;
    const auto& applied=trace.applied;
    ImGui::Text("SDL device: %s",state.input_device_name.c_str());
    ImGui::Text("SDL raw keys: UP %s  DOWN %s  LEFT %s  RIGHT %s  SPACE %s",
      state.last_sdl_player1_keys[0]?"DOWN":"--",state.last_sdl_player1_keys[1]?"DOWN":"--",
      state.last_sdl_player1_keys[2]?"DOWN":"--",state.last_sdl_player1_keys[3]?"DOWN":"--",
      state.last_sdl_player1_keys[4]?"DOWN":"--");
    ImGui::Text("SDL raw button mask: 0x%08X",state.last_sdl_device_buttons);
    ImGui::Text("Mapped host action mask: 0x%05X",state.last_host_actions);
    ImGui::Text("P1 joystick: U %s  D %s  L %s  R %s  FIRE %s",
      applied.joysticks[0].up?"DOWN":"--",applied.joysticks[0].down?"DOWN":"--",
      applied.joysticks[0].left?"DOWN":"--",applied.joysticks[0].right?"DOWN":"--",
      applied.joysticks[0].fire?"DOWN":"--");
    ImGui::Text("Atari SWCHA reads: %llu  last value: 0x%02X  SWACNT: 0x%02X",
      static_cast<unsigned long long>(trace.swcha_reads),trace.last_swcha,trace.swacnt);
    ImGui::Text("Atari SWCHB reads: %llu  Reset-low samples: %llu  last: 0x%02X",
      static_cast<unsigned long long>(trace.swchb_reads),
      static_cast<unsigned long long>(trace.reset_asserted_reads),trace.last_swchb);
    ImGui::Text("Oink input cache: $84=%02X  $85=%02X  active player $DD=%02X",
      trace.ram_84,trace.ram_85,trace.ram_dd);
    ImGui::Text("Guest CPU: PC=%04X  A=%02X X=%02X Y=%02X SP=%02X P=%02X",
      trace.cpu_pc,trace.cpu_a,trace.cpu_x,trace.cpu_y,trace.cpu_sp,trace.cpu_status);
    if (state.startup_reset_delay_frames>0)
      ImGui::Text("Booting Oink before Reset: %u frames remaining",
        state.startup_reset_delay_frames);
    else if (state.reset_frames_remaining>0)
      ImGui::Text("Waiting for Oink to sample Reset: %u frame budget  %s",
        state.reset_frames_remaining,state.reset_seen_by_rom?"(ROM saw Reset)":"(not sampled yet)");
    else if (state.reset_seen_by_rom)
      ImGui::TextColored(ImVec4(0.30F,0.86F,0.52F,1.0F),"Oink sampled the Reset switch.");
    else if (state.reset_timed_out)
      ImGui::TextColored(ImVec4(1.0F,0.45F,0.30F,1.0F),"Oink did not read Reset while it was held.");
    ImGui::Text("Atari INPT4 / Fire reads: %llu  last value: 0x%02X",
      static_cast<unsigned long long>(trace.fire1_reads),trace.last_fire1);
    ImGui::TextDisabled("Atari input ports are active-low: 0x00 = pressed, 0x80 = released.");
    if (trace.swcha_reads==0&&trace.fire1_reads==0)
      ImGui::TextColored(ImVec4(1.0F,0.65F,0.25F,1.0F),
        "The game has not read its joystick/fire input ports yet.");
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
}

void render_game(AppState& state,SDL_Renderer* renderer) {
  SDL_SetRenderDrawColor(renderer,0,0,0,255);
  SDL_RenderClear(renderer);
  if (!state.in_game) return;
  const auto frame=state.game->video_frame();
  if (frame.width==0||frame.height==0||
      frame.argb_pixels.size()<static_cast<std::size_t>(frame.width)*frame.height) return;
  if (!state.texture||state.texture_width!=frame.width||state.texture_height!=frame.height) {
    if (state.texture) SDL_DestroyTexture(state.texture);
    state.texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,
      SDL_TEXTUREACCESS_STREAMING,static_cast<int>(frame.width),static_cast<int>(frame.height));
    state.texture_width=frame.width;
    state.texture_height=frame.height;
  }
  if (!state.texture) return;
  if (!SDL_UpdateTexture(state.texture,nullptr,frame.argb_pixels.data(),
      frame.pitch_bytes?static_cast<int>(frame.pitch_bytes):
        static_cast<int>(frame.width*sizeof(std::uint32_t)))) return;
  SDL_SetTextureScaleMode(state.texture,
    state.settings.linear_filter?SDL_SCALEMODE_LINEAR:SDL_SCALEMODE_NEAREST);
  // SDL_RenderTexture uses renderer/window coordinates. The renderer
  // output size is in physical pixels and can be larger on HiDPI displays;
  // using that pixel size as a destination rectangle makes the game view
  // overflow its window on Retina/HiDPI systems.
  int output_width=0,output_height=0;
  if (!SDL_GetWindowSize(state.window,&output_width,&output_height)) return;
  constexpr float display_aspect=4.0F/3.0F;
  float width=static_cast<float>(output_width);
  float height=width/display_aspect;
  if (height>static_cast<float>(output_height)) {
    height=static_cast<float>(output_height);
    width=height*display_aspect;
  }
  if (state.settings.integer_scale) {
    const float vertical_scale=static_cast<float>(output_height)/static_cast<float>(frame.height);
    const float horizontal_scale=static_cast<float>(output_width)/
      (static_cast<float>(frame.width)*1.6F);
    const float scale=std::floor(std::min(vertical_scale,horizontal_scale));
    if (scale>=1.0F) {
      height=static_cast<float>(frame.height)*scale;
      width=static_cast<float>(frame.width)*1.6F*scale;
    }
  }
  const SDL_FRect destination{
    (static_cast<float>(output_width)-width)*0.5F,
    (static_cast<float>(output_height)-height)*0.5F,width,height
  };
  SDL_RenderTexture(renderer,state.texture,nullptr,&destination);
  if (state.settings.scanlines) {
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer,0,0,0,72);
    for (float y=destination.y;y<destination.y+destination.h;y+=2.0F) {
      const SDL_FRect line{destination.x,y,destination.w,1.0F};
      SDL_RenderFillRect(renderer,&line);
    }
    SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_NONE);
  }
}
} // namespace

int main() {
  if (!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO|SDL_INIT_GAMEPAD|SDL_INIT_JOYSTICK)) {
    SDL_Log("SDL initialization failed: %s",SDL_GetError());
    return 1;
  }
  auto game=recomp::create_game();
  if (!game) {
    SDL_Log("Generated game factory returned no game instance.");
    SDL_Quit();
    return 1;
  }
  SDL_Window* window=SDL_CreateWindow("Oink! - Atari 2600 Recomp",960,680,
    SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!window) {
    SDL_Log("Window creation failed: %s",SDL_GetError());
    SDL_Quit();
    return 1;
  }
  SDL_SetWindowMinimumSize(window,820,560);
  SDL_Renderer* renderer=SDL_CreateRenderer(window,nullptr);
  if (!renderer) {
    SDL_Log("Renderer creation failed: %s",SDL_GetError());
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  const SDL_AudioSpec audio_spec{SDL_AUDIO_F32,1,48000};
  SDL_AudioStream* audio=SDL_OpenAudioDeviceStream(
    SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&audio_spec,nullptr,nullptr);
  if (audio) SDL_ResumeAudioStreamDevice(audio);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::StyleColorsDark();
  auto& io=ImGui::GetIO();
  io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
  io.FontGlobalScale=1.3F;
  auto& style=ImGui::GetStyle();
  style.ScaleAllSizes(1.25F);
  style.WindowRounding=10.0F;
  style.FrameRounding=6.0F;
  style.GrabRounding=6.0F;
  style.WindowBorderSize=0.0F;
  style.FramePadding=ImVec2(12,9);
  style.ItemSpacing=ImVec2(12,10);
  const ImGuiStyle base_style=style;
  constexpr float base_font_scale=1.3F;
  if (!ImGui_ImplSDL3_InitForSDLRenderer(window,renderer)||
      !ImGui_ImplSDLRenderer3_Init(renderer)) {
    ImGui::DestroyContext();
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  apply_display_scaling(window,renderer,base_style,base_font_scale);

  AppState state;
  state.game=std::move(game);
  state.window=window;
  state.input_core=ri_create(1,static_cast<unsigned>(kActionCount),nullptr,nullptr);
  if (!state.input_core) {
    SDL_Log("Could not create the shared input core.");
    state.running=false;
  }
  load_settings(state);
  if (state.settings.fullscreen) apply_fullscreen(state);
  load_saved_rom(state);

  const auto open_controller=[&state]() {
    if (state.gamepad || state.joystick) return;
    int count=0;
    SDL_JoystickID* ids=SDL_GetGamepads(&count);
    if (ids && count>0) state.gamepad=SDL_OpenGamepad(ids[0]);
    SDL_free(ids);
    if (state.gamepad) return;
    ids=SDL_GetJoysticks(&count);
    if (ids && count>0) state.joystick=SDL_OpenJoystick(ids[0]);
    SDL_free(ids);
  };
  open_controller();

  Uint64 next_frame=SDL_GetTicksNS();
  constexpr Uint64 frame_period=1000000000ULL/60ULL;
  while (state.running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL3_ProcessEvent(&event);
      if (event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED||
          event.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
        apply_display_scaling(window,renderer,base_style,base_font_scale);
      }
      if (event.type==SDL_EVENT_QUIT) state.running=false;
      if (event.type==SDL_EVENT_KEY_DOWN&&!event.key.repeat) {
        if (state.capture_key>=0) {
          state.settings.keys[static_cast<std::size_t>(state.capture_key)]=event.key.scancode;
          state.capture_key=-1;
          state.key_down.fill(false);
          save_settings(state);
        } else {
          if (event.key.key==SDLK_ESCAPE&&state.in_game) {
            state.in_game=false;
            state.paused=true;
            state.show_menu=true;
          } else if (event.key.key==SDLK_F2&&state.game->is_loaded()) {
            state.startup_reset_delay_frames=0;
            request_console_reset(state);
            state.runtime_error.clear();
            state.paused=false;
          } else if (event.key.key==SDLK_TAB&&state.in_game) {
            state.pending_select_pulse=true;
          } else if (event.key.key==SDLK_F11) {
            state.settings.fullscreen=!state.settings.fullscreen;
            apply_fullscreen(state);
            save_settings(state);
          }
        }
      }
      if (event.type==SDL_EVENT_KEY_UP||event.type==SDL_EVENT_KEY_DOWN) {
        if (state.capture_key<0) {
          const bool pressed=event.type==SDL_EVENT_KEY_DOWN;
          for (std::size_t i=0;i<kActionCount;++i) {
            if (state.settings.keys[i]!=event.key.scancode) continue;
            state.key_down[i]=pressed;
            if (pressed&&state.in_game&&!state.paused)
              state.action_pressed_latch[i]=true;
          }
        }
      }
      if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST) {
        state.key_down.fill(false);
      }
      if (event.type==SDL_EVENT_GAMEPAD_ADDED) {
        if (!state.gamepad) {
          SDL_Gamepad* opened=SDL_OpenGamepad(event.gdevice.which);
          if (opened) {
            if (state.joystick) {
              SDL_CloseJoystick(state.joystick);
              state.joystick=nullptr;
            }
            state.gamepad=opened;
          } else {
            SDL_Log("SDL detected a gamepad but could not open it: %s",SDL_GetError());
          }
        }
      } else if (event.type==SDL_EVENT_GAMEPAD_REMOVED&&state.gamepad&&
                 SDL_GetGamepadID(state.gamepad)==event.gdevice.which) {
        SDL_CloseGamepad(state.gamepad);
        state.gamepad=nullptr;
        open_controller();
      } else if (event.type==SDL_EVENT_JOYSTICK_ADDED) {
        open_controller();
      } else if (event.type==SDL_EVENT_JOYSTICK_REMOVED && state.joystick &&
                 SDL_GetJoystickID(state.joystick)==event.jdevice.which) {
        SDL_CloseJoystick(state.joystick);
        state.joystick=nullptr;
        open_controller();
      } else if (event.type==SDL_EVENT_JOYSTICK_BUTTON_DOWN&&state.joystick&&
                 event.jbutton.which==SDL_GetJoystickID(state.joystick)) {
        if (state.capture_joystick_button>=0) {
          state.settings.joystick_buttons[static_cast<std::size_t>(state.capture_joystick_button)]=
            static_cast<int>(event.jbutton.button);
          state.capture_joystick_button=-1;
          save_settings(state);
        } else if (state.in_game&&!state.paused) {
          for (std::size_t i=0;i<state.settings.joystick_buttons.size();++i)
            if (state.settings.joystick_buttons[i]==static_cast<int>(event.jbutton.button))
              state.action_pressed_latch[i]=true;
        }
      } else if ((event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN||
                  event.type==SDL_EVENT_GAMEPAD_BUTTON_UP)&&state.gamepad&&
                 event.gbutton.which==SDL_GetGamepadID(state.gamepad)) {
        const bool pressed=event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        const auto button=static_cast<SDL_GamepadButton>(event.gbutton.button);
        if (pressed&&state.capture_button>=0) {
          state.settings.buttons[static_cast<std::size_t>(state.capture_button)]=button;
          state.capture_button=-1;
          save_settings(state);
        } else {
          for (std::size_t i=0;i<state.settings.buttons.size();++i) {
            if (state.settings.buttons[i]!=button) continue;
            if (pressed&&state.in_game&&!state.paused)
              state.action_pressed_latch[i]=true;
          }
        }
      }
    }

    process_file_dialog_result(state);
    const Uint64 now=SDL_GetTicksNS();
    if (state.in_game&&!state.paused&&now>=next_frame) {
      const auto input=make_input(state);
      state.game->run_frame(input);
      state.input_trace=state.game->input_diagnostics();
      // One game frame has now observed all presses latched since the
      // previous frame; held inputs remain active through their live state.
      state.action_pressed_latch.fill(false);
      if (state.reset_frames_remaining>0) {
        if (state.input_trace.reset_asserted_reads>state.reset_asserted_reads_before) {
          state.reset_seen_by_rom=true;
          if (state.reset_frames_remaining>kConsoleSwitchPulseFramesAfterRead)
            state.reset_frames_remaining=kConsoleSwitchPulseFramesAfterRead;
        }
        --state.reset_frames_remaining;
        if (state.reset_frames_remaining==0&&!state.reset_seen_by_rom)
          state.reset_timed_out=true;
      } else if (state.startup_reset_delay_frames>0) {
        --state.startup_reset_delay_frames;
        if (state.startup_reset_delay_frames==0)
          request_console_reset(state);
      }
      state.pending_select_pulse=false;
      if (audio) {
        auto samples=state.game->take_audio_samples();
        if (state.settings.muted) std::fill(samples.begin(),samples.end(),0.0F);
        else for (auto& sample:samples)
          sample=std::clamp(sample*state.settings.volume,-1.0F,1.0F);
        if (!samples.empty())
          SDL_PutAudioStreamData(audio,samples.data(),
            static_cast<int>(samples.size()*sizeof(float)));
      }
      if (!state.game->last_error().empty()) {
        state.runtime_error=std::string(state.game->last_error());
        state.paused=true;
        state.in_game=false;
        state.show_menu=true;
      }
      next_frame=now+frame_period;
    }

    render_game(state,renderer);
    ImGui_ImplSDL3_NewFrame();
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui::NewFrame();
    if (state.show_menu) draw_launcher_menu(state);
    else if (state.in_game) draw_game_hud(state);
    ImGui::Render();
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(),renderer);
    SDL_RenderPresent(renderer);
    SDL_Delay(1);
  }

  save_settings(state);
  if (state.gamepad) SDL_CloseGamepad(state.gamepad);
  if (state.joystick) SDL_CloseJoystick(state.joystick);
  if (state.input_core) ri_destroy(state.input_core);
  if (state.texture) SDL_DestroyTexture(state.texture);
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  if (audio) SDL_DestroyAudioStream(audio);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
