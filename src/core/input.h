// Buttons, touches and status values shared by the platform layer, the app and the views.
#pragma once

namespace ba
{
	enum class Btn { None, A, B, X, Y, L, R, Up, Down, Left, Right, Start, Select, L2, R2, Home };
	enum class MediaKey { None, Play, Pause, Next, Previous };	// the buttons of Bluetooth headphones and speakers
	enum class Touch { Down, Move, Up };
	struct SysInfo
	{
		int battery = -1;		// percent, -1 unknown
		bool charging = false;
		int wifi = -1;			// 0 off, 1-3 strength, -1 unknown
		int hour = 0, minute = 0;
	};
}
