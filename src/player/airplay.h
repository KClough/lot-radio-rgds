// Sends the sound to one AirPlay speaker through cliairplay, a separate program (GPL-3.0).
// PCM goes to its stdin at playing speed and must never pause: after a gap some speakers stay silent.
#pragma once
#include "core/receiver.h"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace ba
{
	struct AirPlayTarget
	{
		std::string sender, host, txt;		// the program, the speaker's address, and its mDNS TXT record
		int port = 7000;
		static constexpr int LeadMs = 2500;		// LinkPlay speakers run dry with much less
	};

	class AirPlay
	{
	public:
		// 48 kHz stereo; fills a buffer that is already silent. heardAt: when the speaker plays its first sample, on the steady clock in ms
		using Pull = std::function<void(int16_t*, int, int64_t heardAt)>;

		// cut: what was pulled and not heard yet has been dropped
		AirPlay(Pull pull, std::function<void()> cut, std::function<void(CastErr)> lost);
		~AirPlay();
		AirPlay(const AirPlay&) = delete;
		AirPlay& operator=(const AirPlay&) = delete;

		void setTarget(const AirPlayTarget& t, bool now);	// now: a running session moves there. Otherwise the next one does
		void start();				// connects, or drops what is still queued when already playing (a jump, or a pause)
		void stop();				// silent at once. Returns before the session has ended
		void setVolume(int percent) { volume = percent; }
		bool wanted();				// started, and not lost since
		int64_t late() const { return shift; }	// ms the speaker plays behind the times given to pull

	private:
		void run();
		bool session(const AirPlayTarget& target);		// false when the speaker was lost or never answered
		bool halted();

		AirPlayTarget next;
		CastErr why = CastErr::None;			// only this object's thread uses it
		const Pull pull;
		const std::function<void()> cut;				// both are called from this object's thread
		const std::function<void(CastErr)> lost;
		std::atomic<int> volume{0};
		std::atomic<int64_t> shift{0};
		std::mutex m;
		std::condition_variable cv;
		bool want = false, again = false, moved = false, quit = false;
		std::thread thread;
	};
}
