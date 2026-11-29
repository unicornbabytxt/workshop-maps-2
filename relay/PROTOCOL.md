# Room relay protocol (version 1)

Everything is UDP. Text messages are fields separated by `|` and start with `WM2R`.

## Control port (default 7700)

Requests must be padded with spaces to at least 48 bytes, and a reply is never longer than its request.
The plugin pads to 512 bytes (1200 for LIST). That rule keeps the server from being used to flood anyone.

| Request | Reply |
| --- | --- |
| `WM2R\|PING\|nonce` | `WM2R\|PONG\|nonce\|open rooms\|room capacity` |
| `WM2R\|HOST\|1\|public 0/1\|players\|map number\|host name\|map name` | `WM2R\|ROOM\|code\|port\|token`, or `FULL`, `SLOW`, `OLD` |
| `WM2R\|JOIN\|1\|code` | `WM2R\|GO\|port\|map number\|players now\|players max\|host name\|map name`, or `NONE`, `BUSY`, `SLOW`, `OLD` |
| `WM2R\|LIST\|1` | `WM2R\|ROOMS\|count` then one line per public room: `code\|map number\|players now\|players max\|host name\|map name` |

`OLD` means the plugin is out of date. `SLOW` means that address is asking too often.
A successful JOIN is also what lets that address send game packets to the room, so nobody gets into a
private room by scanning ports.

## Room port (one per room)

From the host's plugin, using the token from the ROOM reply:

- `WM2R|BIND|token` every 2 seconds. Reply: `WM2R|OK|players now`. The address this arrives from is where
  the host is, so a router handing out a new port fixes itself on the next one.
- `WM2R|CLOSE|token` closes the room.
- Game packet for one player: byte `0xD7`, two bytes of player number (big endian), then the packet.

To the host's plugin: game packets from players, framed the same way.

From and to players: plain game packets, nothing added. To Rocket League the room's address looks like the host.

## What the host's plugin does

For every player number it sees, it opens a local UDP socket and passes that player's packets to the game
at `127.0.0.1:7777` through it, and passes whatever the game sends back to that socket up to the relay with
the player's number on it. The game sees each remote player as a separate local connection.

## Limits

Rooms close 45 seconds after the host stops checking in. Players are forgotten after 30 seconds of silence.
Each player can send and receive 64 KB a second. One address can hold 3 rooms and look up 20 codes a minute.

## Privacy

The relay sees the IP addresses of the host and the players, the same as any game server would. It doesn't
write them to its log and keeps nothing on disk.
