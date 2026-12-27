#include "outputs.h"
#include "wifi.h"
#include <unistd.h>

namespace ba
{
	namespace
	{
		class Outputs : public IOutputs
		{
		public:
			Outputs(std::shared_ptr<Speaker> s, std::string program) : speaker(std::move(s)), sender(std::move(program)), able(access(sender.c_str(), X_OK) == 0)
			{
				if (able) browser.reset(new MdnsBrowser);
			}
			bool usable() const override { return able; }
			void look(bool on) override { if (browser) browser->look(on); }
			bool poll(std::vector<Receiver>& r) override { return browser && browser->poll(r); }
			void choose(const Receiver* r, bool now) override
			{
				if (!able) return;
				AirPlayTarget t;
				t.sender = sender;
				if (r && validHost(r->host)) { t.host = r->host; t.txt = r->txt; t.port = r->port; }
				speaker->setAirPlay(t, now);
			}
			bool casting() const override { return speaker->casting(); }
			CastErr trouble() override { return speaker->trouble(); }
			void again() override { speaker->again(); }
			void volume(int percent) override { speaker->setVolume(percent); }
			std::string network() override { return wifi.network(); }
		private:
			std::shared_ptr<Speaker> speaker;
			const std::string sender;
			const bool able;
			std::unique_ptr<MdnsBrowser> browser;
			Wifi wifi;
		};
	}

	std::unique_ptr<IOutputs> makeOutputs(std::shared_ptr<Speaker> s, const std::string& sender) { return std::unique_ptr<IOutputs>(new Outputs(std::move(s), sender)); }
}
