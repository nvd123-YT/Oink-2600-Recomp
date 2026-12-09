#include "launcher/game_api.hpp"
#include "atari2600/machine.hpp"
#include "native_blocks.hpp"
#include "native_game_data.hpp"
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
class GeneratedNativeGame final : public recomp::Game {
  atari2600::AtariMachine machine_;
  std::string error_;
public:
  GeneratedNativeGame() {
    std::vector<std::uint8_t> bytes(atari2600_generated::kCartridgeBytes,atari2600_generated::kCartridgeBytes+atari2600_generated::kCartridgeSize);
    auto cartridge=atari2600::parse_cartridge(std::move(bytes),"generated-native-data");
    if (!cartridge) error_=cartridge.error;
    else if (!machine_.load(std::move(cartridge.cartridge))) error_=std::string(machine_.last_error());
  }
  void reset() override { if (machine_.loaded()) machine_.reset(); error_.clear(); }
  void run_frame(const recomp::InputState& input) override {
    if (!error_.empty() || !machine_.loaded()) return;
    for (unsigned player=0;player<2;++player) {
      const auto& joy=input.joysticks[player];
      machine_.set_joystick(player,{joy.up,joy.down,joy.left,joy.right,joy.fire});
      machine_.set_paddle_fire(player,input.paddle_fire[player]);
    }
    for (unsigned paddle=0;paddle<4;++paddle) machine_.set_paddle(paddle,input.paddles[paddle]);
    std::uint8_t switches=0xff;
    if (input.reset_pressed) switches=static_cast<std::uint8_t>(switches&~0x01U);
    if (input.select_pressed) switches=static_cast<std::uint8_t>(switches&~0x02U);
    if (input.color_pressed) switches=static_cast<std::uint8_t>(switches&~0x08U);
    machine_.set_console_switches(switches);
    const auto result=machine_.run_native_frame(&atari2600_generated::execute_native_block);
    if (!result.ok) error_=result.error;
  }
  recomp::VideoFrame video_frame() const override {
    return {static_cast<std::uint32_t>(atari2600::AtariMachine::ScreenWidth),static_cast<std::uint32_t>(atari2600::AtariMachine::NtscHeight),static_cast<std::uint32_t>(atari2600::AtariMachine::ScreenWidth*sizeof(std::uint32_t)),machine_.framebuffer()};
  }
  std::vector<float> take_audio_samples() override { return machine_.take_audio_samples(); }
  std::string_view last_error() const override { return error_; }
};
} // namespace

std::unique_ptr<recomp::Game> recomp::create_game() {
  return std::make_unique<GeneratedNativeGame>();
}
