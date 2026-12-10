#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace recomp {
struct JoystickInput { bool up{}; bool down{}; bool left{}; bool right{}; bool fire{}; };
struct InputState {
  std::array<JoystickInput,2> joysticks{};
  std::array<std::uint8_t,4> paddles{128,128,128,128};
  std::array<bool,2> paddle_fire{};
  bool reset_pressed{};
  bool select_pressed{};
  bool color_pressed{};
  bool left_difficulty_b{true};
  bool right_difficulty_b{true};
};
struct InputDiagnostics {
  InputState applied{};
  std::uint64_t swcha_reads{};
  std::uint64_t swchb_reads{};
  std::uint64_t reset_asserted_reads{};
  std::uint64_t select_asserted_reads{};
  std::uint64_t fire1_reads{};
  std::uint64_t fire2_reads{};
  std::uint8_t last_swcha{0xff};
  std::uint8_t last_swchb{0xff};
  std::uint8_t last_fire1{0x80};
  std::uint8_t last_fire2{0x80};
  std::uint8_t swacnt{};
  std::uint8_t swcha_output{0xff};
  std::uint16_t cpu_pc{};
  std::uint8_t cpu_a{},cpu_x{},cpu_y{},cpu_sp{},cpu_status{};
  // Oink uses these zero-page bytes to cache the sampled left/right joystick
  // nibbles and select the currently active controller.
  std::uint8_t ram_84{},ram_85{},ram_dd{};
};
struct VideoFrame {
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t pitch_bytes{};
  std::span<const std::uint32_t> argb_pixels;
};
class Game {
public:
  virtual ~Game() = default;
  virtual bool load_game_file(const std::filesystem::path& path) = 0;
  [[nodiscard]] virtual bool is_loaded() const noexcept = 0;
  virtual void reset() = 0;
  virtual void run_frame(const InputState& input) = 0;
  [[nodiscard]] virtual VideoFrame video_frame() const = 0;
  [[nodiscard]] virtual std::vector<float> take_audio_samples() = 0;
  [[nodiscard]] virtual std::string_view last_error() const = 0;
  [[nodiscard]] virtual InputDiagnostics input_diagnostics() const = 0;
};
[[nodiscard]] std::unique_ptr<Game> create_game();
} // namespace recomp
