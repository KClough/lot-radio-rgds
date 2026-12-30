// What the four oldest light synths hear of the music: the analysis of the Lightsynth Collection (music.cpp by jedeyesniv-art, MIT-0; after Neon's), without
// its capture: the sound is handed in. 20 bands from 50 Hz to 16 kHz, each measured against its own recent peak, and the beats
#pragma once
#include <complex>
#include <vector>

namespace music {

constexpr int kBands = 20;

struct Frame {
  float bands[kBands] = {};             // 0..1, low to high
  float bass = 0, mid = 0, treble = 0;  // averages of them
  bool beat = false;                    // one begins in this picture
  float beat_strength = 0;
  bool silent = true;                   // under -80 dB
  float level = 0, bass_level = 0;      // the loudness itself, 0..1 = -60..0 dB: of everything, and of the bass
  double silent_for = 0;                // seconds
};

class Listener {
 public:
  Listener();
  void Hear(const float *stereo, int frames); // 48 kHz
  Frame Next(double dt);                      // once a picture, dt seconds after the last one

 private:
  static constexpr int kFft = 2048;
  std::vector<float> ring_ = std::vector<float>(kFft), window_ = std::vector<float>(kFft);
  std::vector<std::complex<float>> spectrum_ = std::vector<std::complex<float>>(kFft);
  size_t at_ = 0;
  int lo_[kBands], hi_[kBands], many_ = 0;
  float peak_[kBands], level_[kBands] = {}, before_[kBands] = {}, rises_[64] = {};
  double since_ = 10, silent_ = 0;
};

}  // namespace music
