// The loading graphic of thelotradio.com: a round-cornered triangle that turns once in 4 seconds and becomes the next of three
// shapes every half second, over the picture at half its brightness. Black with a thin white edge, as in the Apple TV app.
#pragma once
#include "ui/canvas.h"

namespace ba
{
	class Loading
	{
	public:
		bool update(int64_t now, bool waiting);		// true: it has to be drawn again
		bool on() const { return alpha > 0; }
		void dark(Canvas& c) const;					// over the picture
		void draw(Canvas& c, int cx, int cy, int size) const;

	private:
		int64_t since = 0, begun = 0, last = 0;
		float alpha = 0;
	};
}
