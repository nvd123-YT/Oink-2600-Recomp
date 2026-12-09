#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace atari2600 {

enum class TvStandard { Ntsc, Pal };

struct Cartridge {
  std::vector<std::uint8_t> rom;
  std::uint16_t reset_vector{};
  std::string sha256;
  std::filesystem::path source;
  TvStandard tv_standard{TvStandard::Ntsc};

  [[nodiscard]] std::size_t size() const noexcept { return rom.size(); }
  [[nodiscard]] std::uint16_t read(std::uint16_t address) const noexcept;
};

struct CartridgeResult {
  Cartridge cartridge;
  std::string error;

  [[nodiscard]] explicit operator bool() const noexcept { return error.empty(); }
};

[[nodiscard]] CartridgeResult load_cartridge(const std::filesystem::path& path);
[[nodiscard]] CartridgeResult parse_cartridge(
    std::vector<std::uint8_t> bytes, std::filesystem::path source = {});

} // namespace atari2600
