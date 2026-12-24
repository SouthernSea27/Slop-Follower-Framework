# Slop Follower Framework (SFF)

A lightweight multi-follower framework for Skyrim SE/AE/VR. An SKSE plugin does the logic, a tiny ESL-flagged plugin provides the dialogue and power, and the UI runs in SKSE Menu Framework.

## Skyrim VR build

The `vr` CMake preset builds the native plugin for Skyrim VR with CommonLibVR's `ng` branch. From this repository, place vcpkg and CommonLibVR checkouts at `../../.tools/vcpkg` and `../../.tools/CommonLibVR`; initialize CommonLibVR's `openvr` submodule. Install the Visual Studio 2022 C++ workload and CMake, then run:

```powershell
..\..\.tools\vcpkg\bootstrap-vcpkg.bat -disableMetrics
cmake --preset vr
cmake --build build\vr --config Release
```

The packaged VR build requires SKSEVR, VR Address Library, PapyrusUtil VR, SKSE Menu Framework's VR build, and ImGui VR Helper. The plugin and all SFF windows compile for VR; verify input, follower actions, HUD widgets, and menus in a live headset before treating the port as runtime-tested.

## Requirements
- SKSE64 and Address Library for SKSE Plugins
- PapyrusUtil SE/AE, which provides the follow, wait and horse package overrides
- SKSE Menu Framework, which provides all of SFF's windows

`SFF-<version>.zip` is for SE 1.5.97 and AE 1.6.x, and `SFF-<version>-1.7.zip` is for 1.7.x. See CREDITS.md for authors and credits.

## Install
Install `SFF-<version>.zip` with MO2, then enable `SFF.esp`, which is ESL-flagged so it doesn't take a load-order slot. Settings live in `SKSE/Plugins/SFF.ini` inside the mod folder and are edited in-game.

## Features
| Area | What it does |
|---|---|
| Roster | Up to 100 followers (10 by default, set in Settings) |
| Recruiting | Vanilla "Follow me" works as usual, including paid hirelings and Dynamic Mercenary Fees. SFF then takes over the follower and frees the vanilla slot. |
| Activation menu | Press E on a follower for an EFF-style menu: Talk (vanilla dialogue), Wait/Follow, Inventory, Manage, Uniform, Part ways. Sneak + E keeps vanilla behaviour. Styles: menu framework window or SkyUI look (keyboard: Up/Down, E/Enter, Tab/Esc). Can be turned off |
| Commands | SFF adds no dialogue of its own. The vanilla follower lines (wait, follow, trade, part ways) work for SFF followers |
| Combat | Per follower, set separately: Aggression (Unaggressive to Frenzied), Confidence (Cowardly to Foolhardy) and Combat style (Archer, Mage, Warrior, Knight, Barbarian, Dual wielder, Spellsword, Two-hander, Assassin, Thief, Brawler, Conjurer, Staff mage, Warlock - vanilla combat styles). Each can stay on NPC default |
| Movement | Per follower: speed %, and a "stay within" leash that triggers catch-up. Global: follower spacing (GMST), catch-up speed, teleport stragglers |
| Home | Per follower: set their home where you stand (or keep their own). Dismissed followers go there and stay around it. Copy a home to all followers or to the ones you tick |
| Equipment | Open their inventory. "Wear only gear I give them" removes the default outfit. Automatic weapon recharge from their own filled soul gems, never Azura's/Black Star |
| Potions | In combat, followers drink restore health/magicka/stamina potions from their own inventory when below a threshold, and fortify potions that suit their weapons, spells and armour (one at a time, never stacking the same effect). Both toggleable |
| Optional tab | Stat editor on each follower page (attributes, regeneration, resistances, combat values, carry weight, skills); HUD widgets per follower cloned from your HUD's own bars: drag/resize them in "Edit HUD layout" (they snap to screen edges and each other), background opacity, optional auto-hide that brings a widget back when health/magicka/stamina change, optional extra lines (wage, resistances, home), show/hide hotkey (X by default); follower horses (give them one of your horses or buy a plain one, they ride when you ride); and a "Stop combat" button in the call followers menu (strong calm for infighting) |
| Protection | Essential status for all followers (NPC default, essential, protected or mortal), overridable per follower. Set on the follower and their NPC record, undone when they leave. Optional "Essential means essential": essential followers can't be killed by other mods' scripts either (death chance mods). Optional friendly fire protection: your and your followers' weapons and hostile spells don't hurt immune followers (global default, per-follower override) |
| Compatibility | Optional: when another mod steers a follower through its own quest alias packages (Walk With Me, Followers as Companions and similar), SFF removes its follow behaviour from them and pauses catch-up, teleporting and the package watchdog until that mod lets go. Optional flying/paragliding mod support holds off auto-teleporting while you are airborne so followers don't drop from the sky and instead catch up after you land. "Wander when you stand still" can be turned off so idle followers stay put |
| Interiors (experimental) | Optional: only a set number of followers come into interiors with you; the rest wait outside the door and rejoin you when you come back out. "Goes inside first" per follower chooses who comes in |
| Recruit anyone | Optional: recruit any adult NPC who isn't hostile, with a hotkey (crosshair target) or the Recruit lesser power. Children and horses are refused |
| Former followers | Optional: shows dismissed followers beneath your active followers on the Followers tab so you can immediately recruit them back (and summon them to you) or forget them |
| Selling trips | Optional: put loot in the shared sale chest (a normal container window, opened from "Sale chest" on a follower's page or in the activation menu); "Send to sell..." sends a follower with everything in it to a city (Whiterun, Solitude, Windhelm, Riften, Markarth, Falkreath, Morthal, Dawnstar, Winterhold). They travel there (they really are in that city meanwhile), sell at prices set by their Speech skill like a normal sale, and come back with the gold after a trip whose length depends on the distance |
| Cheats | Optional "No training limits": train with followers in any skill and teach them any skill up to 100, as often as you like, spells taught whatever their skill. Only follower training is affected; gold costs unchanged. Optional "Hearthfire supply runs": "Buy supplies..." sends a follower to a city to buy Hearthfire building materials (quarried stone, clay, sawn logs, nails, hinges, iron fittings, locks, glass, straw and the rest). Amounts can be filled in from what a homestead needs (chosen parts and wings, 1-3 homesteads, minus what you carry). You pay up front at merchant prices set by that follower's Speech; they bring the materials back after the trip |
| Party uniform | The uniform chest (a normal container window, from the Uniform window) holds the uniform: whatever you put in is the uniform, and your pieces stay stored there. Chosen followers get exact copies (enchantments and tempering included) for gold |
| Summon | Call Followers lesser power and/or a Conjuration spell (each toggleable), a hotkey, a picker, and per-follower or all buttons |
| Training | You train with followers who are better than you (gold, optional vanilla 5/level limit). You teach them skills (permanent +1, limited per level). You teach them spells you know (optionally requires their skill level) |
| Salary | Optional periodic wage (base + per level, or a custom wage per follower). Scope can be all, hirelings or non-hirelings. They can leave after missed payments |
| Conflicts | The Conflicts tab lists missing requirements, known follower frameworks (EFF, NFF, AFT/iAFT, UFO, FLP, kuertee, NPC Party…), and any plugin that edits the vanilla follower quest, topics, factions or follow packages |

Hotkeys: F7 opens the window by default. Summon all is unbound by default. Both can be rebound in Settings.

## How it works (short)
- Followers get the vanilla `PlayerFollowerPackage` (and a sandbox package while waiting) as PapyrusUtil package overrides. They are also given CurrentFollowerFaction and the teammate flag, so other mods still see them as followers.
- Every second the plugin checks the vanilla `DialogueFollower` Follower alias. If someone was recruited there, they're added to the roster and the alias is cleared, so `PlayerFollowerCount` drops back to 0.
- Dialogue actions are caught with the topic-info event. SFF's dialogue has no Papyrus fragments, so there are no scripts to compile.

## Status
Tested in game on AE 1.6.x. The 1.7.x build compiles from the same code but hasn't been tested in game yet.

Not included: per-follower *exact* follow distance. Vanilla follow packages have a fixed radius. SFF uses the global spacing GMST plus a per-follower catch-up leash.

## Credits

See CREDITS.md.
