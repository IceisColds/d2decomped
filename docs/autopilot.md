# Native autopilot

Autopilot is experimental and off by default. Use a separate D2D_USER_DIR with disposable characters. The bot spends gold and skill points, sells equipment, can respec, and can restart the game. Its emergency restart cannot guarantee survival. Avoid hardcore characters.

## Offline party

Launch `d2d --offline-party` to start or resume a softcore expansion team in one window. Supply your usual data path and local patch settings. This mode starts autopilot and uses `offline-party/` inside the d2d user directory. It keeps a separate .d2s for each hero and a roster.txt for F8 choices. Your usual `save/` directory is separate. Only run one game per party directory.

Lyra (Sorceress) leads Galen (Paladin), Rurik (Barbarian), Nox (Necromancer) and Kira (Amazon). Rowan (Druid), Vex (Assassin) and Ember (Sorceress) start on the bench. The roster uses fixed names and classes. Start the game again with the same flag and user directory to resume.

Any other softcore expansion character can lead the same seven heroes in a local single-player game. The **Party** button at the top left opens the roster. Every hero starts on the bench; **Join** them in town. The heroes are saved in a `<leader>-party` folder inside `save/`, one party per leader, so they are not in the character list. F8 is a skill key in these games until a hero has joined. A party can't join while couch co-op players are in the game. A joined hero is a follower on the leader's screen, so the leader keeps the life and mana orbs and the bottom bar.

- **F8** or the Party button opens the roster and pauses the game. Click a build to cycle Auto and the two native class plans. Choices guide future points. A build change does not refund spent points.
- **Join** and **Bench** work in town. Benching saves the character. **F8** or **Escape** resumes play.
- **F10** toggles control of Lyra. With autopilot off, lead the party yourself. **F11** pauses bot decisions while autopilot is enabled. Use F8 to freeze the world.
- Only the leader clicks level entrances. Followers skip moves that would click a return warp.
- The leader chooses when the party crosses an outdoor boundary. A follower still on the previous map can walk across without pulling everyone back.
- A follower more than about three steps from the leader who hasn't moved a step in three seconds jumps next to the leader, as a hireling does. This isn't in the original game, which has no offline party. It doesn't happen during a revival, nor while the follower is swinging at a monster.
- While the leader stands still, a follower fights what comes within seven steps of the leader and stays on it, rather than being called back at three steps and going back for it again. A leader with followers shoots from no further than six steps, so they fight beside it.
- Followers pay their own way, which the original game has no need for. A follower poorer than the leader walks onto gold within three steps, and the leader leaves such gold to a follower with less than half its own. In a shop the leader has open, a follower buys potions and then the best upgrade its gold allows. It drinks from the bags when the belt has none of the kind it needs.
- Followers keep their gear mended. The leader stops at the smith when anyone's gear is worn, and a follower beside it has its own repaired, the weapon first; on a trip to town alone it does that too, for half its gold at most. In town the leader's bank lends a follower that's short what potions and repairs cost. A broken spear isn't laid down for a shield.
- Followers take their own quest rewards: each asks a townsman the leader is done with, and reads its own Book of Skill. A hero from level 24 with points in the wrong places (a Paladin's in Holy Fire) has Akara reset them, and the leader takes the party back to the camp for it. Until then it keeps to the leveling plan. With this and the repairs, eight parties playing 40 minutes on from Act 4 (2026-12-22) fell 133 times, not 378, and four reached the Chaos Sanctuary, where none had.
- Nobody can go home from Arreat Summit once the altar is touched. So if anyone in the party has less than half the potions they want on the Ancients' Way, the leader goes to town once first, and a shop stays open while the followers beside the leader still have potions to buy.
- In a party, a hero goes for a monster that raises the dead (a Fallen Shaman, a fetish's, a Greater Mummy) before what stands nearer, if it's in sight within eight steps. Not in the Throne of Destruction: there, going for them cost more heroes. Over six games of Act 1 each (2026-12-22), the monsters raised fell from 4,421 to 1,098 and the act took 81 minutes on average instead of 90.
- Below level 24 a Necromancer curses a pack of three or a unique with Amplify Damage, which doubles what the party's weapons do to it. Over 12 games of Act 1 (2026-12-22), deaths fell from 185 to 103 and a game took 72 minutes, not 79.
- From level 24 a Sorceress opens on a unique or an act's boss with Static Field, a quarter of the life it has left each cast, down to two fifths, or a twelfth for an act's boss (and never under the difficulty's floor). She steps in up to three steps for it, seven for an act's boss, while she has 70% of her own life. In 24 games from the Worldstone Keep (2026-12-22), deaths fell from 130 to 80 and Baal died in 16, not 9.
- Against an act's boss the leader spends the mana it otherwise keeps back, and with the boss under half its life it doesn't leave the game at a quarter of its own while a follower stands to raise it: a new game has the boss whole again, and Diablo's seals shut. Not for a hardcore hero. In the Chaos Sanctuary a Paladin's aura in a fight is Resist Fire. It has three points in it, for the reach: with one, over 48 fights at the first seal, the party won 29 and lost 190 heroes, with three 35 and 95. A Paladin raised from the dead puts its aura on again. In 36 fights with Diablo (2026-12-22), the party won 25, not 4, with 102 deaths instead of 300.
- A fallen follower is raised once no monster is within six cells of whoever raises it, a fallen leader at once. The leader fights on and drinks meanwhile, near the body, and with someone down it no longer keeps mana back. It used to stand still for the ten seconds. At the first seal's Venom Lords (48 fights) wins went from 35 to 39 and deaths from 95 to 61; from the Keep to Baal (24 games), 23 wins both ways and deaths from 30 to 14
- **Frozen Anya.** Malah gives her potion once a game. With full bags it falls, and the leader picks it up off the ground for the cheapest thing it carries; it left it there, and began a new game without it, 48 times in 24 playthroughs. Her Scroll of Resistance falls the same way, and is picked up and read; in eight playthroughs none was. On the way to Anya it makes for the river's marker, where she'll be.
- A follower with no more than one healing or mana potion takes a spare from a hero beside it, who keeps half of what it wants. The leader gives its spares only while the autopilot plays it. In 24 games from the Worldstone Keep (2026-12-22), the leader giving too took deaths from 130 to 107.
- Gold goes to the stash in town, all but what one trip for potions costs (two for the leader, who lends): a death drops the whole purse, and when the whole party dies a new game leaves it behind. The leader stops at the stash when anyone has some to spare. From level 18, a party with no gold for the potions it lacks earns some in an easier area before the story goes on. Over eight parties' first 80 minutes from the start of Act 4 (2026-12-22), deaths fell from 284 to 225, and those with no healing potion left from 125 to 34.
- A follower with less than half the potions it wants goes to town alone when no monster is near, or from the middle of a fight with nothing left to heal with. It leaves through a portal, sells the loot it has no use for, pays for a scroll and the potions with its own gold, and is back beside the leader 15 seconds later, wherever the leader is by then. If the party went home meanwhile, its portal stays open for the way back. It isn't seen shopping: the original game has no offline party, and one screen can't show two places. One goes at a time, not with a hero to revive, nor from Duriel's Lair, Arreat Summit or Baal's chamber. If the party comes to town or the leader falls, it is back at once.
- The heroes never tire: running doesn't use their stamina, so they keep up with a leader who has more of it. Before level 18, runners collect up to three stamina potions each. Nearby followers sell their spare loot to the leader's vendor and buy from it with their own gold. A leader the autopilot plays lends a follower short of both potions and gold what a trip costs, and keeps as much. Over four games from level 1 to Act 3 (2026-12-22), selling, lending and leaving a fight took deaths from 548 to 126. Outside town, a moving runner drinks at 25% stamina or lower unless a stamina potion or shrine is already active.
- The leader sets the route, shops, handles quest items and controls game restarts. If the leader is a ghost and nobody can start a revival for 30 seconds, the autopilot saves and restarts. A revival in progress resets that timer. A leader casts no spell that would leave it under 30% mana at a monster a follower is already on: it waits for the mana, and strikes with its weapon only what reaches it. A caster with three or more monsters within 3 cells that loses a quarter of its life in a second walks 5 cells out to where fewest are, and fights them as they follow. Allies follow, fight, spend points, manage equipment and potions, and raise nearby ghosts. They rotate priority for nearby useful drops. Shared XP, gold and quest credit follow the local co-op rules, including range and quest eligibility.
- This mode is for local play. It requires saving and cannot start with a network join, LAN hosting, classic or hardcore. Use Save and Exit before closing the game.

For an in-memory check with game data, run `ctest --test-dir build -R test_offline_party --output-on-failure`. Run `build/tests/test_offline_party.exe --extended` for up to 12 simulated minutes or the first restart. Run `build/tests/test_offline_party.exe --act1` to follow five heroes on seed 4660 across restarts. It keeps characters in memory and fails if the party does not reach Lut Gholein within four simulated hours. It does not exercise disk saves or rendering. Run `build/tests/test_offline_party.exe --campaign` to go on until the leader starts Nightmare, for up to fifty simulated hours. It ends by listing the areas where the party spent the most time.

## Controls

In a local single-player game, press F10 to toggle the bot or launch with `--autopilot` or `--toggle autopilot=on`. The session sends no bot commands in joined or hosted network games.

| While enabled | Action |
|---|---|
| F9 | Switch between leveling and farming |
| F11 | Pause or resume decisions |
| F12 | Cycle the farm target |

Use **Target +** to pick a destination directly. Selecting one switches the bot to Farming. The list includes Countess, Andariel, Ancient Tunnels, Lower Kurast, Mephisto, Chaos Sanctuary, Eldritch / Shenk, Pindleskin, Baal and Secret Cow Level.

Use **Build +** to choose how the bot spends new skill points. The menu shows the two plans for your class. For example, Paladins can choose Holy Fire / Zeal or Blessed Hammer, and Sorceresses can choose Fire Bolt or Frozen Orb.

- **Auto** starts with the leveling plan and switches to the endgame plan from level 24. The bot can use an available Akara reset.
- **Leveling** and **Endgame** keep the selected skill plan and disable automatic resets. Existing points stay allocated. Skill requirements still apply.

Press F11 before making a choice to keep the bot from spending points while the menu is open. Selecting an option preserves pause. Escape or a click outside closes the list. Choices survive toggles and bot restarts within the session. Pause before interacting with vendors manually. Automatic shopping suppresses the vendor panel.

With devctl, use `autopilot status`, `autopilot on`, `autopilot off`, `autopilot pause`, `autopilot resume`, `autopilot leveling`, `autopilot farming` or `autopilot farm countess`.

## Decisions

Each simulation tick, the brain reads the lead character and world, then issues ordinary game commands. In town it heals, sells, repairs, buys potions and scrolls, hires or revives a mercenary, and buys up to six pieces of better gear from a smith, each worn before the next is weighed. It gambles at most three times a visit, and only with gold above a reserve that grows with the level. Runes go into a stored base when they finish a runeword better than what's worn. EquipFromBag only supports unambiguous slots, and an upgrade must leave room for displaced equipment. Resistances weigh more in each difficulty, and Acts 4 and 5 count them as the next difficulty does. Gear takes at most two fifths of the gold in half an hour, and leaves a reserve for potions. A town trip that mended nothing doubles the wait before the next one.

In leveling mode, errands select quest steps and leveling areas. In early Normal, the bot uses the Cave in the Cold Plains at levels 3 and 4 when available. It targets champion and unique packs in the leveling area and leaves a monster that keeps most of its life for 20 seconds. Readiness thresholds delay act bosses. The route planner considers area connections, warps, portals and activated waypoints, and drops borders that have no open ground to cross on the current map. Someone standing in the way is stepped round. The walker follows a path between interactions. Combat and potion use can interrupt travel. While leveling, low life with enemies near sends it home through a town portal if it has one; lower still, it leaves the game and starts another. An area that drove it out three times is left alone for 20 minutes. Optional errands may be skipped after repeated failures.

The game only counts the Den of Evil as cleared at a kill made once every room has its monsters. Kill the last one before that and the quest can't be finished until the next game, so the bot leaves the last one alive until it has been near every room.

In farming mode, the selected target determines the destination and completion condition. A locked target can send the bot back to progression. After three close calls it spends 15 minutes gearing up, one difficulty down if there is one, then goes back to the farm. If you turn the bot off during that time, your character is in the lower difficulty. A restart rejoins with the current character, including saved corpse data. Changing difficulty rebuilds the map for that difficulty. A stuck restart or emergency exit does not itself count as a completed run.

## Reproduce a run

Set `D2_MPQ_DIR` to your local 1.14d data directory and `D2_PATCH_INSTALLER` to your local patch installer if needed. Configure with `-DD2D_BUILD_TESTS=ON`. From the repository root on Windows with the runtime DLLs on PATH, run

```powershell
cmake --build build --target test_autopilot_play
build/tests/test_autopilot_play.exe 3 12 4660
build/tests/test_autopilot_play.exe 1 12 4660
ctest --test-dir build -R autopilot --output-on-failure
```

The arguments are class (3 Paladin, 1 Sorceress), simulated minutes and seed. Explicit arguments enable diagnostics. The no-argument test checks both classes at seed 4660. Each must reach level 5 within 12 simulated minutes with at most two deaths. Both reached level 5 without dying in the 2026-12-21 run. Other seeds can take longer. The simulator uses an in-memory character and bypasses the app, so it cannot verify panel behavior or HUD input.

## What has been seen to work

Simulated on 2026-12-20. From level 1, three of four campaigns reached act 4 of Normal in 5 to 6.5 hours of game time, then slowed down. The fourth stayed in act 3 with 597 emergency exits. None finished Normal, so Nightmare and Hell were only tried with characters started there. A level 90 Paladin in shop gear made 64 Pindleskin runs in 40 minutes in Hell. Of the other targets, only Lower Kurast gave completed runs (two in 90 minutes), and Eldritch and Baal weren't tried to the end. An undergeared character whose Halls of Pain waypoint is lit takes that longer way to Pindleskin, and made no runs.
