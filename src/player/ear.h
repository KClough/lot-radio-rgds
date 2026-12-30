// What the visuals listen to: the sound of the broadcast, on its way to the speaker.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace ba
{
	class Ear
	{
	public:
		// THE place to delay the visuals: when the sound is heard later than it is handed over (AirPlay: about 2.5 seconds),
		// give that time here and the pictures move with what is heard. Can be changed at any time
		void setDelay(double seconds) { late = (size_t)(std::max(0.0, std::min(10.0, seconds)) * Rate) * 2; }

		void forget() { waiting.clear(); std::lock_guard<std::mutex> l(m); pcm.clear(); }	// what was not heard yet will not be heard

		void listen(bool on) { std::lock_guard<std::mutex> l(m); listening = on; pcm.clear(); }

		// Called from the sound thread, which never waits here: what finds the visuals reading comes along the next time. Stereo
		void hear(const int16_t* p, int frames)
		{
			std::unique_lock<std::mutex> l(m, std::try_to_lock);
			if (!l)
			{
				if (waiting.size() > Most) waiting.clear();
				waiting.insert(waiting.end(), p, p + frames * 2);
				return;
			}
			if (!listening) { waiting.clear(); return; }
			pcm.insert(pcm.end(), waiting.begin(), waiting.end());
			waiting.clear();
			pcm.insert(pcm.end(), p, p + frames * 2);
			if (pcm.size() > late + Most * 2) pcm.erase(pcm.begin(), pcm.end() - (late + Most));	// nobody took it: keep the newest
		}

		// Everything that has become due since the last call
		void heard(std::vector<int16_t>& out)
		{
			out.clear();
			std::lock_guard<std::mutex> l(m);
			const size_t late = this->late;
			if (pcm.size() <= late) return;
			out.assign(pcm.begin(), pcm.end() - late);
			pcm.erase(pcm.begin(), pcm.end() - late);
			if (out.size() > Most) out.erase(out.begin(), out.end() - Most);
		}

	private:
		static constexpr size_t Rate = 48000, Most = 4096 * 2;
		std::mutex m;		// taken last and only for a copy
		bool listening = false;
		std::vector<int16_t> waiting;		// only the sound side uses it, one thread at a time (Speaker::mixLock)
		std::atomic<size_t> late{0};	// samples, both channels counted
		std::vector<int16_t> pcm;
	};
}
