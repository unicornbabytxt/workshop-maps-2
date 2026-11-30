#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
typedef int addrlen_t;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
typedef socklen_t addrlen_t;
#define INVALID_SOCKET (-1)
#define closesocket close
#endif

#include "RoomClient.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <random>

namespace
{
	using Clock = std::chrono::steady_clock;

	const char* kProto = "1";
	const unsigned char kDataByte = 0xD7;   // first byte of a game packet travelling between the relay and the host
	const size_t kPad = 512;                // requests are padded, and the relay never answers with more than it was sent
	const size_t kListPad = 1200;
	const size_t kMaxPlayers = 16;          // remote players carried at once, well above what a room allows
	const int kMaxPacket = 2048;

	// Windows needs its network library switched on for as long as sockets are in use.
	struct Net
	{
#ifdef _WIN32
		bool ok = false;
		Net() { WSADATA wsa; ok = WSAStartup(MAKEWORD(2, 2), &wsa) == 0; }
		~Net() { if (ok) WSACleanup(); }
#else
		bool ok = true;
#endif
	};

	int MsSince(Clock::time_point t)
	{
		return (int)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count();
	}

	bool MakeAddr(const std::string& ip, int port, sockaddr_in& out)
	{
		std::memset(&out, 0, sizeof(out));
		out.sin_family = AF_INET;
		if (port < 1 || port > 65535) return false;
		out.sin_port = htons((unsigned short)port);
		return inet_pton(AF_INET, ip.c_str(), &out.sin_addr) == 1;
	}

	bool SameAddr(const sockaddr_in& a, const sockaddr_in& b)
	{
		return a.sin_port == b.sin_port && a.sin_addr.s_addr == b.sin_addr.s_addr;
	}

	// Names get shown on screen and passed around in '|' separated messages, so keep them plain.
	std::string Plain(const std::string& s, size_t max)
	{
		std::string out;
		for (unsigned char c : s)
			if (c >= 32 && c < 127 && c != '|' && out.size() < max) out += (char)c;
		return out;
	}

	bool Digits(const std::string& s, size_t max)
	{
		return !s.empty() && s.size() <= max && std::all_of(s.begin(), s.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
	}

	std::vector<std::string> Split(const std::string& s, char sep)
	{
		std::vector<std::string> parts;
		std::string piece;
		for (char c : s)
		{
			if (c == sep) { parts.push_back(piece); piece.clear(); }
			else piece += c;
		}
		parts.push_back(piece);
		return parts;
	}

	sock_t OpenUdp(bool loopback)
	{
		sock_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (s == INVALID_SOCKET) return s;
#ifdef _WIN32
		// Without this, Windows reports "connection reset" on a UDP socket whenever the other end isn't listening yet.
		DWORD off = 0, bytes = 0;
		WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof(off), nullptr, 0, &bytes, nullptr, nullptr);
#endif
		sockaddr_in me{};
		me.sin_family = AF_INET;
		me.sin_addr.s_addr = htonl(loopback ? INADDR_LOOPBACK : INADDR_ANY);
		me.sin_port = 0;
		if (bind(s, reinterpret_cast<sockaddr*>(&me), sizeof(me)) != 0)
		{
			closesocket(s);
			return INVALID_SOCKET;
		}
		return s;
	}

	void SendTo(sock_t s, const sockaddr_in& to, const char* data, size_t size)
	{
		sendto(s, data, (int)size, 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
	}

	void SendPadded(sock_t s, const sockaddr_in& to, std::string msg, size_t size)
	{
		if (msg.size() < size) msg.append(size - msg.size(), ' ');
		SendTo(s, to, msg.data(), msg.size());
	}

	bool WaitReadable(sock_t s, int ms)
	{
		fd_set readable;
		FD_ZERO(&readable);
		FD_SET(s, &readable);
		timeval wait{ ms / 1000, (ms % 1000) * 1000 };
		return select((int)s + 1, &readable, nullptr, nullptr, &wait) > 0;
	}

	std::string TrimRight(std::string s)
	{
		while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\n' || s.back() == '\0')) s.pop_back();
		return s;
	}

	struct Answer
	{
		size_t relay = 0;
		std::string text;
	};

	// Sends one question to every relay and collects the answers, quickest first. Stops early once every relay
	// has answered, or as soon as one answer starts with `enough`. `keepGoing` lets a caller give up midway.
	//
	// `accept` lists how a real answer to this question can start. Anything else from a relay is ignored: it's
	// a late answer to an earlier question, and taking it for this one's would report the wrong outcome.
	std::vector<Answer> AskAll(sock_t sock, const std::vector<RelayServer>& relays, const std::string& question, size_t pad,
		int waitMs, bool resend, const std::vector<std::string>& accept, const char* enough, const std::atomic<bool>* keepGoing = nullptr)
	{
		std::vector<sockaddr_in> addrs(relays.size());
		std::vector<bool> valid(relays.size(), false), answered(relays.size(), false);
		size_t waitingOn = 0;
		for (size_t i = 0; i < relays.size(); ++i)
		{
			valid[i] = MakeAddr(relays[i].ip, relays[i].port, addrs[i]);
			if (valid[i]) { SendPadded(sock, addrs[i], question, pad); ++waitingOn; }
		}

		std::vector<Answer> answers;
		const auto start = Clock::now();
		bool resent = !resend;
		while (waitingOn > 0 && MsSince(start) < waitMs && (!keepGoing || keepGoing->load()))
		{
			if (!resent && MsSince(start) > waitMs / 2)
			{
				// One more try for anything that hasn't answered, in case the first packet got lost.
				resent = true;
				for (size_t i = 0; i < relays.size(); ++i)
					if (valid[i] && !answered[i]) SendPadded(sock, addrs[i], question, pad);
			}
			if (!WaitReadable(sock, 100)) continue;
			char buffer[kMaxPacket];
			sockaddr_in from{};
			addrlen_t fromSize = sizeof(from);
			const int got = (int)recvfrom(sock, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&from), &fromSize);
			if (got < 5 || std::memcmp(buffer, "WM2R|", 5) != 0) continue;
			const std::string text = TrimRight(std::string(buffer, buffer + got));
			bool expected = false;
			for (const std::string& start : accept) if (text.rfind(start, 0) == 0) expected = true;
			if (!expected) continue;
			for (size_t i = 0; i < relays.size(); ++i)
			{
				if (!valid[i] || answered[i] || !SameAddr(from, addrs[i])) continue;
				answered[i] = true;
				--waitingOn;
				answers.push_back({ i, text });
				if (enough && answers.back().text.rfind(enough, 0) == 0) return answers;
				break;
			}
		}
		return answers;
	}

	std::string Nonce()
	{
		std::random_device rd;
		return std::to_string(rd() % 900000 + 100000);
	}

	const std::vector<std::string> kJoinAnswers{ "WM2R|GO|", "WM2R|NONE", "WM2R|BUSY", "WM2R|SLOW", "WM2R|OLD" };
	const std::vector<std::string> kListAnswers{ "WM2R|ROOMS|", "WM2R|SLOW", "WM2R|OLD" };
	const std::vector<std::string> kHostAnswers{ "WM2R|ROOM|", "WM2R|TRY|", "WM2R|FULL", "WM2R|SLOW", "WM2R|OLD" };

	const char* kUnreachable = "Couldn't reach the room server. Check your internet and try again.";
	const char* kTooOld = "This version of the plugin is too old for the room server. Update the plugin and try again.";
}

// ---------------------------------------------------------------------------------------------------------
// Joining side
// ---------------------------------------------------------------------------------------------------------

RoomTicket RoomLookup(const std::vector<RelayServer>& relays, const std::string& codeRaw)
{
	RoomTicket ticket;
	std::string code;
	for (unsigned char c : codeRaw) if (c >= '0' && c <= '9') code += (char)c;
	if (code.size() < 4 || code.size() > 8)
	{
		ticket.error = "A room code is 5 numbers, like 48213.";
		return ticket;
	}

	Net net;
	sock_t sock = net.ok ? OpenUdp(false) : INVALID_SOCKET;
	if (sock == INVALID_SOCKET)
	{
		ticket.error = kUnreachable;
		return ticket;
	}
	const std::vector<Answer> answers = AskAll(sock, relays, std::string("WM2R|JOIN|") + kProto + "|" + code, kPad, 2500, true, kJoinAnswers, "WM2R|GO|");
	closesocket(sock);

	bool busy = false, old = false, slow = false;
	for (const Answer& a : answers)
	{
		// WM2R|GO|port|map number|players now|players max|host name|map name|map file size
		const std::vector<std::string> f = Split(a.text, '|');
		if (f.size() >= 2 && f[1] == "BUSY") busy = true;
		if (f.size() >= 2 && f[1] == "OLD") old = true;
		if (f.size() >= 2 && f[1] == "SLOW") slow = true;
		if (f.size() < 6 || f[1] != "GO" || !Digits(f[2], 5)) continue;
		const int port = std::atoi(f[2].c_str());
		if (port < 1 || port > 65535) continue;
		ticket.ok = true;
		ticket.address = relays[a.relay].ip + ":" + std::to_string(port);
		ticket.mapId = Digits(f[3], 9) && f[3] != "0" ? f[3] : "";
		ticket.players = Digits(f[4], 3) ? std::atoi(f[4].c_str()) : 0;
		ticket.maxPlayers = Digits(f[5], 3) ? std::atoi(f[5].c_str()) : 0;
		ticket.hostName = f.size() > 6 ? Plain(f[6], 32) : "";
		ticket.mapName = f.size() > 7 ? Plain(f[7], 48) : "";
		ticket.mapBytes = f.size() > 8 && Digits(f[8], 12) ? std::atoll(f[8].c_str()) : 0;
		return ticket;
	}
	if (answers.empty()) ticket.error = kUnreachable;
	else if (busy) ticket.error = "That room is full.";
	else if (old) ticket.error = kTooOld;
	else if (slow) ticket.error = "Too many tries in a row. Wait a minute, then try again.";
	else ticket.error = "No room with that code. Check the number with the host, and make sure they're already in the map.";
	return ticket;
}

std::vector<PublicRoom> RoomList(const std::vector<RelayServer>& relays, bool& reachedAnyRelay)
{
	std::vector<PublicRoom> rooms;
	reachedAnyRelay = false;
	Net net;
	sock_t sock = net.ok ? OpenUdp(false) : INVALID_SOCKET;
	if (sock == INVALID_SOCKET) return rooms;
	const std::vector<Answer> answers = AskAll(sock, relays, std::string("WM2R|LIST|") + kProto, kListPad, 2000, true, kListAnswers, nullptr);
	closesocket(sock);

	for (const Answer& a : answers)
	{
		const std::vector<std::string> lines = Split(a.text, '\n');
		if (lines.empty() || lines[0].rfind("WM2R|ROOMS|", 0) != 0) continue;
		reachedAnyRelay = true;
		for (size_t i = 1; i < lines.size() && rooms.size() < 60; ++i)
		{
			// code|map number|players now|players max|host name|map name
			const std::vector<std::string> f = Split(lines[i], '|');
			if (f.size() < 6 || !Digits(f[0], 8) || f[0].size() < 4) continue;
			PublicRoom room;
			room.code = f[0];
			room.mapId = Digits(f[1], 9) && f[1] != "0" ? f[1] : "";
			room.players = Digits(f[2], 3) ? std::atoi(f[2].c_str()) : 0;
			room.maxPlayers = Digits(f[3], 3) ? std::atoi(f[3].c_str()) : 0;
			room.hostName = Plain(f[4], 32);
			room.mapName = Plain(f[5], 48);
			room.region = Plain(relays[a.relay].name, 24);
			room.relay = relays[a.relay];
			rooms.push_back(room);
		}
	}
	return rooms;
}

// ---------------------------------------------------------------------------------------------------------
// Hosting side
// ---------------------------------------------------------------------------------------------------------

RoomHost::~RoomHost()
{
	Stop();
}

std::string RoomHost::Code() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return code_;
}

std::string RoomHost::Region() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return region_;
}

std::string RoomHost::Error() const
{
	std::lock_guard<std::mutex> lock(mutex_);
	return error_;
}

void RoomHost::Fail(const std::string& why)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		error_ = why;
		code_.clear();
	}
	state_ = Failed;
}

void RoomHost::RequestStop()
{
	running_ = false;
}

void RoomHost::Stop()
{
	std::lock_guard<std::mutex> control(control_);
	StopLocked();
}

void RoomHost::StopLocked()
{
	running_ = false;
	if (thread_.joinable()) thread_.join();
	if (state_ != Failed) state_ = Idle;
}

void RoomHost::Start(std::vector<RelayServer> relays, bool isPublic, int maxPlayers, const std::string& mapId,
	const std::string& hostName, const std::string& mapName, int gamePort, long long mapBytes)
{
	std::lock_guard<std::mutex> control(control_);
	StopLocked();
	{
		std::lock_guard<std::mutex> lock(mutex_);
		code_.clear();
		region_.clear();
		error_.clear();
	}
	players_ = 1;
	state_ = Opening;
	running_ = true;
	// WM2R|HOST|version|public 0 or 1|players|map number|host name|map name
	const std::string message = std::string("WM2R|HOST|") + kProto + "|" + (isPublic ? "1" : "0") + "|" +
		std::to_string(std::clamp(maxPlayers, 2, 10)) + "|" + (Digits(mapId, 9) ? mapId : "0") + "|" +
		Plain(hostName, 32) + "|" + Plain(mapName, 48);
	const std::string size = mapBytes > 0 ? std::to_string(mapBytes) : std::string("0");
	thread_ = std::thread([this, relays = std::move(relays), message, size, gamePort]() { Run(relays, message, size, gamePort); });
}

void RoomHost::Run(std::vector<RelayServer> relays, std::string hostMessage, std::string mapBytes, int gamePort)
{
	struct Player
	{
		unsigned short id = 0;
		sock_t sock = INVALID_SOCKET;
		Clock::time_point seen;
	};
	std::vector<Player> players;

	Net net;
	sock_t tunnel = net.ok ? OpenUdp(false) : INVALID_SOCKET;
	sockaddr_in game{}, room{};
	MakeAddr("127.0.0.1", gamePort, game);
	std::string token;
	bool haveRoom = false;

	do
	{
		if (tunnel == INVALID_SOCKET) { Fail(kUnreachable); break; }

		// 1. Ping every relay. They get asked for a room in the order they answer, so the nearest one wins.
		const std::string nonce = Nonce();
		const std::vector<Answer> pongs = AskAll(tunnel, relays, "WM2R|PING|" + nonce, 64, 1500, true, { "WM2R|PONG|" + nonce + "|" }, nullptr, &running_);
		if (!running_) break;
		if (pongs.empty()) { Fail(kUnreachable); break; }

		// 2. Ask for a room. The relay first hands back a pass, which proves this PC really is at the address
		// it's asking from, and then gives the room when the pass is sent back. Asking again with the same
		// pass returns the same room, so that second ask is safe to repeat if an answer gets lost.
		std::string problem = kUnreachable;
		for (const Answer& pong : pongs)
		{
			const std::vector<RelayServer> one{ relays[pong.relay] };
			// The message ends with two extra fields: the pass (empty the first time) and the map file's size.
			std::vector<Answer> reply = AskAll(tunnel, one, hostMessage + "||" + mapBytes, kPad, 3000, false, kHostAnswers, nullptr, &running_);
			for (int round = 0; round < 2 && running_ && !reply.empty() && reply[0].text.rfind("WM2R|TRY|", 0) == 0; ++round)
			{
				const std::string pass = reply[0].text.substr(9);
				const bool passOk = !pass.empty() && pass.size() <= 64 &&
					std::all_of(pass.begin(), pass.end(), [](unsigned char c) { return std::isalnum(c) != 0; });
				if (!passOk) { reply.clear(); break; }
				reply = AskAll(tunnel, one, hostMessage + "|" + pass + "|" + mapBytes, kPad, 3000, true, kHostAnswers, nullptr, &running_);
			}
			if (!running_) break;
			if (reply.empty()) continue;
			// WM2R|ROOM|code|port|token
			const std::vector<std::string> f = Split(reply[0].text, '|');
			if (f.size() >= 2 && f[1] == "FULL") { problem = "Every room on the server is taken right now. Try again in a few minutes."; continue; }
			if (f.size() >= 2 && f[1] == "SLOW") { problem = "Too many rooms were opened from your connection. Wait a minute, then try again."; continue; }
			if (f.size() >= 2 && f[1] == "OLD") { problem = kTooOld; continue; }
			if (f.size() < 5 || f[1] != "ROOM" || !Digits(f[2], 8) || f[2].size() < 4 || !Digits(f[3], 5)) continue;
			const bool tokenOk = !f[4].empty() && f[4].size() <= 64 &&
				std::all_of(f[4].begin(), f[4].end(), [](unsigned char c) { return std::isalnum(c) != 0; });
			if (!tokenOk || !MakeAddr(one[0].ip, std::atoi(f[3].c_str()), room)) continue;
			token = f[4];
			haveRoom = true;
			std::lock_guard<std::mutex> lock(mutex_);
			code_ = f[2];
			region_ = Plain(one[0].name, 24);
			break;
		}
		if (!running_) break;
		if (!haveRoom) { Fail(problem); break; }

		// 3. Check in on the room's own port, then carry packets until told to stop.
		const std::string checkIn = "WM2R|BIND|" + token;
		char buffer[kMaxPacket + 3 + 1];   // one spare byte, so a packet that's too long is seen as too long and dropped
		auto lastBind = Clock::now() - std::chrono::seconds(10);
		auto lastOk = Clock::now();
		bool everOk = false;
		while (running_)
		{
			const int bindEvery = everOk ? 2000 : 400;   // knock quickly until the relay answers the first time
			if (MsSince(lastBind) >= bindEvery)
			{
				SendTo(tunnel, room, checkIn.data(), checkIn.size());
				lastBind = Clock::now();
			}
			if (MsSince(lastOk) > (everOk ? 20000 : 6000))
			{
				Fail(everOk ? "Lost the connection to the room server. Open a new room to keep playing with friends." : kUnreachable);
				break;
			}

			fd_set readable;
			FD_ZERO(&readable);
			FD_SET(tunnel, &readable);
			int top = (int)tunnel;
			for (const Player& p : players)
			{
				FD_SET(p.sock, &readable);
				top = (std::max)(top, (int)p.sock);
			}
			timeval wait{ 0, 200 * 1000 };
			if (select(top + 1, &readable, nullptr, nullptr, &wait) <= 0) continue;

			// Game on this PC -> one remote player.
			for (Player& p : players)
			{
				if (!FD_ISSET(p.sock, &readable)) continue;
				sockaddr_in from{};
				addrlen_t fromSize = sizeof(from);
				const int got = (int)recvfrom(p.sock, buffer + 3, kMaxPacket + 1, 0, reinterpret_cast<sockaddr*>(&from), &fromSize);
				if (got <= 0 || got > kMaxPacket || !SameAddr(from, game)) continue;
				buffer[0] = (char)kDataByte;
				buffer[1] = (char)(p.id >> 8);
				buffer[2] = (char)(p.id & 0xFF);
				SendTo(tunnel, room, buffer, (size_t)got + 3);
			}

			if (!FD_ISSET(tunnel, &readable)) continue;
			sockaddr_in from{};
			addrlen_t fromSize = sizeof(from);
			const int got = (int)recvfrom(tunnel, buffer, sizeof(buffer), 0, reinterpret_cast<sockaddr*>(&from), &fromSize);
			if (got < 3 || got > kMaxPacket + 3 || !SameAddr(from, room)) continue;

			// The relay answering a check-in: WM2R|OK|players
			if (got >= 8 && std::memcmp(buffer, "WM2R|OK|", 8) == 0)
			{
				const std::string count = TrimRight(std::string(buffer + 8, buffer + got));
				if (Digits(count, 3)) players_ = std::atoi(count.c_str());
				lastOk = Clock::now();
				if (!everOk)
				{
					everOk = true;
					state_ = Open;
				}
				continue;
			}
			if ((unsigned char)buffer[0] != kDataByte) continue;

			// One remote player -> the game on this PC, through that player's own local socket.
			const unsigned short id = (unsigned short)(((unsigned char)buffer[1] << 8) | (unsigned char)buffer[2]);
			Player* player = nullptr;
			for (Player& p : players) if (p.id == id) player = &p;
			if (!player)
			{
				// Forget players who went quiet. If it's still packed, the one who's been quiet longest goes.
				const auto now = Clock::now();
				for (size_t i = 0; i < players.size();)
				{
					if (now - players[i].seen > std::chrono::seconds(60))
					{
						closesocket(players[i].sock);
						players.erase(players.begin() + i);
					}
					else ++i;
				}
				if (players.size() >= kMaxPlayers)
				{
					size_t oldest = 0;
					for (size_t j = 1; j < players.size(); ++j)
						if (players[j].seen < players[oldest].seen) oldest = j;
					closesocket(players[oldest].sock);
					players.erase(players.begin() + oldest);
				}
				Player fresh;
				fresh.id = id;
				fresh.sock = OpenUdp(true);
				if (fresh.sock == INVALID_SOCKET) continue;
				players.push_back(fresh);
				player = &players.back();
			}
			player->seen = Clock::now();
			SendTo(player->sock, game, buffer + 3, (size_t)got - 3);
		}
	} while (false);

	if (haveRoom && tunnel != INVALID_SOCKET)
	{
		// Tell the relay the room is done so the code stops working right away. Sent twice in case one is lost.
		const std::string goodbye = "WM2R|CLOSE|" + token;
		SendTo(tunnel, room, goodbye.data(), goodbye.size());
		SendTo(tunnel, room, goodbye.data(), goodbye.size());
	}
	for (const Player& p : players) closesocket(p.sock);
	if (tunnel != INVALID_SOCKET) closesocket(tunnel);
	if (state_ != Failed)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		code_.clear();
		state_ = Idle;
	}
	running_ = false;
}
