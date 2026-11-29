# Room relay

The server behind room codes in Play with friends. A host's plugin connects out to it and gets a 5 digit
code, friends type the code, and the relay passes the game's packets between them. Nobody needs Radmin or
router setup. How it talks is in [PROTOCOL.md](PROTOCOL.md).

It keeps nothing on disk and doesn't log player addresses.

## Putting one on a server

Any small Ubuntu server works. 512 MB of memory is plenty.

1. Create the server (Ubuntu 24.04, the cheapest size, in the region you want).
2. In the box called "user data" or "startup script", paste:

   ```
   #!/bin/bash
   curl -fsSL https://raw.githubusercontent.com/unicornbabytxt/workshop-maps-2/main/relay/deploy/install.sh | bash
   ```

3. Give it a couple of minutes after it boots. That's it.

The server then keeps itself up to date: every hour it checks the `relay` release on GitHub and installs a
newer build once no rooms are open. Remote login is closed off. If a server ever misbehaves, delete it and
make a new one, there's nothing on it to lose.

Ports: UDP 7700 for making and finding rooms, UDP 7701 to 7900 for the rooms themselves.

## Working on it

```
cd relay
go test -race ./...
```

The tests run a fake host, fake friends and a stand-in game server through a real relay on this machine.
