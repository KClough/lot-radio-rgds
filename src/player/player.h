// What the app needs from the player: transport control plus the picture to draw.
#pragma once
#include "core/errors.h"
#include "speaker.h"
#include <memory>
#include <string>

namespace ba
{
	struct Picture
	{
		const uint8_t* plane[3] = {};	// YUV 4:2:0
		int pitch[3] = {};
		int w = 0, h = 0;
		double aspect = 16.0 / 9;		// display aspect
		bool fullRange = false;
	};

	struct PlayerEvent
	{
		enum Type { Started, Error } type = Started;
		uint64_t req = 0;
		Err err = Err::None;
	};

	class Player
	{
	public:
		virtual ~Player() {}
		// Returns at once and silences what was playing. With keepPicture the old picture stays up until the new one arrives (seeking)
		virtual void open(uint64_t req, const std::string& url, bool live, double startAt, bool keepPicture) = 0;
		virtual void close() = 0;
		virtual void pause(bool on) = 0;
		// Without video only the sound is fetched and decoded, and there is no picture. Can be changed at any time: the sound goes
		// on without a gap, and the video comes back a few seconds later at the same place
		virtual void setVideo(bool on) = 0;
		virtual bool soundOnly() const = 0;		// it plays, and there is no video (yet)
		virtual double position() const = 0;	// seconds from the start of the recording
		virtual double duration() const = 0;	// 0 when live or not known yet
		virtual bool poll(PlayerEvent& e) = 0;
		// Picks the picture that is due. True when it is a new one. waitMs: time until the next one
		virtual bool pump(int64_t nowMs, int& waitMs) = 0;
		virtual const Picture* picture() const = 0;	// valid until the next pump, open or close
		virtual int64_t lastOutput() const = 0;		// when the last picture was shown, in SDL-independent milliseconds
		virtual int64_t clockMs() const = 0;		// the clock lastOutput uses
		virtual bool waiting() const = 0;			// playing, but the AirPlay speaker has not reached the sound yet. The picture stands still
		virtual int gaps() const { return 0; }		// how often the sound ran dry since the start
		virtual std::string soundReport() { return ""; }	// for the log: since the last call
	};

	std::unique_ptr<Player> makePlayer(const std::string& caFile, int maxHeight, std::shared_ptr<Speaker> speaker);
	std::string findCaFile();
}
