#include "launcher/game_api.hpp"
#include <array>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string_view>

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
  return 0;
}
