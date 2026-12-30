// See old_music.h
#include "old_music.h"

#include <algorithm>
#include <cmath>

namespace music {

namespace {
void Fft(std::vector<std::complex<float>> &a) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
  static const std::vector<std::complex<float>> turn = [] { std::vector<std::complex<float>> t(1024); for (size_t i = 0; i < 1024; ++i) t[i] = std::polar(1.f, -2 * 3.14159265358979f * float(i) / 2048); return t; }();
  for (size_t len = 2; len <= n; len <<= 1)
    for (size_t i = 0; i < n; i += len)
      for (size_t k = 0; k < len / 2; ++k) {
        const std::complex<float> u = a[i + k], w = turn[k * (n / len)], x = a[i + k + len / 2], v(x.real() * w.real() - x.imag() * w.imag(), x.real() * w.imag() + x.imag() * w.real());
        a[i + k] = u + v; a[i + k + len / 2] = u - v;
      }
}
}  // namespace

Listener::Listener() {
  for (int i = 0; i < kFft; ++i) window_[size_t(i)] = 0.5f - 0.5f * std::cos(2 * 3.14159265358979f * float(i) / (kFft - 1));
  for (int b = 0; b < kBands; ++b) {
    const double f0 = 50 * std::pow(320.0, double(b) / kBands), f1 = 50 * std::pow(320.0, double(b + 1) / kBands);
    lo_[b] = std::max(1, int(f0 * kFft / 48000)); hi_[b] = std::max(lo_[b] + 1, int(f1 * kFft / 48000)); peak_[b] = -60;
  }
}

void Listener::Hear(const float *s, int n) { for (int i = 0; i < n; ++i) { ring_[at_] = (s[i * 2] + s[i * 2 + 1]) / 2; at_ = (at_ + 1) % kFft; } }

Frame Listener::Next(double dt) {
  Frame f; dt = std::clamp(dt, 0.0, 0.1);
  double squares = 0;
  for (size_t i = 0; i < kFft; ++i) { const float s = ring_[(at_ + i) % kFft]; squares += double(s) * s; spectrum_[i] = {s * window_[i], 0}; }
  f.silent = std::sqrt(squares / kFft) < 1e-4; f.level = float(std::clamp((10 * std::log10(squares / kFft + 1e-12) + 60) / 60, 0.0, 1.0));
  Fft(spectrum_);
  float db[kBands], loudest = -200, bass = -200;
  for (int b = 0; b < kBands; ++b) {
    double power = 0; for (int k = lo_[b]; k < hi_[b]; ++k) power += std::norm(spectrum_[size_t(k)]);
    db[b] = float(10 * std::log10(power / (hi_[b] - lo_[b]) + 1e-12)); peak_[b] = std::max(db[b], peak_[b] - float(6 * dt)); loudest = std::max(loudest, peak_[b]); if (b < 5) bass = std::max(bass, db[b]);
  }
  const float release = float(std::exp(-dt / 0.12));
  for (int b = 0; b < kBands; ++b) {
    const float t = f.silent ? 0 : std::clamp((db[b] - (std::max(peak_[b], loudest - 24) - 30)) / 30, 0.f, 1.f);
    before_[b] = level_[b]; f.bands[b] = level_[b] = t >= level_[b] ? t : t + (level_[b] - t) * release;
  }
  auto mean = [&](int a, int b) { float s = 0; for (int i = a; i < b; ++i) s += level_[i]; return s / float(b - a); };
  f.bass = mean(0, 5); f.mid = mean(5, 13); f.treble = mean(13, kBands); f.bass_level = f.silent ? 0 : std::clamp((bass - 54 + 60) / 60, 0.f, 1.f);
  // a beat: the low bands rise more than they did lately
  float rise = 0, m = 0, v = 0; for (int b = 0; b < 7; ++b) rise += std::max(0.f, level_[b] - before_[b]) * (b < 4 ? 1.f : 0.5f);
  const int n = std::min(many_, 64); for (int i = 0; i < n; ++i) m += rises_[i]; m = n ? m / float(n) : 0; for (int i = 0; i < n; ++i) v += (rises_[i] - m) * (rises_[i] - m);
  const float over = std::max(0.35f, m + 1.6f * (n ? std::sqrt(v / float(n)) : 0)); rises_[many_++ % 64] = rise; if (many_ > 1 << 20) many_ = 64; since_ += dt;
  if (!f.silent && rise > over && since_ > 0.25) { f.beat = true; f.beat_strength = std::clamp(rise / (over * 2), 0.f, 1.f); since_ = 0; }
  silent_ = f.silent ? silent_ + dt : 0; f.silent_for = silent_; return f;
}

}  // namespace music
