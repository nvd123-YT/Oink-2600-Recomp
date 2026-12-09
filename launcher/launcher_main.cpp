#include "launcher/game_api.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

#ifndef GAME_LAUNCHER_PROJECT_NAME
#define GAME_LAUNCHER_PROJECT_NAME "AtariGame"
#endif

namespace {

constexpr std::size_t kActionCount=18;
constexpr std::size_t kGamepadActionCount=10;
constexpr const char* kActionNames[kActionCount]={
  "Joystick 1 Up","Joystick 1 Down","Joystick 1 Left","Joystick 1 Right","Joystick 1 Fire",
  "Joystick 2 Up","Joystick 2 Down","Joystick 2 Left","Joystick 2 Right","Joystick 2 Fire",
  "Paddle 1 Decrease","Paddle 1 Increase","Paddle 2 Decrease","Paddle 2 Increase",
  "Paddle 3 Decrease","Paddle 3 Increase","Paddle 4 Decrease","Paddle 4 Increase"
};

constexpr SDL_Scancode kDefaultKeys[kActionCount]={
  SDL_SCANCODE_UP,SDL_SCANCODE_DOWN,SDL_SCANCODE_LEFT,SDL_SCANCODE_RIGHT,SDL_SCANCODE_SPACE,
  SDL_SCANCODE_W,SDL_SCANCODE_S,SDL_SCANCODE_A,SDL_SCANCODE_D,SDL_SCANCODE_F,
  SDL_SCANCODE_J,SDL_SCANCODE_L,SDL_SCANCODE_I,SDL_SCANCODE_K,
  SDL_SCANCODE_KP_4,SDL_SCANCODE_KP_6,SDL_SCANCODE_KP_8,SDL_SCANCODE_KP_2
};

constexpr SDL_GamepadButton kDefaultButtons[kActionCount]={
  SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,
  SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
  SDL_GAMEPAD_BUTTON_SOUTH,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
  SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,SDL_GAMEPAD_BUTTON_BACK,
  SDL_GAMEPAD_BUTTON_START,SDL_GAMEPAD_BUTTON_EAST
};

constexpr SDL_GamepadAxis kDefaultPaddleAxes[4]={
  SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,
  SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY
};

struct Settings {
  bool integer_scale{true};
  bool linear_filter{false};
  bool scanlines{false};
  bool fullscreen{false};
  bool muted{false};
  float volume{0.8F};
  std::array<SDL_Scancode,kActionCount> keys{};
  std::array<SDL_GamepadButton,kGamepadActionCount> buttons{};
  std::array<SDL_GamepadAxis,4> paddle_axes{};
};

struct AppState {
  std::unique_ptr<recomp::Game> game;
  SDL_Window* window{};
  SDL_Gamepad* gamepad{};
  SDL_Texture* texture{};
  std::uint32_t texture_width{};
  std::uint32_t texture_height{};
  Settings settings;
  std::array<bool,kActionCount> key_down{};
  std::array<bool,kGamepadActionCount> button_down{};
  std::array<std::uint8_t,4> paddle_values{128,128,128,128};
  int capture_key{-1};
  int capture_button{-1};
  bool running{true};
  bool options_open{false};
  bool paused{false};
  bool step_requested{false};
  std::string runtime_error;
  std::filesystem::path preferences_file;
};

std::filesystem::path preferences_path() {
  char* base=SDL_GetPrefPath("GeneratedAtariGame",GAME_LAUNCHER_PROJECT_NAME);
  if (!base) return {};
  const auto result=std::filesystem::path(base)/"settings.ini";
  SDL_free(base);
  return result;
}

void set_default_controls(Settings& settings) {
  std::copy(std::begin(kDefaultKeys),std::end(kDefaultKeys),settings.keys.begin());
  std::copy(std::begin(kDefaultButtons),std::end(kDefaultButtons),settings.buttons.begin());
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
      << "volume=" << state.settings.volume << '\n';
  for (std::size_t i=0;i<state.settings.keys.size();++i)
    out << "key_" << i << '=' << static_cast<int>(state.settings.keys[i]) << '\n';
  for (std::size_t i=0;i<state.settings.buttons.size();++i)
    out << "button_" << i << '=' << static_cast<int>(state.settings.buttons[i]) << '\n';
  for (std::size_t i=0;i<state.settings.paddle_axes.size();++i)
    out << "paddle_axis_" << i << '=' << static_cast<int>(state.settings.paddle_axes[i]) << '\n';
}

void load_settings(AppState& state) {
  set_default_controls(state.settings);
  state.preferences_file=preferences_path();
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
      else if (key=="volume") state.settings.volume=std::clamp(std::stof(value),0.0F,2.0F);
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
      } else if (key.rfind("paddle_axis_",0)==0) {
        const auto i=static_cast<std::size_t>(std::stoul(key.substr(12)));
        const auto v=std::stoi(value);
        if (i<state.settings.paddle_axes.size() && v>=0 && v<SDL_GAMEPAD_AXIS_COUNT)
          state.settings.paddle_axes[i]=static_cast<SDL_GamepadAxis>(v);
      }
    } catch (...) {
      // Invalid preference values leave the default in place.
    }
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

const char* axis_name(SDL_GamepadAxis axis) {
  switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX:return "Left Stick X";
    case SDL_GAMEPAD_AXIS_LEFTY:return "Left Stick Y";
    case SDL_GAMEPAD_AXIS_RIGHTX:return "Right Stick X";
    case SDL_GAMEPAD_AXIS_RIGHTY:return "Right Stick Y";
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:return "Left Trigger";
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:return "Right Trigger";
    default:return "Unknown";
  }
}

bool axis_negative(Sint16 value) { return value < -12000; }
bool axis_positive(Sint16 value) { return value > 12000; }

std::uint8_t axis_to_paddle(Sint16 value,SDL_GamepadAxis axis) {
  if (axis==SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis==SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
    return static_cast<std::uint8_t>(
        (static_cast<std::uint32_t>(std::max<Sint16>(0,value))*255U)/32767U);
  }
  return static_cast<std::uint8_t>(
      (static_cast<std::uint32_t>(static_cast<int>(value)+32768)*255U)/65535U);
}

bool action_down(const AppState& state,std::size_t i) {
  return state.key_down[i] || (i<state.button_down.size() && state.button_down[i]);
}

recomp::InputState make_input(AppState& state) {
  recomp::InputState input;
  const auto* keys=SDL_GetKeyboardState(nullptr);
  for (std::size_t i=0;i<kActionCount;++i) {
    if (state.settings.keys[i]>=0 && state.settings.keys[i]<SDL_SCANCODE_COUNT)
      state.key_down[i]=keys[state.settings.keys[i]]!=0;
  }

  const auto axis=[&state](SDL_GamepadAxis selected) -> Sint16 {
    return state.gamepad ? SDL_GetGamepadAxis(state.gamepad,selected) : 0;
  };
  auto& p0=input.joysticks[0];
  auto& p1=input.joysticks[1];
  p0={action_down(state,0) || axis_negative(axis(SDL_GAMEPAD_AXIS_LEFTY)),
      action_down(state,1) || axis_positive(axis(SDL_GAMEPAD_AXIS_LEFTY)),
      action_down(state,2) || axis_negative(axis(SDL_GAMEPAD_AXIS_LEFTX)),
      action_down(state,3) || axis_positive(axis(SDL_GAMEPAD_AXIS_LEFTX)),
      action_down(state,4)};
  p1={action_down(state,5) || axis_negative(axis(SDL_GAMEPAD_AXIS_RIGHTY)),
      action_down(state,6) || axis_positive(axis(SDL_GAMEPAD_AXIS_RIGHTY)),
      action_down(state,7) || axis_negative(axis(SDL_GAMEPAD_AXIS_RIGHTX)),
      action_down(state,8) || axis_positive(axis(SDL_GAMEPAD_AXIS_RIGHTX)),
      action_down(state,9)};

  if (state.gamepad) {
    for (std::size_t i=0;i<state.settings.paddle_axes.size();++i) {
      const auto selected=state.settings.paddle_axes[i];
      state.paddle_values[i]=axis_to_paddle(axis(selected),selected);
    }
  }
  for (std::size_t i=0;i<4;++i) {
    const auto decrease=10U+i*2U;
    const auto increase=decrease+1U;
    if (state.key_down[decrease] && !state.key_down[increase] && state.paddle_values[i]>0)
      --state.paddle_values[i];
    if (state.key_down[increase] && !state.key_down[decrease] && state.paddle_values[i]<255)
      ++state.paddle_values[i];
  }
  input.paddles=state.paddle_values;
  input.paddle_fire={p0.fire,p1.fire};
  input.reset_pressed=keys[SDL_SCANCODE_F2]!=0;
  input.select_pressed=keys[SDL_SCANCODE_TAB]!=0;
  input.color_pressed=keys[SDL_SCANCODE_F1]!=0;
  return input;
}

void draw_options(AppState& state) {
  if (!state.options_open) return;
  ImGui::SetNextWindowSize(ImVec2(520,650),ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("Game Options",&state.options_open)) {
    ImGui::End();
    return;
  }

  if (ImGui::CollapsingHeader("Display",ImGuiTreeNodeFlags_DefaultOpen)) {
    if (ImGui::Checkbox("Integer scaling",&state.settings.integer_scale)) save_settings(state);
    if (ImGui::Checkbox("Smooth pixel filtering",&state.settings.linear_filter)) {
      if (state.texture) SDL_SetTextureScaleMode(
          state.texture,state.settings.linear_filter?SDL_SCALEMODE_LINEAR:SDL_SCALEMODE_NEAREST);
      save_settings(state);
    }
    if (ImGui::Checkbox("Scanline overlay",&state.settings.scanlines)) save_settings(state);
    if (ImGui::Checkbox("Fullscreen",&state.settings.fullscreen)) {
      SDL_SetWindowFullscreen(state.window,state.settings.fullscreen);
      save_settings(state);
    }
  }

  if (ImGui::CollapsingHeader("Audio",ImGuiTreeNodeFlags_DefaultOpen)) {
    if (ImGui::Checkbox("Mute", &state.settings.muted)) save_settings(state);
    if (ImGui::SliderFloat("Volume",&state.settings.volume,0.0F,2.0F,"%.2f")) save_settings(state);
  }

  if (ImGui::CollapsingHeader("Keyboard remapping")) {
    for (std::size_t i=0;i<kActionCount;++i) {
      ImGui::PushID(static_cast<int>(i));
      ImGui::TextUnformatted(kActionNames[i]);
      ImGui::SameLine(220);
      const auto* key_name=SDL_GetScancodeName(state.settings.keys[i]);
      const std::string label=state.capture_key==static_cast<int>(i)
          ? "Press a key..." : (key_name[0] ? key_name : "Unmapped");
      if (ImGui::Button(label.c_str(),ImVec2(180,0))) {
        state.capture_key=static_cast<int>(i);
        state.capture_button=-1;
      }
      ImGui::PopID();
    }
  }

  if (ImGui::CollapsingHeader("Controller remapping")) {
    for (std::size_t i=0;i<state.settings.buttons.size();++i) {
      ImGui::PushID(static_cast<int>(100+i));
      ImGui::TextUnformatted(kActionNames[i]);
      ImGui::SameLine(220);
      const std::string label=state.capture_button==static_cast<int>(i)
          ? "Press a button..." : button_name(state.settings.buttons[i]);
      if (ImGui::Button(label.c_str(),ImVec2(180,0))) {
        state.capture_button=static_cast<int>(i);
        state.capture_key=-1;
      }
      ImGui::PopID();
    }
    ImGui::Separator();
    const char* axes[]={"Left Stick X","Left Stick Y","Right Stick X","Right Stick Y",
                        "Left Trigger","Right Trigger"};
    for (std::size_t i=0;i<4;++i) {
      ImGui::PushID(static_cast<int>(300+i));
      ImGui::Text("Paddle %zu axis",i+1);
      ImGui::SameLine(220);
      int selected=static_cast<int>(state.settings.paddle_axes[i]);
      if (ImGui::Combo("##paddle-axis",&selected,axes,SDL_GAMEPAD_AXIS_COUNT)) {
        state.settings.paddle_axes[i]=static_cast<SDL_GamepadAxis>(selected);
        save_settings(state);
      }
      ImGui::PopID();
    }
  }

  if (ImGui::CollapsingHeader("Game actions")) {
    if (ImGui::Button("Reset game")) { state.game->reset(); state.runtime_error.clear(); state.paused=false; }
    ImGui::SameLine();
    if (ImGui::Button(state.paused ? "Resume" : "Pause")) state.paused=!state.paused;
    ImGui::SameLine();
    if (ImGui::Button("Step frame")) state.step_requested=true;
    ImGui::TextDisabled("Save states and rewind are not available in this generated runtime yet.");
  }

  if (!state.runtime_error.empty()) {
    ImGui::Separator();
    ImGui::TextColored(ImVec4(1.0F,0.35F,0.25F,1.0F),"%s",state.runtime_error.c_str());
  }
  if (ImGui::Button("Restore default controls")) {
    set_default_controls(state.settings);
    state.key_down.fill(false);
    state.button_down.fill(false);
    state.paddle_values.fill(128);
    save_settings(state);
  }
  ImGui::End();
}

} // namespace

int main() {
  if (!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO|SDL_INIT_GAMEPAD)) return 1;
  auto game=recomp::create_game();
  if (!game) {
    SDL_Log("Generated game factory returned no game instance.");
    SDL_Quit();
    return 1;
  }

  SDL_Window* window=SDL_CreateWindow(
      GAME_LAUNCHER_PROJECT_NAME,960,720,
      SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!window) { SDL_Quit(); return 1; }
  SDL_Renderer* renderer=SDL_CreateRenderer(window,nullptr);
  if (!renderer) {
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
  ImGui::GetIO().ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
  if (!ImGui_ImplSDL3_InitForSDLRenderer(window,renderer) ||
      !ImGui_ImplSDLRenderer3_Init(renderer)) {
    ImGui::DestroyContext();
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  AppState state;
  state.game=std::move(game);
  state.window=window;
  load_settings(state);
  if (state.settings.fullscreen) SDL_SetWindowFullscreen(window,true);
  int count=0;
  SDL_JoystickID* ids=SDL_GetGamepads(&count);
  if (ids && count>0) state.gamepad=SDL_OpenGamepad(ids[0]);
  SDL_free(ids);

  Uint64 next_frame=SDL_GetTicksNS();
  constexpr Uint64 frame_period=1000000000ULL/60ULL;
  while (state.running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL3_ProcessEvent(&event);
      if (event.type==SDL_EVENT_QUIT) state.running=false;
      if (event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        if (state.capture_key>=0) {
          state.settings.keys[static_cast<std::size_t>(state.capture_key)]=event.key.scancode;
          state.capture_key=-1;
          state.key_down.fill(false);
          save_settings(state);
        } else {
          if (event.key.key==SDLK_ESCAPE) state.options_open=!state.options_open;
          if (event.key.key==SDLK_F2) { state.game->reset(); state.runtime_error.clear(); state.paused=false; }
          if (event.key.key==SDLK_F11) {
            state.settings.fullscreen=!state.settings.fullscreen;
            SDL_SetWindowFullscreen(window,state.settings.fullscreen);
            save_settings(state);
          }
        }
      }
      if (event.type==SDL_EVENT_KEY_UP || event.type==SDL_EVENT_KEY_DOWN) {
        if (state.capture_key<0) {
          const bool pressed=event.type==SDL_EVENT_KEY_DOWN;
          for (std::size_t i=0;i<kActionCount;++i)
            if (state.settings.keys[i]==event.key.scancode) state.key_down[i]=pressed;
        }
      }
      if (event.type==SDL_EVENT_GAMEPAD_ADDED && state.gamepad==nullptr) {
        state.gamepad=SDL_OpenGamepad(event.gdevice.which);
      } else if (event.type==SDL_EVENT_GAMEPAD_REMOVED && state.gamepad &&
                 SDL_GetGamepadID(state.gamepad)==event.gdevice.which) {
        SDL_CloseGamepad(state.gamepad);
        state.gamepad=nullptr;
        state.button_down.fill(false);
      } else if (event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
                 event.type==SDL_EVENT_GAMEPAD_BUTTON_UP) {
        const bool pressed=event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        const auto button=static_cast<SDL_GamepadButton>(event.gbutton.button);
        if (pressed && state.capture_button>=0) {
          state.settings.buttons[static_cast<std::size_t>(state.capture_button)]=button;
          state.capture_button=-1;
          state.button_down.fill(false);
          save_settings(state);
        } else {
          for (std::size_t i=0;i<state.settings.buttons.size();++i)
            if (state.settings.buttons[i]==button) state.button_down[i]=pressed;
        }
      }
    }

    const Uint64 now=SDL_GetTicksNS();
    if (!state.paused && now>=next_frame) {
      auto input=make_input(state);
      state.game->run_frame(input);
      if (audio) {
        auto samples=state.game->take_audio_samples();
        if (state.settings.muted) std::fill(samples.begin(),samples.end(),0.0F);
        else for (auto& sample:samples) sample=std::clamp(sample*state.settings.volume,-1.0F,1.0F);
        if (!samples.empty()) SDL_PutAudioStreamData(
            audio,samples.data(),static_cast<int>(samples.size()*sizeof(float)));
      }
      if (!state.game->last_error().empty()) {
        state.runtime_error=std::string(state.game->last_error());
        state.paused=true;
      }
      next_frame=now+frame_period;
    } else if (state.step_requested) {
      const auto input=make_input(state);
      state.game->run_frame(input);
      state.step_requested=false;
      if (!state.game->last_error().empty()) {
        state.runtime_error=std::string(state.game->last_error());
        state.paused=true;
      }
    }

    const auto frame=state.game->video_frame();
    if (frame.width>0 && frame.height>0 && frame.argb_pixels.size()>=
        static_cast<std::size_t>(frame.width)*frame.height) {
      if (!state.texture || state.texture_width!=frame.width || state.texture_height!=frame.height) {
        if (state.texture) SDL_DestroyTexture(state.texture);
        state.texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING,static_cast<int>(frame.width),
            static_cast<int>(frame.height));
        state.texture_width=frame.width;
        state.texture_height=frame.height;
        if (state.texture) SDL_SetTextureScaleMode(
            state.texture,state.settings.linear_filter?SDL_SCALEMODE_LINEAR:SDL_SCALEMODE_NEAREST);
      }
      if (state.texture) {
        SDL_UpdateTexture(state.texture,nullptr,frame.argb_pixels.data(),
            frame.pitch_bytes?static_cast<int>(frame.pitch_bytes):
              static_cast<int>(frame.width*sizeof(std::uint32_t)));
        SDL_SetRenderDrawColor(renderer,0,0,0,255);
        SDL_RenderClear(renderer);
        int output_width=0,output_height=0;
        SDL_GetRenderOutputSize(renderer,&output_width,&output_height);
        const float aspect=static_cast<float>(frame.width)/static_cast<float>(frame.height);
        float width=static_cast<float>(output_width);
        float height=width/aspect;
        if (height>static_cast<float>(output_height)) {
          height=static_cast<float>(output_height);
          width=height*aspect;
        }
        if (state.settings.integer_scale) {
          const int scale=std::max(1,std::min(output_width/static_cast<int>(frame.width),
                                             output_height/static_cast<int>(frame.height)));
          width=static_cast<float>(frame.width*static_cast<std::uint32_t>(scale));
          height=static_cast<float>(frame.height*static_cast<std::uint32_t>(scale));
        }
        const SDL_FRect destination{
          (static_cast<float>(output_width)-width)*0.5F,
          (static_cast<float>(output_height)-height)*0.5F,width,height};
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
    } else {
      SDL_SetRenderDrawColor(renderer,0,0,0,255);
      SDL_RenderClear(renderer);
    }

    ImGui_ImplSDL3_NewFrame();
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_FirstUseEver);
    ImGui::Begin("Game",nullptr,ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextUnformatted(GAME_LAUNCHER_PROJECT_NAME);
    ImGui::SameLine();
    if (ImGui::Button("Options (Esc)")) state.options_open=true;
    if (state.paused) ImGui::TextUnformatted("Paused");
    if (!state.runtime_error.empty())
      ImGui::TextColored(ImVec4(1.0F,0.3F,0.2F,1.0F),"%s",state.runtime_error.c_str());
    ImGui::End();
    draw_options(state);
    ImGui::Render();
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(),renderer);
    SDL_RenderPresent(renderer);
    SDL_Delay(1);
  }

  save_settings(state);
  if (state.gamepad) SDL_CloseGamepad(state.gamepad);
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
