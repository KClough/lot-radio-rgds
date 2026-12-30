// An Atari 800 (PAL) that is just large enough for Colourspace (Jeff Minter, 1985), written for this app: the 6502, the picture that ANTIC and GTIA draw
// from a list in memory, their two interrupts, the keys and the joystick. No sound, no disk drive, and nothing of Atari's ROMs: the little that the program
// needs of them is done here
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "mos6502.h"

namespace old {

class Atari {
 public:
  static constexpr int kColumns = 80, kLines = 184; // the picture under the program's line for its messages
  static constexpr double kRate = 1773447.0 / (312 * 114); // pictures a second: 49.86
  /// A disk picture (.atr) that starts by itself
  bool Start(const std::vector<uint8_t> &atr, std::string *why);
  /// One picture further. stick: 1 up, 2 down, 4 left, 8 right, 16 fire. key: the keyboard's own code, 255 for none
  void Frame(int stick, int key);
  uint8_t *Ram() { return ram_.data(); }
  /// Atari colours (hue in the high half, brightness in the low): kColumns in each of kLines
  const uint8_t *Picture() const { return picture_.data(); }
  bool Lost() const { return lost_; } // the program did something that this machine does not know
  int Unknown() const { return cpu_.unknown; }
  /// An Atari colour as 0xAARRGGBB
  static uint32_t Colour(uint8_t c);

  uint8_t Read(uint16_t a) { return a < 0xC000 ? ram_[a] : a >= 0xD010 && a < 0xD020 ? 0x0F : 0xFF; }
  void Write(uint16_t a, uint8_t v) {
    if (a < 0xC000) ram_[a] = v;
    else if (a >= 0xD012 && a < 0xD01B) gtia_[size_t(a - 0xD012)] = v & 0xFE;
    else if (a == 0xD01B) prior_ = v;
    else if (a == 0xD40E) nmien_ = v;
  }

 private:
  bool Rom(); // the processor is in the ROM: does what the routine there would do
  void Blank();
  int Line(int line); // one line of the picture; returns the cycles that ANTIC takes from the processor
  std::array<uint8_t, 65536> ram_{};
  std::array<uint8_t, kColumns * kLines> picture_{};
  std::array<uint8_t, 9> gtia_{}; // the four players' colours, the four playfield colours, the background
  mos::Cpu cpu_;
  int64_t clock_ = 0, end_ = 0;
  uint16_t list_ = 0, scan_ = 0;
  uint8_t prior_ = 0, nmien_ = 0, dma_ = 0, mode_ = 0;
  int left_ = 0, stick_ = 0, key_ = 255, held_ = 255, repeat_ = 0;
  bool ended_ = false, lost_ = false;
};

}  // namespace old
