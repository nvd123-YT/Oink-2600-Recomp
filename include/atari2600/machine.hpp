#pragma once

#include "atari2600/cartridge.hpp"
#include "atari2600/cpu_state.hpp"

#include <cstdint>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace atari2600 {

struct JoystickState {
  bool up{};
  bool down{};
  bool left{};
  bool right{};
  bool fire{};
};

struct PaddleState {
  std::uint8_t position{128};
  bool fire{};
};

struct MachineRunResult {
  bool ok{true};
  bool frame_advanced{false};
  std::uint64_t instructions{};
  std::uint64_t cpu_cycles{};
  std::string error;
};

// Counts and the latest values of the real Atari input ports read by the game.
// These counters are reset with the machine and are used by the launcher input
// diagnostic so host input can be distinguished from guest-side input reads.
struct InputReadDiagnostics {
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

// First playable-system integration target: 13-bit Atari address decoding,
// cycle-synchronized TIA/RIOT access, and a software-rendered 160-pixel raster.
// This currently supports linear 2 KiB/4 KiB cartridges only.
class AtariMachine final : private CpuBus {
public:
  static constexpr int ScreenWidth = 160;
  static constexpr int NtscHeight = 262;
  static constexpr int NtscFirstVisibleLine = 37;
  static constexpr int NtscVisibleHeight = 192;

  AtariMachine();
  ~AtariMachine();
  AtariMachine(AtariMachine&&) noexcept;
  AtariMachine& operator=(AtariMachine&&) noexcept;
  AtariMachine(const AtariMachine&) = delete;
  AtariMachine& operator=(const AtariMachine&) = delete;

  [[nodiscard]] bool load(Cartridge cartridge);
  void reset();
  [[nodiscard]] bool loaded() const noexcept;
  [[nodiscard]] const Cartridge& cartridge() const noexcept;
  [[nodiscard]] const CpuState& cpu_state() const noexcept;
  [[nodiscard]] CpuState& native_cpu_state() noexcept;
  [[nodiscard]] CpuBus& native_cpu_bus() noexcept;
  [[nodiscard]] std::span<const std::uint32_t> framebuffer() const noexcept;
  [[nodiscard]] std::vector<float> take_audio_samples();
  [[nodiscard]] std::uint64_t frame_count() const noexcept;
  [[nodiscard]] std::uint64_t cpu_cycles() const noexcept;
  [[nodiscard]] std::string_view last_error() const noexcept;
  [[nodiscard]] InputReadDiagnostics input_read_diagnostics() const noexcept;

  void set_joystick(unsigned player, JoystickState state);
  // Paddle indices 0/1 are on controller port 0; 2/3 are on port 1.
  // Positions range from 0 (fast charge) to 255 (slow charge).
  void set_paddle(unsigned paddle, std::uint8_t position);
  void set_paddle_fire(unsigned player, bool pressed);
  [[nodiscard]] std::uint8_t paddle_position(unsigned paddle) const noexcept;
  void set_console_switches(std::uint8_t active_low_switches) noexcept;

  [[nodiscard]] CpuStepResult step_instruction();
  [[nodiscard]] MachineRunResult run_frame(std::uint64_t max_cpu_cycles = 40000);
  // Executes only generated native block functions. A zero return from the
  // dispatcher means the current PC has no compiled block.
  [[nodiscard]] MachineRunResult run_native_frame(
      std::size_t (*dispatcher)(AtariMachine&),
      std::uint64_t max_cpu_cycles = 40000);
  [[nodiscard]] MachineRunResult run_native_frames(
      std::size_t (*dispatcher)(AtariMachine&), std::uint32_t frames,
      std::uint64_t max_cpu_cycles_per_frame = 40000);
  [[nodiscard]] MachineRunResult run_frames(std::uint32_t frames,
                                            std::uint64_t max_cpu_cycles_per_frame = 40000);
  [[nodiscard]] bool save_frame_ppm(const std::string& path,
                                    std::string& error) const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  void begin_instruction(std::uint64_t total_cycles) override;
  void end_instruction(std::uint8_t cycles) override;
  [[nodiscard]] std::uint8_t read(std::uint16_t address,
                                  std::uint8_t cycle_offset) override;
  void write(std::uint16_t address, std::uint8_t value,
             std::uint8_t cycle_offset) override;
  void after_instruction() override;
};

} // namespace atari2600
