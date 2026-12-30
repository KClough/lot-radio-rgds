// The oldest synths' pictures on a screen, as an old television would show them: trails of light that stream out from the light, a soft glow, and
// the lines of the tube. After CRT++ of the Lightsynth Collection (jedeyesniv-art, MIT-0); the OpenGL ES twin of the Apple TV app's old_look.mm
#pragma once
#include "../gl_kit.h"
#include <cstdint>

class OldLook
{
public:
	bool start(std::string& why);
	void drop();
	float length = 0.4f;		// seconds until a trail has half its light
	void clear() { fresh = true; }		// another visual: no trails of the last one
	// The next picture of the machine (0xAARRGGBB), dt seconds after the one before. x, y: where its light is. hue: the picture's own colour, below 0 when it has none
	void next(const uint32_t* pixels, int w, int h, float x, float y, float hue, float dt);
	void draw(GLuint fbo, int w, int h);
private:
	GLuint prog[4] = {}, vao = 0, picture = 0;
	gl::Target trail[2], glow[2];
	int pw = 0, ph = 0, turn = 0;
	float lx = 0.5f, ly = 0.5f, colour = -1;
	bool fresh = true;
};
// The colour of a picture's bright and coloured points, 0..1, or -1
float OldHue(const uint32_t* pixels, int count);
