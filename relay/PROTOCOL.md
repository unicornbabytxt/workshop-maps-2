# Room relay protocol (version 1)

Everything is UDP. Text messages are fields separated by `|` and start with `WM2R`.

## Control port (default 7700)

Requests must be padded with spaces to at least 48 bytes, and a reply is never longer than its request.
The plugin pads to 512 bytes (1200 for LIST). That rule keeps the server from being used to flood anyone.

| Request | Reply |
| --- | --- |
| `WM2R\|PING\|nonce` | `WM2R\|PONG\|nonce\|open rooms\|room capacity\|relay build` |
| `WM2R\|HOST\|1\|public 0/1\|players\|map number\|host name\|map name\|pass\|map file size` | `WM2R\|TRY\|pass`, then `WM2R\|ROOM\|code\|port\|token`, or `FULL`, `SLOW`, `OLD` |
| `WM2R\|JOIN\|1\|code` | `WM2R\|GO\|port\|map number\|players now\|players max\|host name\|map name\|map file size`, or `NONE`, `BUSY`, `SLOW`, `OLD` |
| `WM2R\|LIST\|1` | `WM2R\|ROOMS\|count` then one line per public room: `code\|map number\|players now\|players max\|host name\|map name` |

`OLD` means the plugin is out of date. `SLOW` means that address is asking too often.

Getting a room takes two asks. The first HOST goes out with an empty pass and comes back as `TRY` with a
pass in it. Nothing is set aside for it, so a request from a made-up address costs the server nothing. The
second HOST carries the pass and gets the room. Asking again with the same pass returns the same room, so a
lost answer can just be asked for again. (The first plugin build sent HOST with no pass field. That still
works, but only ten such rooms may be waiting for their host at any moment.)

A successful JOIN is also what lets a player send game packets to the room: each lookup admits one new
player from that address, for three minutes. Nobody gets into a private room by scanning ports, and one
person looking the code up doesn't open the door for everyone behind the same router.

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

Rooms close 45 seconds after the host stops checking in, and 10 seconds after being made if the host never
shows up. Players are forgotten after 30 seconds of silence. Each player can send and receive 64 KB and 400
packets a second. One address can hold 3 rooms and look up 20 codes a minute. The whole server carries at
most 3 MB a second and opens at most 120 rooms a minute. Game packets can be up to 2,048 bytes; longer ones
are dropped, never cut short.

## Privacy

The relay sees the IP addresses of the host and the players, the same as any game server would. It doesn't
write them to its log and keeps nothing on disk.
