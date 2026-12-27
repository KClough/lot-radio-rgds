// The name of the Wi-Fi network this device is on, asked from wpa_supplicant. Never waits for the answer.
#pragma once
#include <cstdint>
#include <string>

namespace ba
{
	class Wifi
	{
	public:
		Wifi();
		~Wifi() { close(); }
		Wifi(const Wifi&) = delete;
		Wifi& operator=(const Wifi&) = delete;
		const std::string& network();		// call it often. "" while there is none, or none is known yet
	private:
		bool open();
		void close();
		const std::string server, own;		// its socket, and the one the answer comes to
		int fd = -1;
		bool asked = false;
		int64_t next = 0;
		std::string name;
	};
}
