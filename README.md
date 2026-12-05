# Workshop Maps 2.0 (BakkesMod plugin)

Install and play Rocket League workshop maps without the console. Type a map number, hit Install, hit Play.

## Install the plugin (one time)

1. Download `WorkshopMaps2.dll` from the Releases page of this repo.
2. In BakkesMod: File > Open BakkesMod folder. Drop the dll in the `plugins` folder.
3. Start Rocket League **with anti-cheat disabled** (Epic: the "..." next to the game > Run without Easy Anti-Cheat).
4. Press F6 and type: `plugin load workshopmaps2`. You only do this once, after that it loads by itself.

## Use it

- Press F3. The first time the plugin runs it puts its window on F3, as long as F3 isn't doing anything else. If F3 is already taken (the old Workshop Map Loader uses it), go to F2 > Plugins > Workshop Maps 2.0, pick a key and hit "Set key". The same box is in the plugin's own Settings.
- Or press F2 > Plugins > Workshop Maps 2.0 > Open Workshop Maps.
- Easiest way: open the Browse tab, find a map, hit Install.
- Or find a map at https://bakkesplugins.com/maps. The number at the end of the page address is the map number.
- Type the number (or paste the whole link), hit Install, then hit Play next to the map.

Maps go in `<Rocket League>\TAGame\CookedPCConsole\mods` by default. Anything already in there shows up in the list. You can change the folder under Settings.

If the number install can't reach the site, download the zip in your browser and use "Install from a zip in my Downloads folder" in the plugin.

Console shortcuts: `wm_install 298`, `wm_open`.

## Browse maps

The Browse tab lists the maps from bakkesplugins.com right inside the game. Search by map or creator, filter by type, sort by most downloaded or newest, and hit Install. Maps you already have show a Play button instead. Each map shows a small cover picture when it has one, and so do your installed maps on the My Maps tab. Hover a map for the bigger picture and its description. Pictures download once and are kept in `bakkesmod/data/workshopmaps/thumbs`.

The list is a file in this repo (`data/maps.tsv`), so it can be refreshed without a new plugin build. `data/maps.json` is the source and `tools/build_index.py` turns it into the compact file the plugin downloads.

## Reinstalling maps through the plugin

Every map in My Maps has a Reinstall button when the plugin knows where to get it. It downloads a fresh copy from bakkesplugins and moves the old copy to the backup folder.

Maps you added by hand have no map number, so a friend's plugin can't download them when you host. The plugin spots those, matches them to the Browse list by name, and offers to reinstall them all in one go. After that, hosting one sends the map number in your code and friends get the map automatically.

## Free play mode

Turn on "Free play mode" above the map list and maps load as Free Play, with a ball and your normal free play bindings.

It doesn't work on every map. It's best on maps that play like a normal arena. Maps with their own mini games or checkpoints use the reset shot button themselves, and Free Play takes that button over, so turn it off for those.

## Crash helper

If Rocket League crashed last time, the plugin reads the game's own log and tells you in plain words what it crashed in: a specific plugin, BakkesMod, or the game and map. If it was a plugin, one button turns it off. Nothing leaves your PC.

## Favorites

Hit Favorite on a map to pin it to the top of the list. Under your favorites, the maps you played most recently come first.

## Boost for each map

Some maps only work with normal boost. Eversax Olympics is one: the boost pads have to matter. Others are better with unlimited. The game has one boost setting for all of free play (Settings > Training), so you'd have to change it by hand every time you switch maps.

Each map in the list has a small "Boost" button on its second line. Click it to step through "your setting", "normal" and "unlimited". When you hit Play, the plugin keeps the car's boost that way for as long as that map is up, then lets go when you load something else. The game's own setting isn't changed. It only does this when you play by yourself.

## Ball height ring fix

The game draws a ring on the floor under the ball, with a band inside it that shrinks as the ball goes up. On maps where you play on a raised floor the game still measures the ball's height from ground level, so the band always looks like the ball is at the ceiling.

Turn on "Ball height ring fix" above the map list and the plugin tells the game how high the ball really is above the floor under it. The game then draws its own ring correctly, so it sits on the floor and goes under cars the way it does on a normal arena. It does the same job as the True Ball Height Indicator plugin by CinderBlock, so you don't need that one, and the plugin switches the old one's fix off when you turn this on.

It's off until you turn it on, and it's marked experimental, because BakkesMod has no built-in way to do this and the plugin has to reach into the game directly:

- It checks everything it touches first. If anything doesn't look the way it expects (after a game update, say), it does nothing or turns itself off, and the line next to the switch says why.
- If the game crashes on a map while the fix is on, the fix is switched off for that map from then on. "Allow it on every map again" clears that list.
- It runs offline, when you host, and in a LAN game you joined. It never runs in a real online match.

## Updates

When a newer build is out, an "Update now" button shows at the top of the plugin. Hit it, then restart Rocket League. The plugin looks for a new build when the game starts and each time you open the window. To look right now, hit "Check for updates" at the bottom of the window.

## Workshop textures

Most maps need the shared workshop textures or they look black or pink. The plugin checks for them every time it opens. If they're missing, hit "Install textures" and the plugin downloads the pack from bakkesplugins.com and puts the files in place. If that can't reach the site, hit "Download in browser" and grab the zip. For the next 20 minutes the plugin watches your Downloads folder and installs it when it lands. It only does that after you press the button. Either way it only copies the known texture files, and only the ones you're missing. It also spots texture files that ended up in the wrong folder (the cause of "Ambiguous package name" popups) and fixes them in one click.

## Play with friends

Open the Play with Friends tab and pick "I'm hosting" or "I'm joining". Everybody needs the plugin and has to launch Rocket League with anti-cheat off.

### Room codes (the easy way)

Nobody installs anything extra and nobody touches a router.

Hosting: pick the map, hit "Host with a room code", and you get a 5 digit code. Send it to your friends. Turn on "Public room" first if you want the room to show up in everyone's room list. Leaving the map or hitting Close room ends the room.

Joining: once the host is in the map, type their code and hit Join, or hit "Show public rooms" and pick one. If you don't have the map, the plugin installs it and then joins by itself.

A room that isn't public is not listed anywhere, and each person needs the code to get in. The match runs on the host's PC, so it ends for everyone when the host leaves.

How it works: the match still runs on the host's PC. A small relay server passes the game's traffic between the host and their friends, so nobody has to open a port. The relay sees players' IP addresses, the same as any game server would. It doesn't log them and keeps nothing on disk. Its code is in the `relay` folder.

### Radmin, same house, or your own router

Pick "Radmin, same house or router" at the top of the tab for the older ways. Each side gets its own numbered steps.

Hosting:
1. Get everyone on the same network. Easiest way with no router work: everybody installs the free Radmin VPN app, you create a network in it, and your friends join it. The plugin finds your address by itself. (ZeroTier, Tailscale and Hamachi work too.)
2. Pick the map, game mode and player count.
3. Hit Copy code and send it to your friends. Copy invite is the same code plus setup steps for friends who don't have the plugin yet.
4. Hit Host this map. You go first, then your friends join.

Free roam (step 2) turns the clock off, gives everyone unlimited boost and stops goals from pausing play, for running rings and obstacle maps together. It replaces the game mode choice. Under it there's an experimental "Online Free Play rules" switch, which starts the hosted game with the same settings Rocket League's own Online Free Play uses. Step 2 also has a search box for picking the map. Maps that aren't built for matches can still crash when hosted, and the plugin warns you before you start one.

Joining, the easy way: once the host is in the map, hit "Find games on my network" and then Join next to their game. This works when you're on the same router as the host, or in the same Radmin network. No code needed.

Joining with a code:
1. Join the host's network in Radmin VPN.
2. Paste the host's code and hit Join. The plugin installs the map first if you don't have it.

Playing with someone in the same house on the same router? No Radmin needed. The plugin shows your address at home under step 1, and that goes in your code.

Not using Radmin? Under step 1 on the hosting side, open "Use your router instead", hit Find my IP and "Open my router port automatically", or forward UDP port 7777 to the host PC.

### "Password does not match"

If a friend sees this when joining, the connection itself worked. Rocket League protects a hosted game with the password from the host's last private match. The host clears it once: Play, Custom Games, start creating a private or local match with the Password box empty, create it, leave, and host again. Or the host tells friends the old password and they type it on the joining screen.

## Notes

- Installing over a map you already have keeps the old copy until the new one has unpacked properly, then moves the old one to `bakkesmod/data/workshopmaps/duplicates_backup`. One earlier copy of each map is kept there.
- Deleting a map only wipes folders the plugin made. A folder it didn't make is moved to that backup folder, in case other files were in it.
- Two copies of the same map in the maps folder can crash the game. The plugin flags duplicates and has a one click cleanup that moves the extra copies to a backup folder.
- Workshop maps only work with anti-cheat disabled, which means offline/private play. That is how Rocket League is set up, not something this plugin changes.
- Some maps need the workshop textures pack in `CookedPCConsole` or they look blank/pink.

## Support

The plugin is free and always will be. If it made your life easier and you want to throw a couple bucks my way: https://buymeacoffee.com/unicornbaby.txt
