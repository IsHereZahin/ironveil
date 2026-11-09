# Ironveil Roadmap

Each phase builds on the same codebase. A phase is done only when its exit checks pass on a real build. Do not start a phase before the previous one is done.

**Target platform:** mobile, Android first. iOS comes later and needs a Mac. PC builds stay for development and testing. From Phase 2.5 on, every phase's exit checks are also run on Android: the emulator, and a real phone when one is connected.

## Phase 1: Foundation and Single-Player Playable Prototype

**Goal:** Build the core gameplay architecture, plus one small playable loop against bots.

**Scope:**

- Project setup and module layout
- Input, controller and pawn split
- Movement: walk, sprint, jump, look, aim
- One data-driven hitscan rifle
- Health and damage pipeline
- Inventory foundation and equipment
- Match flow: main menu, pre-match, playing, eliminated, results, restart
- Blockout test range
- Simple bots
- HUD

**Exit checks (play-test on a real build):**

1. Launch the game. The main menu appears.
2. Start a match. The pre-match countdown runs and the player spawns.
3. Move, sprint, jump and look. Aim narrows the field of view and tightens spread.
4. Fire. Ammo counts down, recoil and bloom are visible, and fire rate matches the definition.
5. Reload. Reserve ammo decreases, and you cannot reload with a full magazine or no reserve.
6. Hit a training target. A hit marker appears, a headshot does more damage, and the target falls and resets.
7. Eliminate the bots. The kill feed updates and the alive count drops.
8. Take damage from bots. The health bar drops and a damage flash appears.
9. Die. Your body falls and the "Eliminated by …" message appears, then the Defeat results screen.
10. Win by eliminating every bot. The Victory results screen appears.
11. Restart the match from results and from the menu. The state resets fully.
12. The output log shows no errors or ensures during the full loop.

## Phase 2: Two-Client Multiplayer Prototype

**Goal:** The same game with two humans on a listen server or Play-in-Editor multi-client.

**Scope:**

- **Movement:** Saved-move flags for sprint and aim.
- **Weapon fire:** A server RPC for fire with a timestamp, aim and shot seed. The server validates fire rate, ammo and origin. Cosmetics are multicast unreliably.
- **Reload:** A server RPC for reload.
- **Restart and menu:** Server RPCs for restart and menu requests.
- **Feedback:** Client RPCs for combat feedback.
- **State updates:** OnRep paths for health, equipment and match UI.
- **Late join:** Handling for clients that join after the match has started.

**Exit checks:**

- Both clients see each other move, shoot, take damage and die correctly.
- Damage is only ever applied on the server.
- At 150 ms simulated latency with 2% packet loss, movement, shooting and the match loop still work.

## Phase 2.5: Mobile Bring-Up (Android)

**Goal:** The same game runs as a native Android app with touch controls. It is numbered 2.5 so that existing references to later phases stay correct.

**Scope:**

- Android packaging: a single APK for arm64 phones, plus x86_64 for the emulator.
- Touch controls: a move stick, drag to look, two fire buttons, aim and sprint toggles, jump, reload and menu. They press the same gamepad keys a controller would, so gameplay code does not change.
- A HUD layout that keeps health, ammo and the kill feed clear of the controls.
- Testing on the Android emulator, including joining a match hosted on the PC.

**Exit checks:**

1. The game packages for Android with no errors.
2. It installs and launches on the emulator and shows the main menu. Start match works by touch.
3. The stick moves, drag turns the view, both fire buttons fire, reload and jump work, aim and sprint toggle, and the menu and its buttons work by touch.
4. The HUD is readable, and the controls cover none of it.
5. The Android build joins a match hosted on the PC, and can shoot, take damage and die.
6. No game errors or ensures in the Android or PC logs.
7. Later, on a real phone: frame rate and touch feel. The emulator cannot measure these.

## Phase 3: Dedicated Server

**Goal:** A headless server that clients connect to.

**Scope:**

- A source-built engine.
- An `IronveilServer.Target.cs` server target.
- Server-only code paths, with no cosmetics on the server.
- Command-line map and mode selection.
- Basic server logging and metrics.
- Lag compensation (rewinding hitboxes) for hitscan.

**Exit check:** A packaged server and two packaged clients play a full match on a LAN or VPS.

The work is split in two, because only a source-built engine can package a server:

- **Part A (current engine):** lag compensation, the dedicated-server rules (waiting for players, automatic restart, status logging), the server URL options and the server target file. It is tested by running the game as a real dedicated server from the editor binaries (`-server`), with PC and Android-emulator clients.
- **Part B (source-built engine):** build Unreal from source, package `IronveilServer`, and run the exit check above. It needs a GitHub account linked to the Epic account. With only the Windows dependencies and no debug info, it used about 85 GB on drive C: 71 GB for the engine and 15 GB for the project copy that builds the server. The launcher engine still builds both clients, so the server runs with `-networkversionoverride=55116800` (see [ARCHITECTURE.md](ARCHITECTURE.md#build-a-packaged-server-phase-3-part-b)).

## Phase 4: Small Multiplayer Match

**Goal:** 8–16 players with a real match lifecycle.

**Scope:**

- Lobby and pre-match.
- Team or free-for-all rules.
- Spectating after death.
- A scoreboard.
- Weapon pickups and switching.
- Armour and healing items.
- StateTree bots with a navmesh to fill empty slots.
- An authored map.

**Exit checks** (on the packaged dedicated server, with at least three human clients including the Android emulator, and bots filling to 16):

1. A full match runs in Teams and in free-for-all: lobby, countdown, fight, results, then an automatic restart.
2. The lobby lists the joined players and their teams. Players who join during the lobby are included, and bots fill the empty slots at the start.
3. **Teams:** teammates cannot damage each other, the last team standing wins, and the whole winning team sees Victory. **Free-for-all:** the last player standing wins, and placements run 1 to N with no repeats. A time limit ends a stalled match.
4. **Spectating:** an eliminated player watches a living player (teammates first), can switch between them, and the view moves on when the watched player dies.
5. The scoreboard shows everyone's team, eliminations, status and ping, live, on PC and touch, and at the results.
6. **Weapons:** pick up a second weapon, switch by key and touch, each weapon keeps its magazine, and other players see the switch.
7. **Armour** absorbs damage until it is used up. **Healing** restores health over a short use time, and firing or sprinting interrupts it. Both are decided only on the server.
8. Bots move around the authored map on the navmesh, fight, pick up items and fill empty slots, without getting stuck.
9. No game errors or ensures in the server, PC or Android logs. At 150 ms ping with 2% packet loss, the match still works.

The work is split in three, each tested and committed on its own:

- **Part A (match lifecycle):** team modes (co-op, Teams, free-for-all), bot fill, the lobby, the match time limit, the scoreboard, spectating, and the restart rules. Code only.
- **Part B (items):** two weapon slots and switching, a pistol and an SMG, world pickups, armour and healing.
- **Part C (map and AI):** an authored arena map with a navmesh and StateTree bots, both generated by an editor script, and then the 16-player exit check above. The bots also take cover when hurt or reloading, go to gunfire they hear, and hunt when a match goes quiet.

**Inserted before Part C, after testing on a real phone (presentation pass):**

- **Part 1 (third-person hero):** Epic's animated mannequin and weapon models, the over-the-shoulder camera with shots still fired from the eyes and checked on the server, crouch, and the scope with zoom. The animation assets are generated by the `IronveilContent` editor commandlet.
- **Part 2 (touch controls):** professional mobile controls and HUD layout in the style of PUBG Mobile and CoD Mobile: drag-to-aim fire buttons, sprint lock on the stick, weapon cards, buttons that appear when useful, and a settings panel (look and scope sensitivity, left fire button).
- **Part 3 (realistic hero):** a realistic soldier (Quantum Modular Character Free Sample) instead of the robot-looking mannequin, and motion-matched movement (real starts, stops, pivots and turns) from Epic's Game Animation Sample instead of the walk and jog loops, with the weapon held on top. Both came from Fab and were imported, not committed. Removed in Part 4 after the user found the movement poor: the mannequin and its walk and jog came back, and a new hero will be designed. Teammates are marked on the HUD.
- **Part 4 (combat feel, inspired by Free Fire):** in this order: the body one piece at the waist when looking around; natural movement; the weapon held in both hands; weapons carried on the body (rifle across the back, pistol in the thigh holster) with the hands drawing and putting them away; muzzle flash, recoil, shell ejection and impacts; gun sounds; Free Fire-style shot assistance (shots that would just miss a visible enemy bend slightly toward its torso; the camera never moves); then polish and testing on PC, a dedicated server and Android. Added on request during Part 4: spread grows with running speed, a bot skill setting, our own game icons, putting both weapons away (free hands), bots that press a player gently (one attacker most of the time, two at most, 20% damage), and the touch controls and weapon bar laid out after the user's reference image, with prone, grenade and backpack as greyed-out placeholders. Then, before Phase 5: grenades (hold to aim with the arc, release to throw), backpacks with the bag screen, prone (lie down and crawl, with code-authored clips), the Bengal Delta battle-royale map (2 km, generated in code from the approved spec, with waist-deep rivers), the minimap, compass and full map, and a battle-royale style lobby on a beach stage with map and mode choice. After the user's reference pictures: the Bengal Delta made to look like a real place (rolling hills and valleys, photographed ground, brick and concrete, trees of leaf cards, grass, flowers and reeds round the player, painted roads and rutted tracks, contours on the map), and shooting feedback (each bullet's damage, red for the head and yellow for the body, and a crosshair that turns red on an enemy). Then the map made smaller (1.5 km, the places closer together), more natural trees (branching limbs, clumped leaves, several of each kind), and vaulting over low walls and through windows. Then the map's story (a cyclone's surge and an evacuation, told by a stranded ship, a crashed helicopter, ruins, abandoned traffic, checkpoints and four landmarks), cover across the open ground, a less crowded Old Town and port, two more footbridges, shots that pass through teammates when friendly fire is off, tighter and more consistent shooting, and a tactical, military UI. Then a library of twelve European house designs (the manor once), a much thinner Old Town and village with nothing over three floors, tree joints without gaps, battle-royale knock-downs with revives, loot boxes where players fall, a grenade with a physics arc, a 50-damage blast and a push that throws bodies, a vault icon and animation, and water that ripples round a wading body. Then the lobby rebuilt as a full battle-royale home screen (profile, sections, currencies, events, daily operations, season pass, squad, mode select, "Coming Soon" for what is not built yet), the hero turned by dragging and tapped for emotes, a portrait lens and light on the stage, and Start counting down on its button while the map loads in the background, with a deploy screen instead of a frozen picture. Then a sharper lobby (the hero and the stage in focus, only the background blurred, no white halo, no motion blur on emotes), an inspection panel for spectating (health or knock health, armour, weapon, previous and next with a camera blend; teammates' supplies sent to their team only, enemies showing only what can be seen), a much smaller Old Town (five buildings round the square) and village (eight homes), and fewer copies of the same object anywhere on the map (brick rows, containers, kilns, barracks, bunkers, towers, tents, hulls, power poles, open-ground cover and tea rows thinned and varied). Then the loot ecosystem: five calibres, a shotgun, DMR and sniper rifle, helmets and vests at three levels with durability, four healing items, smoke, flash and incendiary grenades, eleven attachments mounted on the guns that take them, a code-built model for every item lying on the ground, labels with what each item is good for, a tap-to-take list, pickup toasts, auto-loot settings, a bag grouped by category, and loot chosen by the kind of place. Then the whole map reorganised as a real, connected place: a compact cantonment with a use for every building and a fence it no longer shares with the Padma Bridge's road, a fort garden with a domed tomb and a mosque, a denser port and brick fields, a fuller Old Town inside a ring of lanes, a launch ghat, a ship-breaking yard's apron and a football ground where roads had stopped in fields, every road finishing at a junction, a bridge, a gate or a yard, junctions that flare and meet flush, and one marked highway with narrow local roads, town lanes and earth tracks for the rest. Then Free Fire-level firing accuracy (a tight first shot, recoil that settles back, shot assistance that can find the head), and the weapon, ammunition, gear and loot UI redesigned: weapon cards with the calibre, fire mode, fitted attachments and a pip per round; helmet and vest chips with their wear; a bag with each weapon's attachment slots and square gear tiles; loot on the ground shown as itself with a tap-to-take list (no floating names, as in the mobile battle royales); loot crates that rest on the ground; and a compass that fades out at both ends. Then the whole map checked before Phase 5 by walking every staircase, entrance, tower, bridge, walkway, jetty, ghat and bank with real movement (`ironveil.WalkRoutes`) and auditing every resting box, pickup and spawn point (`ironveil.AuditMap`): stairs rebuilt round the player's size with clear landings, railings on every open side and stair houses that let you out on the roof; steps up to every door; no furniture behind doors; the bazaar's, fort's and hulls' stairs made reachable; walkways without steps between spans; roofs of attached houses stopping at the shared wall; upright relief tents; loot never inside furniture, containers or walls; and the port's deep basin closed off. Then the map rebuilt from the user's bug pictures and design notes: a roughly round island in the sea with high mountains down its east coast, a small west island cut off by a deep river with high, varied banks (ledges, gentle ways down, rock bluffs, boulders for cover) and two bridges (a white steel arch and an old timber trestle), no flat ground anywhere, three new places (an abandoned palace on raised concrete ground in the middle with its staff quarters and garage, the Blossom Bay resort on the island's beach with Japanese trees, a quarry in the mountains), real dog-leg stair cores in every building (a half landing and a turn, away from doors and corners, no window at the top), window trims that do not flicker, vaulting from near a window and not only square in front of it, roofs and walls closed, no furniture or tall objects before doors and windows (checked by the generator), about ten walled homes each open on several sides, realistic sheds, still bushes, three tree designs in two sizes, no bananas or tea rows, and the garment factory replaced by a tailoring workshop. Then, after the user's picture of the result, the island made compact (about 1.2 km across): a smaller port, west island, palace compound, mangroves and tea estate, the brick fields' field of drying rows replaced by one kiln's working yard, empty paddies replaced by a relief camp and a farm, and every place pulled close enough that no squad can camp the middle unchallenged. Then stairs wide enough for two players abreast (every stair core, tower and flight 1.8 m, landings as deep, checked by walking two players side by side and passing each other); the trees rebuilt the way production foliage is (species-true trunks, branches and PBR bark, one painted leaf spray per species on cards spread evenly over each crown, tall like Free Fire's, never short); and every road end and junction checked one by one and fixed (surfaces and ground meeting edge to edge, no verge across a side road's mouth, no lips on slopes, every track and road running into the yard, forecourt or door it serves). Then the ground before every door laid the way that house would have it (a landing, a garden path through its wall, or a cobbled or concrete forecourt with a kerb, each design in its own material), meeting a street flush only where one passes close in front, and no road drawn to a door just to reach it. Then the woods thinned for play: copses of a few trees with open ground between them instead of solid forest, mangrove thickets with open mud between, and every tree on the map kept at a distance from the next. Then every balcony given a door from its room and staggered so none is over another, and the whole road network checked end to end by a road check in the generator: profiles faired, shoulders held against river banks, banks as wide as built ones, roads walked on their asphalt and every road a walk route. Then every building planned as a residential architect would plan it: rooms first, with windows given to rooms and stacked in bays (far fewer than before); central-hall, side-hall, great-hall, great-room, corridor, open and cottage plans; day rooms below and bedrooms above; box rooms, en-suites, dressing rooms and suites; a double-height hall with galleries in the manor and the palace; front doors on the line of the hall, with frame, canopy and steps on the opening; and back doors into the kitchen or the hall. Then the asset showcase (every reusable object in rows on flat ground, its roads and ground cover, from the same builders as the map; in the lobby's map list), the eastern mountains lowered to a gentle upland, and no religious architecture anywhere: the mosques, the tomb and the minarets became homes, flats and quarters, the palace's cupolas flat-roofed pavilions. Then one of each: a single house of every design (no copies in other colours, no joined houses), one bus, two cars, one tower (the lighthouse) and one of every prop, only coconut palms, casuarinas and rain trees and half as many trees, four bushes, rooms at least 3 m a side with nothing ahead at the head of a stair, beds only in big rooms and at most two wardrobes as cover, handrails that show from every angle and no windows on the stairs, a two-storey house with its stair outside, a smaller fort of two storeys and a smaller palace, with the spaces left open rather than filled. Then big rooms as the phone battle royales have them: every room 5 m across or more, a home one or two rooms a floor with its stair in the room the front door opens into, no baths or corridors, more cover in the big rooms; and the gaps filled by laying places out again: the palace's compound and the port's apron fitted to what stands on them, and new designs of their own in Old Town's empty blocks (the post office, the bank, the guest house, the pharmacy, the motor workshop, the tea house, the library and the godown), the village's empty yards (the tin, mud, two-storey brick and bamboo houses) and the port (the customs house, the cold store, the dock canteen, a pipe stack and a timber stack), with the palace's stables and the cantonment's headquarters back in a size of its own. Then doors and windows sized for the camera: every door 1.5 by 2.5 m, windows 1.5 m wide, the roof's stair-house door 1.6 m, the stair of a two-room home arriving on its room's open side, space kept before and beside every doorway, one inside finish for each building with its doors framed in the trim, a warm bounce from below instead of the sky's blue indoors, and the walk check's camera test from every stair head to each door.

## Phase 5: Battle-Royale Systems

**Goal:** A playable battle-royale loop.

**Scope:**

- A `ABattleRoyaleGameMode` with drop and deploy, a shrinking zone, the final circle and placement results.
- Loot spawning and death boxes.
- A World Partition map.
- Multiple weapon classes: SMG, shotgun, sniper, pistol, melee and throwables.

## Phase 6: Scaling and Optimisation

**Goal:** 50–100 players per server within the bandwidth and CPU budget.

**Scope:**

- Tuning Iris, relevancy, dormancy and net priority.
- Animation budgeting and significance.
- Server tick profiling.
- Memory and streaming budgets.
- Phone performance budgets: frame rate, memory, heat and battery on target phones.

## Phase 7: Closed Testing

**Goal:** External testers on hosted servers.

**Scope:**

- Server hosting and orchestration.
- Matchmaking and a backend.
- Accounts.
- Crash reporting and telemetry.
- Anti-cheat integration.
- Build pipeline and CI.

## Phase 8: Production

**Goal:** Launch readiness.

**Scope:**

- Live operations.
- Content pipeline.
- Platform certification.
- Scaling the infrastructure.
- Monetisation, if planned at that point.
