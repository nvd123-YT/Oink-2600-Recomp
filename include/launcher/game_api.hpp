#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace recomp {

struct JoystickInput {
  bool up{};
  bool down{};
  bool left{};
  bool right{};
  bool fire{};
};

struct InputState {
  std::array<JoystickInput,2> joysticks{};
  // Four analog paddle resistances, 0 = shortest charge time, 255 = longest.
  std::array<std::uint8_t,4> paddles{128,128,128,128};
  std::array<bool,2> paddle_fire{};
  bool reset_pressed{};
  bool select_pressed{};
  bool color_pressed{};
};

struct VideoFrame {
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t pitch_bytes{};
  std::span<const std::uint32_t> argb_pixels;
};

// Generated game runtime adapter. The recompiler emits the implementation
// and factory in src/generated/game_entry.cpp; this launcher is deliberately
// independent of the original Atari2600Recomp tool installation.
class Game {
public:
  virtual ~Game() = default;
  virtual void reset() = 0;
  virtual void run_frame(const InputState& input) = 0;
  [[nodiscard]] virtual VideoFrame video_frame() const = 0;
  [[nodiscard]] virtual std::vector<float> take_audio_samples() = 0;
  [[nodiscard]] virtual std::string_view last_error() const = 0;
};

[[nodiscard]] std::unique_ptr<Game> create_game();

} // namespace recomp
