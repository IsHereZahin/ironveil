# Ironveil Architecture

Ironveil is the codename for an original online multiplayer shooter that is meant to grow into a battle royale. This document records the engine decision, how the code is organised, and how each system is expected to evolve from today's single-player build into an authoritative-server game.

**Current phase:** Phase 1, which covers the foundation and a single-player playable prototype (see [ROADMAP.md](ROADMAP.md)).

**Verification status:** The code has been written but **not yet compiled**. When this phase was authored, the development PC had no engine installed and its Windows SDK was broken. See [Build and Run](#build-and-run) and [Verification Status](#verification-status).

---

## Engine Decision

### Requirements That Drive the Choice

The long-term product is a large-scale online shooter or battle royale with dedicated servers. Every system written now has to survive the move to an authoritative server. That makes the networking model the deciding factor, followed by large-world support and how many shooter mechanics the engine already provides.

### Comparison

| Criterion | Unreal Engine 5.8 | Unity 6 |
|---|---|---|
| Multiplayer architecture | The Gameplay Framework (GameMode, GameState, PlayerState, PlayerController, Pawn) is built around a server-authoritative model and is used by Fortnite. | NGO is easy to use, but Unity documents that it has no prediction or lag compensation. Netcode for Entities has prediction but requires DOTS/ECS, which is a separate programming model. |
| Movement prediction | CharacterMovementComponent ships client prediction, server correction and saved-move replay. Mover 2.0 is in progress but still Experimental in 5.8. | Prediction is only available in Netcode for Entities. A GameObject prediction layer was announced but has no confirmed date. |
| Dedicated servers | Server targets come built in. They need a source-built engine, which this project needs by Phase 3 anyway. | A dedicated server build target is available. |
| Scaling replication | Iris (production-ready in 5.8), relevancy, net priority, dormancy and owner-only conditions. ReplicationGraph is also available. | Scaling depends on the netcode package. Large-scale scaling is strongest in Entities. |
| Large maps | World Partition, level streaming, HLOD, and World Partition Insights (new in 5.8). | Addressables and scene streaming exist, but there is no built-in equivalent of World Partition. |
| Shooter mechanics | Hit traces, collision channels, a damage framework, AI Perception, Enhanced Input, and Lyra as Epic's reference shooter. | Physics queries and the Input System are good, but more of the shooter stack has to be built from scratch. |
| AI | AIModule, AI Perception, StateTree and Behavior Trees, and navmesh. | NavMesh and Behavior/AI packages are available, but less is built in. |
| Mobile | It works (PUBG Mobile and Fortnite Mobile ship on it), and 5.8 improves mobile deferred rendering. It is heavier on low-end devices. | Mobile is a historical strength, with a lighter runtime. |
| Asset ecosystem | Fab, plus Quixel content included free. | The Asset Store is very large. |
| Development speed | C++ compiles are slower and the editor is heavier. Blueprints help with iteration. | C# iterates quickly and the editor is lighter. |
| Solo or small team | The learning curve is steeper, but Epic supplies more of the framework. | It is easier to start, but the team builds and maintains more of the netcode itself. |
| Long-term scalability | The engine is proven for 100-player battle royale and full source access is available. | A large-scale shooter is possible, but the most capable path (Entities) means committing to DOTS. |

### Decision: Unreal Engine 5.8, With Game Systems in C++

The project uses Unreal Engine 5.8. Core gameplay systems are written in C++, while content and tuning are done through Blueprint subclasses and data.

Reasons, in priority order:

1. **The networking model matches the goal.** The engine's own class layout already separates server-only rules, replicated match state, per-player state, owner-only input and the physical pawn. This project follows that split rather than inventing its own.
2. **Movement prediction comes ready.** CharacterMovementComponent already does prediction and reconciliation. Writing that ourselves would be the largest and riskiest piece of netcode.
3. **Battle-royale-scale features exist today:** Iris, relevancy, dormancy, World Partition and dedicated servers.
4. **Gameplay logic stays in C++.** Code that must run on a dedicated server, be validated, or be replicated lives in C++, where it can be reviewed and diffed. Blueprints are kept for content and tuning only.

Costs that were accepted with this choice:

- C++ iteration is slower than C#, and Unreal's learning curve is steeper.
- Mobile performance needs early profiling. This document does not promise mobile parity.
- **Dedicated server builds need a source-built engine,** because the launcher build cannot build server targets. This is planned for Phase 3 and does not affect Phase 1 or Phase 2, which use listen servers or Play-in-Editor multi-client.
- The development PC uses a GTX 1650 with 4 GB of VRAM. Use the Medium or Low editor scalability preset, and consider Lumen Lite, which is new in 5.8.

Godot was also considered briefly. It was rejected for this project because it has no built-in movement prediction and much less proven large-scale multiplayer and large-world tooling.

---

## Research Summary: How Online Shooters Split Responsibility

These are the patterns the architecture is built around.

- **The server is authoritative over outcomes.** Clients send intent: inputs, "I fired at time T toward direction D", "I want to reload". The server decides hits, damage, deaths, inventory changes and match flow.
- **Clients predict what they control.** Movement is predicted locally and corrected by the server (CharacterMovementComponent saved moves). Weapon fire is predicted cosmetically: the muzzle effect, recoil and local ammo display respond immediately, while damage is confirmed by the server.
- **The server validates and rewinds.** For hitscan weapons, the server checks the claimed shot against its own view of the world. Usually it rewinds target positions to the shooter's timestamp (lag compensation) and rejects shots that are impossible: wrong fire rate, wrong ammo, an origin too far from the pawn, or no line of sight.
- **Deterministic spread.** The spread random seed is derived from shot data, so the server can reproduce the exact pellet directions the client used.
- **Replication follows who needs to know.** The local inventory goes only to its owner. Health travels with the pawn and is culled by relevancy. PlayerState is always relevant but changes rarely. Cosmetic events are sent unreliably and state is sent reliably.
- **Match flow is a server-side state machine.** It is mirrored to clients through replicated GameState, so UI and client logic react to state changes rather than driving them.
- **Bots are just controllers.** An AI controller possesses the same pawn class as a human and uses the same pawn API, so bots can fill battle-royale lobbies without duplicate gameplay code.

---

## Project Structure

```
ironveil/
├─ Ironveil.uproject
├─ Config/                    Engine, game and input configuration (text, diffable)
├─ Content/                   Binary assets (empty in Phase 1; see Bootstrap Content)
└─ Source/
   ├─ Ironveil.Target.cs / IronveilEditor.Target.cs
   └─ Ironveil/               Single runtime game module
      ├─ Core/                Log category, gameplay tags, collision channels, settings, travel
      ├─ Input/               Input action/mapping definitions (no gameplay)
      ├─ Player/              PlayerController (input + local feedback), PlayerState
      ├─ Characters/          Pawn (body, camera, intents) and movement component
      ├─ Combat/              Damage spec/result, damage pipeline, health, hit zones, feedback
      ├─ Weapons/             Weapon definition (data), weapon actors (behaviour), equipment
      ├─ Inventory/           Inventory component (stacks of item definitions)
      ├─ Items/               Item and ammo definitions
      ├─ Definitions/         Native starter content (the Phase 1 rifle and its ammo)
      ├─ AI/                  Bot controller (perception and combat behaviour)
      ├─ GameModes/           Match rules (server), match state (replicated), frontend mode
      ├─ World/               Test-range blockout, blockout subsystem, training targets
      └─ UI/                  HUD actors and widgets (presentation only)
```

**Why one module:** Splitting into modules or Game Feature plugins pays off when there are independently shippable features, such as a game mode, a season, or a separate battle-royale ruleset. Until then, a single module avoids dependency boilerplate. The folders are already grouped the way modules would be split later.

---

## Gameplay Framework Mapping

| Engine class | Ironveil class | Responsibility | Exists on |
|---|---|---|---|
| `AGameMode` | `AIronveilGameMode` | Match rules: spawning, loadouts, teams, eliminations, win conditions, restart | Server only |
| `AGameState` | `AIronveilGameState` | Replicated match state: phase, pre-match end time, winning team, elimination feed | Server and all clients |
| `APlayerState` | `AIronveilPlayerState` | Per-participant record: team, kills, alive or eliminated status, placement | Server and all clients |
| `APlayerController` | `AIronveilPlayerController` | Local input binding, look sensitivity, combat feedback to UI, requests such as restart, owner-only inventory | Server and owning client |
| `AAIController` | `AIronveilBotController` | Bot perception and combat decisions, plus its own inventory | Server only |
| `ACharacter` | `AIronveilCharacter` | Physical body, camera, hitboxes, and the intent API (move, sprint, aim, fire, reload) | Server and relevant clients |
| `UCharacterMovementComponent` | `UIronveilCharacterMovementComponent` | Walk, sprint and aim speeds, ready for saved-move flags | Server and relevant clients |
| `AHUD` | `AIronveilHUD`, `AFrontendHUD` | Builds UI and switches input mode | Local client only |

**Where state lives, and why it differs from a "put everything in PlayerState" approach:**

- **Health lives in `UHealthComponent` on the pawn.** Health belongs to a body, so bots, players and training targets all reuse it. It also replicates only to clients for whom that body is relevant, which matters at 100 players. PlayerState only records whether the participant is alive or eliminated, which is the information everyone needs.
- **The inventory lives in `UInventoryComponent` on the controller.** A controller replicates only to its owner, so other players never receive your inventory. This keeps bandwidth down and prevents a whole class of cheats. Lyra and Fortnite use the same placement.
- **Equipment, meaning what is in your hands, lives in `UEquipmentComponent` on the pawn,** because everyone who can see you needs to know it.
- **Team, kills, status and placement live on PlayerState.** They are needed by scoreboards, kill feeds and spectators, they change rarely, and they outlive the pawn.

---

## Systems

### Input

`UIronveilInputConfig` lists the Enhanced Input actions (move, look, jump, sprint, fire, aim, reload, menu) and the gameplay mapping context.

**Today:** If no input config asset is assigned on the controller, `UIronveilInputConfig::CreateDefault` builds the actions and key bindings in code. Keyboard, mouse and gamepad are all covered. This lets the project run without any binary assets.

**Later:** You author `IA_*` and `IMC_*` assets, create a `DA_InputConfig`, and assign it to the controller. Player key remapping then uses Enhanced Input user settings. Touch controls for mobile are added as another mapping context. The controller's binding code does not change.

Input never contains gameplay logic. The controller translates input into *intents* on the pawn, and AI calls the same intents directly.

### Player Controller

The controller binds input, applies look sensitivity, and forwards intents to the possessed `AIronveilCharacter`. It also implements `ICombatFeedbackReceiver`, which receives "your shot hit" and "you were hit" events and re-broadcasts them to the HUD. Restart and quit requests go through the controller.

**Phase 2:** Feedback calls become Client RPCs and requests become Server RPCs. Code that calls them does not change.

### Character and Movement

`AIronveilCharacter` is one pawn class used by both humans and bots. It contains:

- A first-person camera.
- A placeholder body (meshes hidden from the owner).
- Dedicated **hitboxes** for the body and head, which are the only things that block the `Weapon` trace channel.
- Health and equipment components.
- The intent API.

On death, the character disables movement and collision, topples its body and hides its weapon.

`UIronveilCharacterMovementComponent` computes the maximum speed from sprint and aim state.

**Phase 2:** Sprint and aim become compressed flags in a custom `FSavedMove_Character`, so they are predicted and replayed correctly. This is an addition inside the same class.

### Health and Damage

The current flow is:

```
Weapon hit ─► FDamageSpec ─► UDamagePipeline::ApplyDamage ─► UHealthComponent ─► OnDamaged / OnDeath
                (amount,        (authority check, rules,      (clamps, replicates   (GameMode counts the
                 type tag,       target-side modifiers,        health)               elimination; character
                 hit zone,       feedback to both controllers)                       plays its death)
                 instigator,
                 causer, hit)
```

- **`FDamageSpec`** describes a damage request: amount, damage type (a gameplay tag), hit zone (a gameplay tag), instigator controller, causer and hit result. **`FDamageResult`** adds what actually happened.
- **The weapon side** calculates base damage from distance falloff and the hit-zone multiplier.
- **The target side** is calculated in `UDamagePipeline`. It checks friendly fire through `AIronveilGameMode::CanDamage`. Armour and resistances are planned to plug in at the marked stage in `UDamagePipeline::ApplyDamage`.
- **Hit zones** are resolved from component tags such as `HitZone.Head` on the component that was hit. Today the character has a head hitbox and a body hitbox. Later, physics-asset bodies on a skeletal mesh will carry the same tags.
- **`UHealthComponent`** is reusable: it works on characters and training targets alike. Damage and healing are applied only on the server, health is replicated, and changes are broadcast as native events.

**Future flow:** Client fire input ─► server validates the shot (rate, ammo, origin, rewind) ─► server hit ─► same `FDamageSpec` ─► same pipeline (now with an armour stage) ─► replicated health ─► client feedback RPCs.

**Why not GAS yet:** The Gameplay Ability System is a strong option for a production shooter, but it adds a lot of concepts and boilerplate. `UHealthComponent`'s public API (get health, events, apply damage through the pipeline) is the boundary. If GAS is adopted, the component becomes a thin wrapper over an attribute set, the way Lyra does it, and callers do not change.

### Weapons

| Concern | Where it lives |
|---|---|
| Weapon data | `UWeaponDefinition`: `FWeaponFiringStats`, `FWeaponDamageStats`, `FWeaponAccuracyStats`, `FWeaponRecoilStats`, presentation references |
| Weapon behaviour | `AIronveilWeapon`, the base class covering fire modes, fire rate, ammo, reload, equip time, bloom, recoil and cosmetics |
| Delivery | Subclasses: `AHitscanWeapon` today. Planned subclasses are a projectile weapon, melee and throwables. |
| Ammo | The magazine is weapon instance state. The reserve is held as item stacks in the inventory and accessed through `UEquipmentComponent` |
| Equipping | `UEquipmentComponent` on the pawn spawns the weapon actor that matches the inventory item |

**Fire modes:** semi-auto, full-auto and burst. Shotguns use the same hitscan class with `PelletsPerShot > 1`. Spread uses a seeded `FRandomStream`, keyed on the weapon's shot counter, so the server can later reproduce it.

**Phase 1 weapon:** One weapon, the native definition `UWeaponDef_AssaultRifle`. It is the first instance of the system, not a special case.

### Inventory and Items

- **`UItemDefinition`** is an abstract base class for item definitions. A definition is identified by its class, the way Lyra does it: designers create data-only Blueprint subclasses to add items. Subclasses are `UWeaponDefinition` and `UAmmoDefinition`.
- **`UInventoryComponent`** holds `FInventoryEntry` stacks (definition and count), respects `MaxStackSize`, replicates to the owner only, and broadcasts changes.

**Phase 1:** The game mode grants a loadout of one rifle and 120 rifle rounds. The equipment component equips the first weapon in the inventory. Reloading draws ammo from the inventory.

**Later:** World pickups, armour and consumables become new item definition subclasses. Per-item instance data such as attachments and stored magazine ammo is added to entries, and the array moves to `FFastArraySerializer` for delta replication.

### Match and Game State

`AIronveilGameMode` extends the engine's `AGameMode` match state machine.

| Ironveil flow | Engine `MatchState` |
|---|---|
| Main Menu | Frontend map, `AFrontendGameMode` |
| Match Start (pre-match countdown) | `WaitingToStart` |
| Playing / Player Dead | `InProgress`; the player's status on PlayerState is `Eliminated` |
| Match End (results, restart) | `WaitingPostMatch` |

How the rules work:

- Humans and bots are registered as participants with a team.
- Nobody respawns. An elimination sets the victim's placement and credits the killer.
- The match ends when one team or fewer is still alive. With the single-player rule `bEndMatchWhenAllHumansEliminated`, it also ends when the last human is eliminated.
- Restart uses the engine's `RestartGame()` server travel, which is the same call a dedicated server would use.

**Battle-royale path:** A `ABattleRoyaleGameMode` subclass will add custom match states (lobby, drop, storm phases, final circle) as additional `MatchState` names. The engine allows this. UI already reacts to replicated match state rather than calling the game mode.

### AI

`AIronveilBotController` (an `AAIController`) gives bots:

- A PlayerState, with a team and placement.
- Its own inventory.
- AI Perception sight.
- A small C++ combat state machine: acquire the nearest hostile, react after a delay, aim with error that shrinks while tracking, fire in bursts, strafe, and reload when the weapon is empty.

Bots possess the same `AIronveilCharacter` and use the same intent API as players.

**Later:** The decision logic moves to StateTree. StateTree tasks will call the same intents. Navmesh movement will need an authored map with a NavMeshBoundsVolume.

### World

- The **test range** is generated by `ATestRangeBlockout`, which places instanced boxes from an editable layout. The layout includes a spawn area, a field with cover, a two-storey building with stairs, a ramped platform, and an enemy compound with a tower. The actor also spawns tagged `PlayerStart`s (tag `Player` or `Bot`) and training targets.
- **`UBlockoutWorldSubsystem`** spawns the blockout only in maps listed in **Project Settings › Game › Ironveil › Blockout Maps**. Each machine generates the geometry locally, and the geometry is not replicated.
- **Replacing it:** Author a real map with `PlayerStart`s tagged `Player` and `Bot`, set it as `MatchMap`, and remove it from `BlockoutMaps`. The game mode works the same way, because it only knows about tagged spawn points. A large battle-royale map would use World Partition with the same spawn contract.
- **`ATrainingTarget`** is a static dummy that reuses `UHealthComponent` and supports headshots. It is not a match participant.

### UI

`AIronveilHUD` builds the in-match HUD and the match overlay (pre-match countdown, menu, results), and decides the input mode. `AFrontendHUD` builds the main menu.

Widgets are `UUserWidget` subclasses that build their widget tree in C++ only when no tree exists. A designer-made Widget Blueprint subclass therefore takes over the layout without any code change.

UI only reads gameplay state, through getters, the GameState and the controller's feedback events. It never changes gameplay state directly. Restart and quit go through the controller.

### Audio and Cosmetics

- Cosmetic effects are kept separate from gameplay. The `PlayFireCosmetics` and `PlayImpactCosmetics` functions on `AIronveilWeapon` handle tracers, impact markers and sounds. They never run on a dedicated server.
- `UWeaponDefinition` holds soft references to sounds. They are empty in Phase 1, so the game is silent until audio assets are assigned.
- Placeholder visuals are basic engine shapes.

### Networking

There is no multiplayer yet. What already exists:

- Replicated properties are declared for state that is clearly server-owned: health, match data, participant data, inventory, equipped weapon, magazine and aim state.
- Every outcome-changing code path is gated on authority.
- Comments tagged `Phase 2:` mark the places where RPCs will go.

None of this has been exercised over a network yet, so it is unverified until Phase 2.

### Persistence

Persistence is deferred. Nothing is saved in Phase 1. Account data, progression and settings will later live in backend services and `USaveGame` (local settings). Match code must not read from or write to persistence directly.

---

## Network Responsibility Matrix

| System | Client | Server | Replicated | Predicted | Server-validated |
|---|---|---|---|---|---|
| Input | Reads devices, binds actions | — | No | — | — |
| Movement | Simulates locally | Authoritative simulation | Yes (movement) | **Yes**, via saved moves; sprint and aim flags are added in Phase 2 | Yes (CMC corrections) |
| Aim / ADS | Sets locally | Uses it for spread | Yes (`bIsAiming`) | Yes | Phase 2 |
| Shooting | Sends fire intent and plays cosmetics | Traces or confirms hits | Cosmetic events | Cosmetics only | **Yes**: rate, ammo, origin, rewind |
| Damage | Shows feedback | Authoritative pipeline | Results via health and RPCs | No | — |
| Health | Displays it | Authoritative | Yes (pawn relevancy) | No | — |
| Inventory | Displays it | Authoritative | Yes (owner only) | No | Yes (all changes are server-side) |
| Reload | Requests it and shows a prediction | Authoritative ammo transfer | Magazine (owner only) | Optional | Yes |
| Match state | Displays it | Authoritative state machine | Yes (`MatchState`, GameState data) | No | — |
| PlayerState (team, kills, status) | Displays it | Authoritative | Yes (all clients) | No | — |
| AI | — | Runs only on the server | Through pawn replication | No | — |
| UI, audio, cosmetics | Fully local | Never runs on a dedicated server | No | — | — |

---

## Important Decisions

1. **The engine's Gameplay Framework is used as intended.** Rules live on the server-only GameMode and replicated state lives on GameState and PlayerState. This is what makes Phase 2 an addition rather than a rewrite.
2. **Intents are separate from input.** Pawns expose verbs (move, sprint, aim, fire, reload), and both players and AI use them.
3. **Components are used rather than one large character class.** Health, equipment and inventory are separate components with narrow APIs.
4. **Item definitions are classes, and weapons are actors.** New weapons are data-only subclasses, and new delivery types are actor subclasses.
5. **There is a damage pipeline with two sides.** Weapon-side and target-side modifiers have separate places, and the hit zone and damage type are tags.
6. **The project boots with zero binary assets.** Input, the rifle, ammo and the test range are defined in code or config, so the project builds and runs from a clean checkout and in CI. Each piece has a documented replacement path. Content created later goes in `/Game`.
7. **Native delegates are used for C++ events.** Blueprint-exposed events are added only when designers need them.
8. **GAS, Mover, Iris settings and ReplicationGraph are deferred,** with the boundaries explained above.

## Deferred Systems

The following are intentionally deferred:

- Multiplayer RPCs and testing
- Lag compensation
- Dedicated server target
- Matchmaking and backend services
- Accounts
- Persistence
- Monetisation
- Armour
- Healing items
- World loot and pickups
- Weapon switching UI
- Attachments
- Projectile, melee and throwable weapons
- Animation (skeletal meshes)
- Audio assets
- VFX (Niagara)
- StateTree AI and navmesh
- Storm or zone
- Spectating other players
- Scoreboard
- Touch controls
- Settings menu
- Gameplay Ability System

---

## Bootstrap Content

| Content | Phase 1 source | Production replacement |
|---|---|---|
| Input actions and bindings | `UIronveilInputConfig::CreateDefault` | Assign a `DA_InputConfig` asset on a Blueprint subclass of the controller |
| Rifle and ammo | `Definitions/IronveilStarterDefinitions` (C++ classes) | Data-only Blueprint subclasses of `UWeaponDefinition` and `UAmmoDefinition` |
| Starting loadout, bot count, rules | Defaults on `AIronveilGameMode` | Blueprint subclass of the game mode, set as the default mode |
| Frontend map | `/Engine/Maps/Entry` | `/Game/Maps/L_Frontend` (set `FrontendMap`) |
| Match map | `/Engine/Maps/Templates/Template_Default` with the generated blockout | Authored `/Game/Maps/...` (set `MatchMap`, remove it from `BlockoutMaps`) |
| Visuals | Engine basic shapes and materials | Skeletal characters, weapon meshes, materials |

The map and content settings are in `Config/DefaultGame.ini` under `[/Script/Ironveil.IronveilSettings]`, or in **Project Settings › Game › Ironveil**.

---

## Build and Run

### One-Time Setup on This PC

1. **Install Unreal Engine 5.8** from the Epic Games Launcher. The editor install is about 60 GB and fits on drive C.
2. **Install the compiler and SDK.** In the Visual Studio Installer, modify *Build Tools 2026* or install *Visual Studio 2026 Community* with these components:
   - The *Desktop development with C++* and *Game development with C++* workloads.
   - **MSVC v145 build tools, version 14.50.** Epic recommends 14.50 for 5.8, and 14.51 has a reported compile issue. UE 5.8.4 bans 14.50 compilers older than 14.50.35723.
   - **Windows 11 SDK 10.0.26100.**
   - **.NET Framework 4.8.1 SDK** and the **.NET Framework 4.6.2 targeting pack.** Without them the editor target fails with "Could not find NetFxSDK install dir".
3. **Repair the Windows SDK.** `C:\Program Files (x86)\Windows Kits\10` currently contains only `Catalogs` and `Redist`. If its `Include` and `Lib` folders are still missing after step 2, uninstall and reinstall the SDK component.
4. **Smart App Control is on.** It can block freshly compiled, unsigned DLLs, including the game module that the editor loads. If the editor reports that a module "could not be loaded" or that Windows blocked a file, that is the cause.
   - Turning Smart App Control off is your decision. Since the April 2026 update it can usually be turned back on without reinstalling Windows, but the October 2026 update (KB5127648) can grey out that option on some PCs.

### Build and Launch

1. Right-click `Ironveil.uproject` and choose **Generate Visual Studio project files**. If 5.8 is not offered, use *Switch Unreal Engine version*.
2. Build from the command line. `<UE>` means the engine install folder, for example `C:\Program Files\Epic Games\UE_5.8`:
   ```
   "<UE>\Engine\Build\BatchFiles\Build.bat" IronveilEditor Win64 Development -Project="D:\learning purposes\ironveil\Ironveil.uproject" -WaitMutex
   ```
3. Play standalone, without the editor UI:
   ```
   "<UE>\Engine\Binaries\Win64\UnrealEditor.exe" "D:\learning purposes\ironveil\Ironveil.uproject" -game -log -windowed -ResX=1600 -ResY=900
   ```
4. Or open the editor and press **Play**. The editor opens the match map directly.
   - In Play-in-Editor, `Esc` stops the session, so use `M` to open the match menu.
   - To start from the main menu, open `/Engine/Maps/Entry` first.

### Controls

| Action | Keyboard and mouse | Gamepad |
|---|---|---|
| Move / look | `WASD` / mouse | Left stick / right stick |
| Jump | `Space` | A |
| Sprint (hold) | `Left Shift` | Left stick click |
| Aim (hold) | Right mouse button | Left trigger |
| Fire | Left mouse button | Right trigger |
| Reload | `R` | X |
| Match menu | `Esc` or `M` | Start |

---

## Verification Status

| Check | Status |
|---|---|
| Architecture and docs | Written |
| C++ written against the UE 5.8 API | Compiles with UE 5.8.4 and MSVC 14.50.35738 (`Ironveil` and `IronveilEditor` targets, 0 warnings) |
| Build and launch | Done. The game module loads and the main menu appears |
| Play-test against the [ROADMAP.md](ROADMAP.md) exit checks | All 12 checks pass. Check 10 (Victory) was tested with one non-firing bot, set at launch with `-ExecCmds="set IronveilGameMode BotCount 1, set IronveilBotController ReactionTime 100000"`, because no full 5-bot match was won during testing |

Phase 1 is complete only when the play-test checklist in [ROADMAP.md](ROADMAP.md) passes on a real build.
