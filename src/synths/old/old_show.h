// The four oldest light synths, each a program in a machine that the music plays: sound in, small pictures out, as the machine drew them
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "old_guard.h"
#include "old_music.h"

namespace old {

class Show {
 public:
  virtual ~Show() = default;
  virtual int Count() const = 0;
  virtual std::string Name(int visual) const = 0;
  virtual void Select(int visual) = 0;
  virtual void Hold(bool on) = 0;           // it stays as it is; the music still plays it
  virtual double Rate() const = 0;          // pictures a second
  virtual bool Lost() const = 0;            // the program stopped
  virtual std::vector<int> Quiet() const { return {}; } // visuals that do not come by themselves
  virtual std::vector<int> Hard() const { return {}; }  // visuals that flash harder than the limit, in spite of the guard
  void Hear(const float *stereo, int frames) { ear_.Hear(stereo, frames); } // 48 kHz
  /// The next picture
  void Next();
  const uint32_t *Pixels() const { return shown_; } // 0xAARRGGBB
  int Width() const { return w_; }
  int Height() const { return h_; }
  double X() const { return x_; }           // where the light is, 0..1
  double Y() const { return y_; }
  int Held() const { return guard_.Engaged(); } // pictures that the flash guard changed

 protected:
  /// Draws into px_ (w_ by h_) and returns how bright it is to be shown
  virtual float Draw(const music::Frame &f, double dt) = 0;
  std::vector<uint32_t> px_;
  int w_ = 0, h_ = 0;
  double x_ = 0.5, y_ = 0.5;

 private:
  music::Listener ear_;
  FlashGuard guard_{0.05, 0.04};            // stricter than the limit of 0.1: the look on the screen makes the steps larger
  const uint32_t *shown_ = nullptr;
  double t_ = 0;
};

/// From the disk picture (.d64) of Psychedelia, 1984. Null and why when it is not right
std::unique_ptr<Show> Psychedelia(const std::vector<uint8_t> &disk, std::string *why);
/// From the disk picture (.atr) of Colourspace, 1985
std::unique_ptr<Show> Colourspace(const std::vector<uint8_t> &disk, std::string *why);

}  // namespace old
