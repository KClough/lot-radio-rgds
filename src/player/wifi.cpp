#include "wifi.h"
#include "core/receiver.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace ba
{
	namespace
	{
		constexpr int64_t Every = 1000;
		int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
		std::string serverPath() { const char* e = getenv("LOT_RADIO_WPA"); return e && *e ? e : "/run/wpa_supplicant/wlan0"; }
	}

	Wifi::Wifi() : server(serverPath()), own("/tmp/lot-radio-wifi." + std::to_string(getpid())) {}

	bool Wifi::open()
	{
		sockaddr_un me{}, it{};
		me.sun_family = it.sun_family = AF_UNIX;
		if (server.size() >= sizeof it.sun_path || own.size() >= sizeof me.sun_path) return false;
		memcpy(me.sun_path, own.c_str(), own.size() + 1);
		memcpy(it.sun_path, server.c_str(), server.size() + 1);
		fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
		if (fd < 0) return false;
		unlink(own.c_str());
		return bind(fd, (sockaddr*)&me, sizeof me) == 0 && connect(fd, (sockaddr*)&it, sizeof it) == 0;
	}

	void Wifi::close()
	{
		if (fd < 0) return;
		::close(fd);
		unlink(own.c_str());
		fd = -1;
		asked = false;
	}

	const std::string& Wifi::network()
	{
		if (asked)
		{
			char buf[4096];
			ssize_t n = recv(fd, buf, sizeof buf, 0);
			if (n > 0) { asked = false; name = networkOf(std::string(buf, n)); }
		}
		int64_t now = nowMs();
		if (now < next) return name;
		next = now + Every;
		// No answer for a whole second, or Wi-Fi was turned off: begin anew
		if (asked) { close(); name.clear(); }
		if (fd < 0 && !open()) { close(); name.clear(); return name; }
		asked = send(fd, "STATUS", 6, 0) == 6;
		if (!asked) { close(); name.clear(); }
		return name;
	}
}
