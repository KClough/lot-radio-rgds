// neon_gles - Neon's list of commands on OpenGL ES 3: the twin of the Apple TV app's neon_metal. After Lightsynth's neon/src/nrender and its two shaders (MIT-0).
#pragma once
#include <GLES3/gl31.h>
#include <string>
#include <unordered_map>

#include "neon_play.h"

namespace neon {
class Screen {
 public:
  ~Screen() { Drop(); }
  bool Start(std::string &why);
  void Drop();                                  // gives everything back. What Neon made itself is lost with it
  void Lines(int lines);                        // 720 is Neon's own size
  void Play(const Frame &f);
  GLuint Picture() { return objects_[kScreen].t; }
  int Width() const { return int(kWide * scale_ + 0.5); } int Height() const { return int(kHigh720 * scale_ + 0.5); }
 private:
  struct Object { GLuint t = 0, f = 0; int tw = 0, th = 0; uint32_t w = 0, h = 0; bool target = false; };
  struct Pipe { GLuint p = 0; GLint vs = -1, ps = -1; };
  bool Make(Object &o, int w, int h); GLuint Buffer(Object &o); static void Free(Object &o); Pipe *Kind(int kind); GLuint Sample(const Sampler &s);
  GLuint corner_ = 0, black_ = 0, vao_ = 0, vbo_[4] = {}; int turn_ = 0; double scale_ = 1; std::string why_;
  std::unordered_map<uint32_t, Object> objects_; Pipe pipes_[27]; std::unordered_map<uint32_t, GLuint> samplers_;
};
}  // namespace neon
