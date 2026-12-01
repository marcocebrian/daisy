# Playing Command & Conquer 3 over a LAN

Tiberium Wars and Kane's Wrath converted with DAISY play each other over a local network: Macs on the same Wi-Fi or
cable network, in the same room or house. Each Mac needs its own converted copy (a portable folder works) of the
**same game**: Tiberium Wars with Tiberium Wars, Kane's Wrath with Kane's Wrath.

## Once on each Mac

1. **Copy the game folder** (for example `KW` from the drive) to the Mac, anywhere you can write: Desktop, Documents,
   or an external drive. The folder holds the game, its saves and its settings.
2. **Double-click `Set up for this Mac.command`** in that folder, with the game closed. It asks:
   - **Player name**: how you appear in the game and in the LAN lobby. Every player needs a different one.
   - **CD key**: your own key for that game (from Steam, the EA app or the box; 20 letters and digits). A LAN game
     tells players apart by it, as on Windows, so two players with the same key may not see or join each other.
     Use the key that belongs to that player's copy.
   It then sets the best graphics for that Mac by itself (no question): everything at its highest, at the resolution
   that Mac handles best, with anti-aliasing when that is the screen's full size (at half size the upscaling looks
   sharper without it; Options > Display can still turn it on).
3. **Open the game** (`KW.app` or `TW.app`). The first time, macOS asks a few questions; answer **Allow** to each:
   - *open an app from an unidentified developer*: right-click the app > Open, then Open (it is not signed by Apple);
   - *access files on a removable volume* (only when the folder is on an external drive): the game waits for this
     answer and shows nothing until it is given;
   - *find and connect to devices on your local network*: without it the game cannot see other players.

Each Mac also gets its own computer name automatically (`MAC-` and six characters made from the Mac's hardware
identifier, never its real name), so two Macs never look alike to the game.

## Playing

- **Host**: Multiplayer > LAN > Create Game, choose the map and options, wait for the others to appear, Start.
- **Everyone else**: Multiplayer > LAN, the host's game appears in the list within a few seconds, Join.
- Everyone must be in the LAN screen of the same game, at the same time, on the same network.

## When a game does not show up

- **Local Network permission**: System Settings > Privacy & Security > Local Network: the game (KW or TW) must be on.
  If it was refused once, turn it on there and restart the game.
- **Same network**: all Macs on the same Wi-Fi (not a guest network: guest networks and some office or hotel networks
  keep devices from seeing each other). A cable between Macs or a phone's hotspot also works.
- **VPN**: turn it off; it can send the game's announcements elsewhere.
- **Firewall**: System Settings > Network > Firewall. If it is on, allow incoming connections for the game when
  asked, or add the game in Options.
- **Names and keys**: two players with the same name or the same CD key can clash. Run `Set up for this Mac.command`
  again to change either.
- **Same version**: every Mac needs the same game (Kane's Wrath 1.2 or Tiberium Wars 1.9 as converted here).

## What is known to work

The LAN lobby, hosting and the network announcements have been tested on one Mac, and the announcements were seen on
the network. A game between two Macs has not been played yet; please report what happens (both Macs' DAISY versions,
the network, and what each player saw).
