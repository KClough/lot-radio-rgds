// A Commodore 64 that is just large enough for Psychedelia (Jeff Minter, 1984), written for this app: the 6502, the 60 interrupts a second, the keys and the
// joystick, and a screen of 40 by 24 coloured signs. No sound, no disk drive, and nothing of Commodore's ROMs: what the program calls there is done here
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "mos6502.h"

namespace old {

/// The files in a disk picture (.d64), by name; of each its bytes
std::vector<uint8_t> FromD64(const std::vector<uint8_t> &disk, std::string *why);

class C64 {
 public:
  static constexpr int kColumns = 40, kRows = 24; // the 25th row is the program's line for its messages
  static constexpr double kRate = 985248.0 / 19656; // pictures a second: 50.12
  /// A program with its address in front, that begins with SYS
  bool Start(const std::vector<uint8_t> &prg, std::string *why);
  /// One picture further. stick: 1 up, 2 down, 4 left, 8 right, 16 fire. key: its number on the keyboard's grid, 64 for none
  void Frame(int stick, int key, bool shift = false);
  uint8_t *Ram() { return ram_.data(); }
  /// The colour (0 to 15) and the sign of each place
  uint8_t Colour(int x, int y) const { return colour_[size_t(y * 40 + x)] & 15; }
  uint8_t Sign(int x, int y) const { return ram_[size_t(0x400 + y * 40 + x)]; }
  void Phase(int cycles) { clock_ = cycles; } // tests: where in a picture the program begins
  static uint32_t Rgb(int colour); // 0xAARRGGBB
  bool Lost() const { return lost_; } // the program did something that this machine does not know
  int Unknown() const { return cpu_.unknown; }

  uint8_t Read(uint16_t a) { return a < 0xD000 ? ram_[a] : Far(a); }
  void Write(uint16_t a, uint8_t v) { if (a < 0xD000 || a >= 0xE000) ram_[a] = v; else if (a >= 0xD800 && a < 0xDC00) colour_[size_t(a - 0xD800)] = v; }

 private:
  uint8_t Far(uint16_t a);
  bool Rom(); // the processor is in the ROM: does what the routine there would do
  std::array<uint8_t, 65536> ram_{};
  std::array<uint8_t, 1024> colour_{};
  std::array<uint8_t, 256> chance_{};
  mos::Cpu cpu_;
  int64_t clock_ = 0, end_ = 0, irq_ = 0;
  int stick_ = 0, key_ = 64;
  bool shift_ = false, lost_ = false;
};

/// The shape of a sign: eight rows from the top, the left dot in the highest bit. Only the sixteen signs that Psychedelia paints with, drawn for this app
const std::array<uint8_t, 8> &SignOf(uint8_t code);

}  // namespace old
