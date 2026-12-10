#include "launcher/game_api.hpp"
#include "atari2600/cartridge.hpp"
#include "atari2600/machine.hpp"
#include "native_blocks.hpp"
#include "native_game_data.hpp"
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace {
class GeneratedNativeGame final : public recomp::Game {
  atari2600::AtariMachine machine_;
  std::string error_;
  recomp::InputState last_input_{};
public:
  bool load_game_file(const std::filesystem::path& path) override {
    auto result = atari2600::load_cartridge(path);
    if (!result) {
      error_ = result.error;
      return false;
    }
    if (result.cartridge.size() != atari2600_generated::kCartridgeSize) {
      error_ = "This Oink! recomp requires the original 4 KiB cartridge dump.";
      return false;
    }
    if (result.cartridge.sha256 != atari2600_generated::kCartridgeSha256) {
      error_ = "This dump does not match the Oink! build. Select your original "
               "Oink! (USA) Atari 2600 dump; other ROMs cannot run with these "
               "precompiled native game blocks.";
      return false;
    }
    if (result.cartridge.reset_vector != atari2600_generated::kResetVector) {
      error_ = "The selected dump has an unexpected reset vector and cannot be "
               "used by this Oink! build.";
      return false;
    }
    if (!machine_.load(std::move(result.cartridge))) {
      error_ = std::string(machine_.last_error());
      return false;
    }
    error_.clear();
    return true;
  }
  [[nodiscard]] bool is_loaded() const noexcept override { return machine_.loaded(); }
  void reset() override {
    if (machine_.loaded()) machine_.reset();
    last_input_ = {};
    error_.clear();
  }
  void run_frame(const recomp::InputState& input) override {
    if (!error_.empty() || !machine_.loaded()) return;
    last_input_ = input;
    for (unsigned player = 0; player < 2; ++player) {
      const auto& joy = input.joysticks[player];
      machine_.set_joystick(player,{joy.up,joy.down,joy.left,joy.right,joy.fire});
      machine_.set_paddle_fire(player,input.paddle_fire[player]);
    }
    for (unsigned paddle = 0; paddle < 4; ++paddle)
      machine_.set_paddle(paddle,input.paddles[paddle]);
    // Oink!'s normal rules require both Atari difficulty switches at B.
    // SWCHB bits 6 and 7 are 0 for B and 1 for A.
    std::uint8_t switches = 0x3f;
    if (!input.left_difficulty_b)
      switches = static_cast<std::uint8_t>(switches | 0x40U);
    if (!input.right_difficulty_b)
      switches = static_cast<std::uint8_t>(switches | 0x80U);
    if (input.reset_pressed) switches = static_cast<std::uint8_t>(switches & ~0x01U);
    if (input.select_pressed) switches = static_cast<std::uint8_t>(switches & ~0x02U);
    if (input.color_pressed) switches = static_cast<std::uint8_t>(switches & ~0x08U);
    machine_.set_console_switches(switches);
    const auto result = machine_.run_native_frame(&atari2600_generated::execute_native_block);
    if (!result.ok) error_ = result.error;
  }
  recomp::VideoFrame video_frame() const override {
    constexpr std::uint32_t width =
      static_cast<std::uint32_t>(atari2600::AtariMachine::ScreenWidth);
    constexpr std::uint32_t height =
      static_cast<std::uint32_t>(atari2600::AtariMachine::NtscVisibleHeight);
    // The NTSC Atari picture begins after the 37-line VBLANK interval.
    // This origin is aligned by the TIA when the ROM clears VSYNC.
    constexpr std::size_t first_visible_line =
      static_cast<std::size_t>(atari2600::AtariMachine::NtscFirstVisibleLine);
    const auto pixels = machine_.framebuffer();
    const auto first_pixel = first_visible_line * width;
    return {width,height,width*static_cast<std::uint32_t>(sizeof(std::uint32_t)),
      pixels.subspan(first_pixel,static_cast<std::size_t>(width)*height)};
  }
  std::vector<float> take_audio_samples() override { return machine_.take_audio_samples(); }
  [[nodiscard]] std::string_view last_error() const override { return error_; }
  [[nodiscard]] recomp::InputDiagnostics input_diagnostics() const override {
    const auto reads=machine_.input_read_diagnostics();
    recomp::InputDiagnostics result{};
    result.applied=last_input_;
    result.swcha_reads=reads.swcha_reads;
    result.swchb_reads=reads.swchb_reads;
    result.reset_asserted_reads=reads.reset_asserted_reads;
    result.select_asserted_reads=reads.select_asserted_reads;
    result.fire1_reads=reads.fire1_reads;
    result.fire2_reads=reads.fire2_reads;
    result.last_swcha=reads.last_swcha;
    result.last_swchb=reads.last_swchb;
    result.last_fire1=reads.last_fire1;
    result.last_fire2=reads.last_fire2;
    result.swacnt=reads.swacnt;
    result.swcha_output=reads.swcha_output;
    result.cpu_pc=reads.cpu_pc;
    result.cpu_a=reads.cpu_a;
    result.cpu_x=reads.cpu_x;
    result.cpu_y=reads.cpu_y;
    result.cpu_sp=reads.cpu_sp;
    result.cpu_status=reads.cpu_status;
    result.ram_84=reads.ram_84;
    result.ram_85=reads.ram_85;
    result.ram_dd=reads.ram_dd;
    return result;
  }
};
} // namespace
std::unique_ptr<recomp::Game> recomp::create_game() {
  return std::make_unique<GeneratedNativeGame>();
}
