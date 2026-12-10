#include "launcher/game_api.hpp"
#include "atari2600/cartridge.hpp"
#include "atari2600/machine.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <utility>
#include <vector>

namespace {
atari2600::AtariMachine make_test_machine() {
  atari2600::AtariMachine machine;
  std::vector<std::uint8_t> rom(4096,0xea);
  rom[4092]=0x00;
  rom[4093]=0xf0;
  auto cartridge=atari2600::parse_cartridge(std::move(rom),"machine-io-test");
  assert(cartridge);
  assert(machine.load(std::move(cartridge.cartridge)));
  return machine;
}

std::uint8_t read_bus(atari2600::CpuBus& bus,std::uint64_t& cycle,
                      std::uint16_t address) {
  bus.begin_instruction(cycle);
  const auto value=bus.read(address,0);
  bus.end_instruction(1);
  ++cycle;
  return value;
}

void write_bus(atari2600::CpuBus& bus,std::uint64_t& cycle,
               std::uint16_t address,std::uint8_t value) {
  bus.begin_instruction(cycle);
  bus.write(address,value,0);
  bus.end_instruction(1);
  ++cycle;
}

void advance_bus(atari2600::CpuBus& bus,std::uint64_t& cycle,unsigned count) {
  for (unsigned i=0;i<count;++i) {
    bus.begin_instruction(cycle);
    bus.end_instruction(1);
    ++cycle;
  }
}

void test_joystick_and_fire_inputs() {
  auto machine=make_test_machine();
  auto& bus=machine.native_cpu_bus();
  auto cycle=machine.cpu_cycles();

  // Player 0 (left port) uses SWCHA's upper nibble, active low.
  machine.set_joystick(0,{true,false,false,false,false});
  assert((read_bus(bus,cycle,0x0280)&0x10U)==0);
  machine.set_joystick(0,{false,true,false,false,false});
  assert((read_bus(bus,cycle,0x0280)&0x20U)==0);
  machine.set_joystick(0,{false,false,true,false,false});
  assert((read_bus(bus,cycle,0x0280)&0x40U)==0);
  machine.set_joystick(0,{false,false,false,true,false});
  assert((read_bus(bus,cycle,0x0280)&0x80U)==0);

  // Player 1 (right port) uses SWCHA's lower nibble, active low.
  machine.set_joystick(1,{true,false,false,false,false});
  assert((read_bus(bus,cycle,0x0280)&0x01U)==0);
  machine.set_joystick(1,{false,true,false,false,false});
  assert((read_bus(bus,cycle,0x0280)&0x02U)==0);
  machine.set_joystick(1,{false,false,true,false,false});
  assert((read_bus(bus,cycle,0x0280)&0x04U)==0);
  machine.set_joystick(1,{false,false,false,true,false});
  assert((read_bus(bus,cycle,0x0280)&0x08U)==0);

  machine.set_joystick(0,{false,false,false,false,true});
  assert((read_bus(bus,cycle,0x000c)&0x80U)==0);
  machine.set_joystick(1,{false,false,false,false,true});
  assert((read_bus(bus,cycle,0x000d)&0x80U)==0);
  auto reads=machine.input_read_diagnostics();
  assert(reads.swcha_reads>=8);
  assert(reads.fire1_reads>0 && reads.fire2_reads>0);
  assert(reads.last_fire1==0x00U && reads.last_fire2==0x00U);
  machine.set_joystick(0,{});
  machine.set_joystick(1,{});
  (void)read_bus(bus,cycle,0x000c);
  (void)read_bus(bus,cycle,0x000d);
  reads=machine.input_read_diagnostics();
  assert(reads.last_fire1==0x80U && reads.last_fire2==0x80U);

  // Diagnostics expose the exact input bytes the Oink ROM stores for its
  // left/right sticks, plus the RIOT direction-register configuration.
  write_bus(bus,cycle,0x0084,0x0e);
  write_bus(bus,cycle,0x0085,0x0f);
  write_bus(bus,cycle,0x00dd,0x00);
  reads=machine.input_read_diagnostics();
  assert(reads.swacnt==0x00U);
  assert(reads.swcha_output==0xffU);
  assert(reads.ram_84==0x0eU && reads.ram_85==0x0fU);
  assert(reads.ram_dd==0x00U);
  assert(reads.cpu_pc==0xf000U);
}

void test_oink_console_switch_defaults() {
  auto machine=make_test_machine();
  auto& bus=machine.native_cpu_bus();
  auto cycle=machine.cpu_cycles();

  // Oink! standard play is difficulty B/B. RESET, SELECT and COLOR are
  // inactive (high) until a momentary button pulse is requested.
  machine.set_console_switches(0x3f);
  auto switches=read_bus(bus,cycle,0x0282);
  assert((switches&0xc0U)==0x00U);
  assert((switches&0x0bU)==0x0bU);

  machine.set_console_switches(0x3e); // RESET asserted low.
  switches=read_bus(bus,cycle,0x0282);
  assert((switches&0x01U)==0);
  machine.set_console_switches(0x3d); // SELECT asserted low.
  switches=read_bus(bus,cycle,0x0282);
  assert((switches&0x02U)==0);
  const auto reads=machine.input_read_diagnostics();
  assert(reads.swchb_reads==3);
  assert(reads.reset_asserted_reads==1);
  assert(reads.select_asserted_reads==1);
  assert(reads.last_swchb==0x3dU);
}

void test_tia_vertical_delay_latch() {
  auto machine=make_test_machine();
  auto& bus=machine.native_cpu_bus();
  auto cycle=machine.cpu_cycles();

  write_bus(bus,cycle,0x0009,0x00); // Black background.
  write_bus(bus,cycle,0x0006,0x0e); // Bright neutral player 0.
  write_bus(bus,cycle,0x0025,0x01); // VDELP0 selects the delayed latch.
  write_bus(bus,cycle,0x001b,0x80); // GRP0: leftmost bit on.
  write_bus(bus,cycle,0x001c,0x00); // GRP1 strobe transfers GRP0 to delayed P0.
  write_bus(bus,cycle,0x001b,0x00); // New GRP0 changes; delayed P0 remains 0x80.
  advance_bus(bus,cycle,24);

  // NTSC palette register $0E resolves to RGB ECECEC, not pure white.
  assert(machine.framebuffer()[40]==0xffecececU);
}

void test_vsync_frame_sync_and_ntsc_picture_origin() {
  auto machine=make_test_machine();
  auto& bus=machine.native_cpu_bus();
  auto cycle=machine.cpu_cycles();
  const auto align_to_scanline=[&]() {
    const auto remainder=static_cast<unsigned>(cycle%76U);
    if (remainder!=0U) advance_bus(bus,cycle,76U-remainder);
  };

  write_bus(bus,cycle,0x0009,0x0e); // Bright neutral background.
  align_to_scanline();
  write_bus(bus,cycle,0x0001,0x02); // Assert VBLANK through the top border.
  align_to_scanline();
  write_bus(bus,cycle,0x0000,0x02); // Assert VSYNC at a scanline boundary.
  align_to_scanline();              // Complete the first VSYNC scanline.
  advance_bus(bus,cycle,2U*76U);    // Two more complete VSYNC scanlines.
  write_bus(bus,cycle,0x0000,0x00); // Falling edge starts raster line zero.
  assert(machine.frame_count()==1U);

  // The first 37 scanlines after VSYNC clear are vertical blank. The
  // one-cycle register write leaves the bus at color clock 3; another 21
  // cycles reaches color clock 66, just before the first visible pixel clock.
  advance_bus(bus,cycle,37U*76U);
  write_bus(bus,cycle,0x0001,0x00); // Release VBLANK at the active-picture edge.
  advance_bus(bus,cycle,21U);
  // The active-image crop is fixed to the NTSC raster origin, independent
  // of host window size. Verify the shared video contract constants here;
  // the frame-boundary behavior itself is asserted below.
  assert(atari2600::AtariMachine::NtscFirstVisibleLine==37);
  assert(atari2600::AtariMachine::NtscVisibleHeight==192);

  // Once VSYNC has been observed, the old fixed-262-line fallback must not
  // advance frames independently. Only the next VSYNC falling edge does.
  advance_bus(bus,cycle,262U*76U);
  assert(machine.frame_count()==1U);
  write_bus(bus,cycle,0x0000,0x02);
  advance_bus(bus,cycle,3U*76U);
  assert(machine.frame_count()==1U);
  write_bus(bus,cycle,0x0000,0x00);
  assert(machine.frame_count()==2U);
}

void test_ntsc_palette_lookup() {
  auto machine=make_test_machine();
  auto& bus=machine.native_cpu_bus();
  auto cycle=machine.cpu_cycles();

  // TIA color $1E is bright yellow in the standard NTSC palette.
  write_bus(bus,cycle,0x0009,0x1e);
  advance_bus(bus,cycle,40);
  assert(machine.framebuffer()[60]==0xfffcfc54U);
}

void test_hmove_blanks_only_eight_pixels() {
  auto machine=make_test_machine();
  auto& bus=machine.native_cpu_bus();
  auto cycle=machine.cpu_cycles();

  write_bus(bus,cycle,0x0009,0x0e); // Bright neutral NTSC background.
  write_bus(bus,cycle,0x002a,0x00); // HMOVE.
  advance_bus(bus,cycle,68);

  const auto pixels=machine.framebuffer();
  assert(pixels[0]==0xff000000U);
  assert(pixels[7]==0xff000000U);
  assert(pixels[8]==0xffecececU);
  assert(pixels[159]==0xffecececU);
}
} // namespace

int main() {
  auto game=recomp::create_game();
  assert(game);
  assert(!game->is_loaded());
  assert(game->last_error().empty());

  const auto frame=game->video_frame();
  assert(frame.width==160);
  assert(frame.height==192);
  assert(frame.pitch_bytes==160U*sizeof(std::uint32_t));
  assert(frame.argb_pixels.size()==160U*192U);

  const auto test_path=std::filesystem::temp_directory_path()/
    "oink-recomp-invalid-dump-test.bin";
  {
    std::ofstream output(test_path,std::ios::binary|std::ios::trunc);
    assert(output);
    const std::array<std::uint8_t,4096> wrong_dump{};
    output.write(reinterpret_cast<const char*>(wrong_dump.data()),
                 static_cast<std::streamsize>(wrong_dump.size()));
    assert(output);
  }
  assert(!game->load_game_file(test_path));
  assert(!game->is_loaded());
  assert(game->last_error().find("does not match")!=std::string_view::npos);
  std::error_code ignored;
  std::filesystem::remove(test_path,ignored);

  test_joystick_and_fire_inputs();
  test_oink_console_switch_defaults();
  test_tia_vertical_delay_latch();
  test_vsync_frame_sync_and_ntsc_picture_origin();
  test_ntsc_palette_lookup();
  test_hmove_blanks_only_eight_pixels();
  return 0;
}
