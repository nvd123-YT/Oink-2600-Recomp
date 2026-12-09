#pragma once
#include <cstddef>
#include <cstdint>
namespace atari2600_generated {
inline constexpr std::size_t kCartridgeSize=4096;
inline constexpr std::uint16_t kResetVector=0xF000;
inline constexpr char kCartridgeSha256[]="16c0c373238d0886c442a713f61883e1bbaf00769d190bf42c33f229c08695d6";
extern const std::uint8_t kCartridgeBytes[kCartridgeSize];
} // namespace atari2600_generated
