// All drawing and touch coordinates are on a 640x480 grid, scaled to the panel.
#pragma once

namespace ba
{
	struct Rect
	{
		int x = 0, y = 0, w = 0, h = 0;
		bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
	};
}
