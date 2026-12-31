ThugBot - player bots for a Battlefield Hardline server (BF-Portable)
=====================================================================
V0.6.1 - Early Release

This archive contains the complete ThugBot mod. No earlier download is required.
For a fresh install, extract the entire folder and run Setup-Thugbot.bat.
For upgrades, stop the servers, extract V0.6.1 into a new folder and run setup.
Older launchers skip data files already present in the mod folder. Setup adds
missing files and refreshes unchanged V0.6 defaults. It keeps custom routes,
learning and settings. Door definitions are maintained by the mod.
Allow at least 7 GB free for extraction and installation. Aim learning remains
optional. Enable it in the launcher to use the supplied aim profiles.
Data-SHA256.txt lists each data file, its SHA-256 and its V0.6 hash if present.

Open TRAINING CENTRE in the launcher to run your own sessions. See Training.txt
for controls. Training/README.md explains the included sessions and profiles.
Only the confirmed Museum Conquest Large profile is seeded on a matching
baseline. Existing custom profiles are preserved.

ThugBot fills a Battlefield Hardline dedicated server with bots that play like players: they capture and
defend flags, fight with cover, crouch, vault, open doors, knife glass, throw grenades, use grenade
launchers and gadgets, camp upper-floor windows, and learn routes from you and from each other.
The bots run on the server only. Nothing is installed in the game client.


WHAT YOU NEED
-------------
- Windows, with BF-Portable installed (any folder) and its Hardline server working
  (Battlefield_BFH_Server\!StartServer.bat starts a normal server).
- Battlefield Hardline set up for BF-Portable on the PC you play on.
- Nothing else. Visual Studio is only needed to change the source code.


INSTALL (once)
--------------
1. Unzip this folder anywhere, e.g. Documents\ThugbotHardline.
2. Close the Hardline server if it is running.
3. Double-click Setup-Thugbot.bat. It looks on your drives for:
     - the BF-Portable backend (PortableBF.exe)
     - the Hardline server (bfh_server_Final.exe)
     - the Hardline Blaze emulator (BlazeServerH.exe)
     - the BF Launcher (optional) and the Hardline game (bfh.exe, optional)
   Anything it can't find is marked x: use Browse to point at it. Type your in-game name if you want the
   route hotkeys, then press "Save and install". The folders are saved in Thugbot-Paths.ini (every
   Thugbot script reads them from there - edit it or run Setup again if you move things).
   Installing backs up the server's original xinput9_1_0.dll (to Battlefield_BFH_Server\Thugbot_backup),
   puts the mod next to it, and copies Thugbot.ini and the learned map data (Data\) into the server
   folder. Files the server already has are kept. "Uninstall" in the same window puts the original back.


PLAY
----
START HERE: double-click Thugbot-Launcher.bat. It starts everything, runs up to four servers and has the
maps, modes and bot counts in one window. Updates and help: https://github.com/sumemailadress-eng/Battlefield-Hardline-Bots

A server holds 64 players and the bots count: leave a slot for every person who will join (62 bots for two
people). On a full server the next person to join just loads forever.

The older control window is still there: double-click Thugbot-Control.bat. It lets you:
  - Start MySQL / the web server / everything the server needs (Services box)
  - Start, stop or restart the server with a number of bots per team (30 per team = 60 bots max)
  - Pick a map and mode and play it now, or edit the map rotation
  - Turn "Bots use vehicles" on or off (off by default)
  - Find LAN games: lists every BF-Portable game on your network
  - Open the "learned map" page (what the bots know about the current map)

Start-Thugbot.bat on its own opens the launcher. From a command prompt, with arguments, it starts BF-Portable, the
Hardline Blaze emulator and the server directly. Other bot counts and your in-game name for the hotkeys:
    Start-Thugbot.bat -Bots 24

The first time, Start-Thugbot makes Battlefield_BFH_Server\!StartServer-Bots.bat from your own
!StartServer.bat (same name, ports and admin password) with the bots added.

Join the server from the game as usual. The launcher lists only the modes available
on each map. The first scan can take several minutes on a large map. Bots can use
existing routes while the grid builds. See the mode notes below.


SETTINGS (Battlefield_BFH_Server\Thugbot.ini)
---------------------------------------------
  Difficulty   easy / normal / hard / veteran / elite   (aim, reaction, how far they see)
  Aggression   0 cautious, 1 normal, 2 aggressive
  DefendShare  part of each team that defends owned flags (0 - 0.8)
  Vehicles     0 = bots stay on foot (default), 1 = they drive and ride vehicles (experimental, not officially supported yet)
  HeliFly      1 = with Vehicles=1 bots fly helicopters (default, experimental), 0 = pilots get out
  Combat, Peek leave at 1
Changes apply when the server starts, or at once by writing "ini" into Battlefield_BFH_Server\Thugbot_cmd.txt.


TEACHING THE BOTS ROUTES (while you play)
-----------------------------------------
Every route you walk, every vault, every door you go through is learned automatically.
You can also mark routes yourself, with hotkeys (Start-Thugbot starts them; or run Thugbot-Keys.bat):
  F5  start recording (a point every 3 m)     F6  stop and save the route
  F7  add one point where you stand           F8  undo the last point
  F9  clear the points                        F10 elevator / ladder end (bottom, then top)
  F11 bots in your vehicle get out
or with chat commands: !wp  !rec  !stop  !save  !vsave  !undo  !clear  !delete  !routes  !lift  !out
(!vsave saves the points as a vehicle route: experimental, see PATCHNOTES.txt)
The hotkeys act for the player name given with -Player (Start-Thugbot / Thugbot-Keys).


FILES IN THIS FOLDER
--------------------
  out\                    the mod: xinput9_1_0.dll (loader) + ThugbotCore.dll (the bots)
  PATCHNOTES.txt          what changed in each version
  Thugbot.ini             default settings
  Data\Thugbot_nav        walkable-ground maps per level (rebuilt automatically when missing)
  Data\Thugbot_learned    doors, glass, vaults, elevators, stuck spots, player routes per level
  Data\Thugbot_routes     saved routes spawn -> flag and flag -> flag per level
  Setup-Thugbot.bat       find the folders, install / uninstall (see above)
  Thugbot-Paths.ini       the folders and your in-game name (made by Setup)
  Install-Thugbot.ps1     install without the window;  Uninstall-Thugbot.ps1 puts the original DLL back
  Start-Thugbot.bat       start everything with bots
  Thugbot-Control.bat     the control window
  Thugbot-Keys.bat        route hotkeys (F5 - F11)
  Thugbot-Chat.ps1        the chat-command bridge (started by Start-Thugbot)
  Open-Thugbot-Map.bat    the learned-map page
  Open-Thugbot-3DMap.bat  View, draw and edit routes in the 3D map (Node.js required).
  Source\                 full source code, build.bat (Visual Studio 2019 Build Tools, x64), tools

The 3D editor opens in Surface textures mode. Use Floor range to isolate a parking deck, or orbit
under an overpass to see its underside and the road below. Turn Live view on to see current bots,
vehicles and flags. Select a bot in the list to follow it and show its active path.
On installations with multiple running Hardline servers, choose the game port in Live view.

The optional Map image mode uses the map plan from your own Hardline installation. With Python
and Pillow installed, run the extractor from the Thugbot folder and reload the 3D map.

  py tools\Map3D\fb_minimap.py "C:\Games\Battlefield Hardline" tools\Map3D\textures mp_downtown

Replace the game path with the folder containing bfh.exe. You can pass multiple map IDs after
the output directory. Surface textures and floor clipping are available without extracting game files.

COMMO ROSE
----------
Use Need Ammo or Need Medic on foot to call an equipped teammate. Need Repair calls an equipped
bot to a damaged, stopped ground vehicle. Bots also deploy supplies near teammates and objectives
when they carry the matching gadget. In-game chat aliases are !ammo, !medic and !repair.

Bots also respond to Get In, Get Out, Follow Me, Need Backup and Need a Ride. In Turf War, aim
directly at a flag and use Attack to direct the bots in your squad.

In the server folder the mod writes Thugbot_25200.log (what the bots do) and reads commands
from Thugbot_cmd.txt (one per write), for example:
  bots        every bot's state into the log         routes      saved / learned route counts
  camp        window campers                         vehicles 1  bots use vehicles (0 = off)
  perf        how much server time the bots use      unblock     forget temporary blocked paths
  routes rebuild   re-make the current map's saved routes
  navrebuild       re-scan the current map


UNINSTALL
---------
Stop the server, right-click Uninstall-Thugbot.ps1 > Run with PowerShell. The original DLL is put back.
The learned data folders (Thugbot_nav, Thugbot_learned, Thugbot_routes) stay; delete them if you like.


TROUBLESHOOTING
---------------
- "A Hardline server is already running": close it (or use Stop in the control window) and start again.
- No bots: check Thugbot_25200.log in the server folder. "core loaded" means the mod is running.
- MySQL won't start: run BF-Portable's Repair-MySQL-Privileges.bat, then Start MySQL again.
- Bots stuck somewhere on a new map: give it a round; they learn the spot, and routes you walk
  there are used first. "routes rebuild" re-makes the saved routes of the current map.
- Server feels slow with 60 bots: use fewer bots per team.

GAME MODES AND NAVIGATION
-------------------------

Conquest Large and Small use capture points. Team Deathmatch uses combat patrols.
Capture the Flag bots recover dropped flags, escort carriers and defend home bases.
Rescue filters out inactive markers and splits rescuers between hostages and escorts.
Crosshair uses active exits and assigns escorts when it can locate the VIP.
Squad Heist follows the active drill, vault and loot markers in sequence.
Bounty Hunter bots check recent takedown locations for bounties and denials.
Hotwire needs vehicles enabled. Bots seek marked cars and try to keep them moving.
Driving and flying are experimental. Bots do not drive boats.

Blood Money teams use live vault and pile markers to collect, deposit, raid and
escort. Bank Job keeps its custom approach routes. Bots reserve nearby support
positions to leave room for teammates using prompts. Bottlenecks can still form.

On first play, the server builds a navigation grid for each map and mode in
Thugbot_nav. Let the first build finish during play. The log shows when the grid
is saved and when it loads on later rounds. A mismatched grid or one missing
part of the known play area triggers a rebuild. Existing learned routes stay in place.

Heist uses the live objectives on each map. Police guard the breach,
interrupt break-ins and defend exits. Criminals split up for packages and extraction.
Up to two nearby teammates escort each carrier and stay with them during the run.
On Bank Job, the team covers the west sidewalk and uses the three garage ramps when
the rooftop helicopter is active. Bots can hold the interaction at the rear wall
and check each vault opening independently. The Block uses the linked controls
for its rolling shutters. Downtown runners prefer a street exit when available.

Bots infer who has a package. If a handoff fails, the team can retry the search.
Crowded doorways, dropped bags and map-specific obstacles can still interrupt runs.

The server catalog contains 240 map and mode combinations across 27 maps.
Generated grids are local to the server. This download includes the builder.
Mode support varies. A working grid alone does not guarantee a round win, and
some special objectives depend on live marker updates or inferred pickups.
