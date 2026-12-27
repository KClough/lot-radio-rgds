// Where the sound goes: this device, an AirPlay speaker or Bluetooth. Holds the choice and the pages to change it, and keeps
// the AirPlay speaker of each Wi-Fi network in sound.json: a speaker is only ever tried on the network it was chosen on. Bluetooth is BananaOS's to remember: what is connected there is what this device plays on.
#pragma once
#include "bluetooth.h"
#include "input.h"
#include "layout.h"
#include "receiver.h"
#include <functional>

namespace ba
{
	namespace lay
	{
		constexpr int SoundRowH = 60;
		constexpr Rect soundBack{0, 0, 320, 48}, soundList{0, 60, 640, 380}, blueList{0, 60, 640, 330};
		constexpr Rect quieter{28, 292, 110, 56}, louder{502, 292, 110, 56}, level{158, 316, 324, 8};
		constexpr Rect soundYes{100, 250, 200, 60}, soundNo{340, 250, 200, 60};
	}

	class Sound
	{
	public:
		enum class Page { Shut, Output, Speakers, Blue, BlueOn, BlueSwap };	// the last two are questions
		enum class Out { Device, AirPlay, Blue };

		Sound(IOutputs& o, std::string file, IBluetooth* b = nullptr) : out(o), blue(b), path(std::move(file)) {}
		void start();						// reads the choices. The one for this network counts once its name is known
		bool usable() const { return out.usable() || canBlue(); }

		void open();
		void button(Btn b, int64_t now, bool repeat);
		void touch(Touch t, int x, int y, int64_t now);
		bool tick(int64_t now);				// true when something to draw has changed
		void volumeKey(int step, int64_t now, int level = -1);	// the handheld's own keys: 1 or -1, and the percent it is at now
		void again();						// a new stream was picked: a speaker still being looked for gets another chance
		void slept();						// Wi-Fi was off meanwhile, and may be another one now
		std::function<void()> onMove;		// the stream that is on has moved

		Page page() const { return pg; }
		int cursor() const { return cur; }
		double scrolled() const { return scroll; }
		bool airplay() const { return on; }		// the choice
		bool there() const { return on && !lost; }	// what is played goes to the speaker
		const Receiver& speaker() const { return chosen; }
		std::string name() const { return there() ? chosen.name : onBlue() ? bt.audioName : "This device"; }
		std::vector<Out> outs() const;		// the rows of the first page
		Out outNow() const { return on ? Out::AirPlay : bt.audio.empty() ? Out::Device : Out::Blue; }
		bool onBlue() const { return !there() && !bt.audio.empty(); }	// what is heard comes from a Bluetooth device
		const BtState& bluetooth() const { return bt; }		// its devices are the rows of the list, then comes the search
		const BtDevice& picking() const { return pickedBlue; }	// what BlueSwap asks about
		const std::vector<Receiver>& receivers() const { return found; }
		bool foundNone() const { return late && found.empty(); }
		bool hasVolume() const { return onBlue() ? bt.volume >= 0 : on; }
		int volume() const { return onBlue() ? bt.volume : vol; }	// a Bluetooth device keeps its own
		const std::string& notice() const { return note; }
		const std::string& network() const { return net; }

	private:
		void choose(const Receiver* r);
		void use(const Receiver* r, bool now);	// nullptr is this device. Does not change what is kept
		void keep();						// the choice, for the network this device is on
		void arrived(int64_t now);			// on another network than before
		void giveUp(int64_t now);			// the speaker is gone: this device from now on
		void setVolume(int v);
		void say(const std::string& s, int64_t now, int ms) { note = s; noteUntil = now + ms; dirty = true; }
		void pick(int row, int64_t now);
		void answer(bool yes, int64_t now);	// to one of the questions
		void openBlue();
		void useBlue(const BtDevice& d);
		void tickBlue(int64_t now);
		bool canBlue() const { return blue && blue->usable(); }
		bool asks() const { return pg == Page::BlueOn || pg == Page::BlueSwap; }
		const Rect& area() const { return pg == Page::Blue ? lay::blueList : lay::soundList; }
		int rows() const;
		std::string rowId(int i) const;		// stays the same when the list changes
		void follow();						// scrolls to the cursor
		void scrollTo(double y);
		void load();
		void save() const;

		IOutputs& out;
		IBluetooth* blue;
		BtState bt;
		BtDevice pickedBlue;				// chosen while another one plays: asked first
		bool blueLooks = false, blueLeft = false, steered = false;	// blueLeft: the user has sent the sound back here
		const std::string path;
		Page pg = Page::Shut;
		int cur = 0, vol = 30;
		double scroll = 0;
		bool on = false, lost = false, looking = false, late = false, dirty = false;
		Receiver chosen;
		std::string net, home;				// the network now, "" without one, and the last one there was
		bool picked = false;				// chosen before the network's name was known
		bool begun = false;					// the first network has been seen
		int64_t forgetAt = 0;				// when a speaker that is gone is no longer kept
		std::vector<std::pair<std::string, Receiver>> kept;	// by network, the latest last
		std::vector<Receiver> found;
		std::string note;
		int64_t noteUntil = 0, lookSince = 0, seekUntil = 0;
		bool pressed = false, dragging = false;
		std::string pressedId;				// the row under the finger: another one may move there
		int downX = 0, downY = 0, lastY = 0;
	};
}
