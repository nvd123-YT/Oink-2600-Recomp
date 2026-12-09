#include "launcher/game_api.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>

int main() {
  auto game=recomp::create_game();
  assert(game);
  assert(game->last_error().empty());

  // Exercise a sustained native-only session, not merely adapter construction.
  for (int frame_index=0;frame_index<120;++frame_index) {
    recomp::InputState input;
    input.joysticks[0].left=(frame_index/15)%2==0;
    input.joysticks[0].fire=(frame_index/30)%2==0;
    input.joysticks[1].right=(frame_index/20)%2==0;
    input.paddles={
      static_cast<std::uint8_t>(frame_index%256),
      static_cast<std::uint8_t>((frame_index*2)%256),
      static_cast<std::uint8_t>((frame_index*3)%256),
      static_cast<std::uint8_t>((frame_index*5)%256)
    };
    input.paddle_fire={frame_index%2==0,frame_index%3==0};
    game->run_frame(input);
    assert(game->last_error().empty());
  }

  const auto frame=game->video_frame();
  assert(frame.width==160);
  assert(frame.height==262);
  assert(frame.pitch_bytes==160U*sizeof(std::uint32_t));
  assert(frame.argb_pixels.size()==160U*262U);
  const auto visible=std::count_if(frame.argb_pixels.begin(),frame.argb_pixels.end(),
      [](std::uint32_t pixel) { return pixel!=0xff000000U; });
  assert(visible>1000);
  return 0;
}
