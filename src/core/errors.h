#pragma once

namespace ba
{
	enum class Err { None, Network, Timeout, Stalled, Ended, Denied, NotFound, Unsupported, BadAddress, Tls, Audio };
	inline bool isTransient(Err e) { return e == Err::Network || e == Err::Timeout || e == Err::Stalled || e == Err::Ended; }
	const char* errText(Err e);		// short English text for the screen and the log
}
