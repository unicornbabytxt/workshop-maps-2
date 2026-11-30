// End to end test for src/RoomClient.cpp. Runs a real host room against a real relay and a stand-in game
// (game.py), with made-up friends sending packets through it. See run.sh.
#include "RoomClient.h"
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

static int fails = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++fails; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } else { printf("ok: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// A friend's game: plain UDP packets to the room address, expects the game's answers back.
static std::string friendSays(int sock, const std::string& address, const std::string& msg)
{
	const size_t colon = address.find(':');
	sockaddr_in to{};
	to.sin_family = AF_INET;
	to.sin_port = htons((unsigned short)atoi(address.substr(colon + 1).c_str()));
	inet_pton(AF_INET, address.substr(0, colon).c_str(), &to.sin_addr);
	sendto(sock, msg.data(), msg.size(), 0, (sockaddr*)&to, sizeof(to));
	timeval tv{ 1, 0 };
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	char buf[4096];
	const int got = (int)recv(sock, buf, sizeof(buf), 0);
	return got > 0 ? std::string(buf, buf + got) : std::string("<nothing>");
}

int main(int argc, char** argv)
{
	if (argc < 3) { printf("usage: test <relay control port> <game port> [oldrelay]\n"); return 2; }
	const int relayPort = atoi(argv[1]), gamePort = atoi(argv[2]);
	const bool oldRelay = argc > 3;   // the first relay build: no passes, and it cut the biggest packets short
	// First relay in the list is dead on purpose: the client has to shrug that off.
	std::vector<RelayServer> relays{ { "Dead", "127.0.0.1", 39999 }, { "Test East", "127.0.0.1", relayPort } };

	RoomHost host;
	host.Start(relays, true, 4, "298", "Andrew|x\x01", "Neon Heights Rings", gamePort, 52428800);
	for (int i = 0; i < 60 && host.GetState() == RoomHost::Opening; ++i) sleepMs(100);
	CHECK(host.GetState() == RoomHost::Open, "host room opened (state %d, error '%s')", host.GetState(), host.Error().c_str());
	const std::string code = host.Code();
	CHECK(code.size() == 5, "room code is 5 digits: %s", code.c_str());
	CHECK(host.Region() == "Test East", "picked the relay that answered: %s", host.Region().c_str());

	RoomTicket bad = RoomLookup(relays, "00000");
	CHECK(!bad.ok && bad.error.rfind("No room with that code", 0) == 0, "wrong code: %s", bad.error.c_str());
	RoomTicket junk = RoomLookup(relays, "ab");
	CHECK(!junk.ok, "junk code refused without asking: %s", junk.error.c_str());

	RoomTicket ticket = RoomLookup(relays, " " + code + "\n");
	CHECK(ticket.ok, "lookup worked: %s %s", ticket.address.c_str(), ticket.error.c_str());
	CHECK(ticket.mapId == "298" && ticket.mapName == "Neon Heights Rings" && ticket.hostName == "Andrewx", "ticket details: map %s '%s' host '%s' %d/%d",
		ticket.mapId.c_str(), ticket.mapName.c_str(), ticket.hostName.c_str(), ticket.players, ticket.maxPlayers);
	if (!oldRelay) CHECK(ticket.mapBytes == 52428800, "host's map file size reached the joiner: %lld", ticket.mapBytes);

	// Three friends, several packets each, through relay -> host tunnel -> game and back.
	// Each friend looks the code up themselves, the way their own plugin would: one lookup lets one player in.
	int socks[3];
	for (int f = 0; f < 3; ++f)
	{
		socks[f] = socket(AF_INET, SOCK_DGRAM, 0);
		if (f > 0)
		{
			if (!oldRelay)
			{
				int stray = socket(AF_INET, SOCK_DGRAM, 0);
				CHECK(friendSays(stray, ticket.address, "let me in") == "<nothing>", "someone who never looked the code up is kept out");
				close(stray);
			}
			CHECK(RoomLookup(relays, code).ok, "friend %d looked the code up", f);
		}
		for (int round = 0; round < 3; ++round)
		{
			const std::string msg = "f" + std::to_string(f) + "r" + std::to_string(round);
			const std::string got = friendSays(socks[f], ticket.address, msg);
			const std::string want = "player" + std::to_string(f + 1) + ":" + msg;
			CHECK(got == want, "friend %d round %d got '%s'", f, round, got.c_str());
		}
	}
	// A big packet survives the trip whole.
	const std::string big(1400, 'x');
	CHECK(friendSays(socks[0], ticket.address, big) == "player1:" + big, "1400 byte packet came back whole");
	if (!oldRelay)
	{
		// The biggest packet allowed is 2048 bytes. The game's answer here is 8 bytes longer than what it was
		// sent, so 2040 in means exactly 2048 back, and 2041 in means an answer that's too long to carry.
		const std::string edge(2040, 'y');
		CHECK(friendSays(socks[0], ticket.address, edge) == "player1:" + edge, "a 2048 byte answer came back whole");
		CHECK(friendSays(socks[0], ticket.address, std::string(2041, 'z')) == "<nothing>", "a 2049 byte answer was dropped, not cut short");
	}

	sleepMs(2500);
	CHECK(host.Players() == 4, "host sees 4 players counting itself: %d", host.Players());

	bool reached = false;
	std::vector<PublicRoom> rooms = RoomList(relays, reached);
	CHECK(reached && rooms.size() == 1 && rooms[0].code == code && rooms[0].players == 4 && rooms[0].maxPlayers == 4 && rooms[0].region == "Test East",
		"public list shows the room (%zu rooms)", rooms.size());

	RoomTicket full = RoomLookup(relays, code);
	CHECK(!full.ok && full.error == "That room is full.", "full room: %s", full.error.c_str());

	host.Stop();
	CHECK(host.GetState() == RoomHost::Idle, "host stopped");
	sleepMs(200);
	RoomTicket gone = RoomLookup(relays, code);
	CHECK(!gone.ok, "code stops working once the room closes: %s", gone.error.c_str());

	// Private room: not in the list. And RequestStop closes it without waiting.
	host.Start(relays, false, 8, "", "Andrew", "Some Map", gamePort);
	for (int i = 0; i < 60 && host.GetState() == RoomHost::Opening; ++i) sleepMs(100);
	rooms = RoomList(relays, reached);
	CHECK(host.GetState() == RoomHost::Open && reached && rooms.empty(), "private room stays off the list");
	RoomTicket priv = RoomLookup(relays, host.Code());
	CHECK(priv.ok && priv.mapId.empty(), "private room joinable by code, no map number");
	host.RequestStop();
	for (int i = 0; i < 20 && host.GetState() != RoomHost::Idle; ++i) sleepMs(100);
	CHECK(host.GetState() == RoomHost::Idle, "RequestStop closed the room");

	// Nothing reachable at all.
	std::vector<RelayServer> dead{ { "Dead", "127.0.0.1", 39999 }, { "Bad", "not-an-ip", 7700 } };
	host.Start(dead, false, 4, "1", "A", "B", gamePort);
	for (int i = 0; i < 80 && host.GetState() == RoomHost::Opening; ++i) sleepMs(100);
	CHECK(host.GetState() == RoomHost::Failed && !host.Error().empty(), "dead relay: %s", host.Error().c_str());
	RoomTicket nobody = RoomLookup(dead, "12345");
	CHECK(!nobody.ok && nobody.error.rfind("Couldn't reach", 0) == 0, "lookup with dead relay: %s", nobody.error.c_str());
	host.Stop();

	printf(fails ? "\n%d FAILED\n" : "\nALL PASSED\n", fails);
	return fails ? 1 : 0;
}
