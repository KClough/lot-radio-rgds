#include "loading.h"
#include <cmath>

namespace ba
{
	namespace
	{
		constexpr int Blink = 300, Fade = 300, In = 400, Step = 33;	// milliseconds
		constexpr float Shapes[3][3][2] = {{{59.13f, 0}, {74.045f, 91.478f}, {38.233f, 85.806f}}, {{80.19f, 25.633f}, {83.875f, 79.611f}, {23.915f, 70.114f}}, {{74.898f, 34.106f}, {100, 63.773f}, {0, 79.611f}}};
		constexpr float Pi = 3.14159265f;
		float ease(float t) { return t * t * (3 - 2 * t); }
	}

	bool Loading::update(int64_t now, bool waiting)
	{
		since = !waiting ? 0 : since ? since : now;
		bool show = since && now - since >= Blink;		// not for a blink
		if (!show && alpha <= 0) return false;
		if (alpha <= 0) { begun = now; last = now - Step; }
		if (now - last < Step) return false;
		float d = std::min<int64_t>(now - last, 100) / (float)Fade;
		alpha = std::max(0.0f, std::min(1.0f, alpha + (show ? d : -d)));
		last = now;
		return true;
	}

	void Loading::dark(Canvas& c) const { if (on()) c.fill({0, 0, 640, 480}, rgb(0, (uint8_t)(128 * alpha))); }

	void Loading::draw(Canvas& c, int cx, int cy, int size) const
	{
		if (!on()) return;
		float t = (last - begun) / 1000.0f, step = std::fmod(t, 1.5f) / 0.5f, in = ease(std::min(1.0f, t * 1000 / In));
		int a = (int)step % 3, b = (a + 1) % 3;
		float k = ease(std::min(1.0f, (step - (int)step) / 0.4f));		// 0.2 seconds to the next shape, 0.3 as it is
		a = (a + 2) % 3; b = (b + 2) % 3;
		// Each shape turns around its own middle, as on the site
		float p[3][2], turn = t * 2 * Pi / 4 - Pi * (1 - in), s = size / 100.0f * std::max(0.01f, in);
		auto middle = [](const float (&v)[3][2], int i) { return (std::min({v[0][i], v[1][i], v[2][i]}) + std::max({v[0][i], v[1][i], v[2][i]})) / 2; };
		for (int i = 0; i < 3; i++)
		{
			float x = (Shapes[a][i][0] - middle(Shapes[a], 0)) * (1 - k) + (Shapes[b][i][0] - middle(Shapes[b], 0)) * k;
			float y = (Shapes[a][i][1] - middle(Shapes[a], 1)) * (1 - k) + (Shapes[b][i][1] - middle(Shapes[b], 1)) * k;
			p[i][0] = cx + (x * std::cos(turn) - y * std::sin(turn)) * s;
			p[i][1] = cy + (x * std::sin(turn) + y * std::cos(turn)) * s;
		}
		c.triangle(p, 16 * s + 2.5f * in, rgb(0xFFFFFF, (uint8_t)(255 * alpha)));
		c.triangle(p, 16 * s, rgb(0, (uint8_t)(255 * alpha)));
	}
}
