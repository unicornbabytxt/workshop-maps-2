#pragma once

// Talks to the room relay servers (see relay/PROTOCOL.md). Nothing in here knows about Rocket League or
// BakkesMod, so it can be built and tested on its own.

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct RelayServer
{
	std::string name;   // shown to the player, like "US East"
	std::string ip;     // IPv4 address
	int port = 7700;    // the relay's control port
};

// What looking a room code up gives back.
struct RoomTicket
{
	bool ok = false;
	std::string error;      // ready to show the player when ok is false
	std::string address;    // "ip:port" to connect the game to
	std::string mapId;      // bakkesplugins map number, empty if the host's map has none
	std::string mapName;
	std::string hostName;
	long long mapBytes = 0;   // size of the host's map file, 0 if unknown. A different size here means a different version
	int players = 0;
	int maxPlayers = 0;
};

struct PublicRoom
{
	std::string code;
	std::string mapId;
	std::string mapName;
	std::string hostName;
	std::string region;
	RelayServer relay;      // the server this room is on. Joining asks that one, not all of them
	int players = 0;
	int maxPlayers = 0;
};

// Both of these wait on the network for a second or two, so call them off the UI thread.
RoomTicket RoomLookup(const std::vector<RelayServer>& relays, const std::string& code);
std::vector<PublicRoom> RoomList(const std::vector<RelayServer>& relays, bool& reachedAnyRelay);

// The host's side of a room. It asks the nearest relay for a room code, then carries game packets between
// the relay and the game running on this PC until it's stopped.
//
// Each remote player gets a local UDP socket of their own that talks to the game at 127.0.0.1, so the game
// sees every player as a separate connection, the same as if they had connected directly.
class RoomHost
{
public:
	enum State { Idle = 0, Opening = 1, Open = 2, Failed = 3 };

	RoomHost() = default;
	~RoomHost();
	RoomHost(const RoomHost&) = delete;
	RoomHost& operator=(const RoomHost&) = delete;

	// Closes any room already open, then opens a new one in the background.
	void Start(std::vector<RelayServer> relays, bool isPublic, int maxPlayers, const std::string& mapId,
		const std::string& hostName, const std::string& mapName, int gamePort, long long mapBytes = 0);
	void RequestStop();   // returns right away, the room closes within a moment
	void Stop();          // waits until the room is closed

	int GetState() const { return state_; }
	int Players() const { return players_; }   // counting the host
	std::string Code() const;
	std::string Region() const;
	std::string Error() const;

private:
	void Run(std::vector<RelayServer> relays, std::string hostMessage, std::string mapBytes, int gamePort);
	void Fail(const std::string& why);
	void StopLocked();

	std::mutex control_;   // one Start or Stop at a time
	std::thread thread_;
	std::atomic<bool> running_{ false };
	std::atomic<int> state_{ Idle };
	std::atomic<int> players_{ 1 };
	mutable std::mutex mutex_;
	std::string code_, region_, error_;
};
