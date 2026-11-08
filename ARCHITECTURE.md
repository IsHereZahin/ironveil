# Ironveil Architecture

Ironveil is the codename for an original online multiplayer shooter that is meant to grow into a battle royale. This document records the engine decision, how the code is organised, and how each system is expected to evolve from today's single-player build into an authoritative-server game.

**Current phase:** Phase 2.5, mobile bring-up on Android. The target platform is mobile, Android first. Phase 1 (foundation and single-player prototype) and Phase 2 (two-client multiplayer on a listen server) are complete. See [ROADMAP.md](ROADMAP.md).

**Verification status:** Both phases compile and were tested on real builds. See [Verification Status](#verification-status) for exactly what was tested and how.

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
- Mobile is the target platform, and phones are far slower than the development PC. Every phase from 2.5 on is checked on Android: the emulator for correctness, and real phones for performance.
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
├─ Content/
│  ├─ UI/Fonts/               UI fonts (loose TTF files)
│  ├─ Characters/Mannequins/  Epic's sample mannequins: meshes, materials, rifle/pistol/death animations
│  ├─ Characters/Animations/  Generated by the IronveilContent commandlet: crouch clips, movement blend spaces, montages
│  │                          and the body anim blueprint
│  ├─ AI/ST_Bot               Generated by the IronveilBotBrain commandlet: the bots' StateTree
│  ├─ Maps/L_Arena            Generated by the IronveilArena commandlet: the match map, with its navmesh
│  ├─ Maps/L_BengalDelta      Generated by the IronveilMap commandlet: the battle-royale island (about 1.2 km across), with its navmesh
│  ├─ Maps/L_Lobby            Generated by the IronveilMap commandlet: the main menu's beach stage (the startup map)
│  ├─ Maps/BengalDelta/       Its generated art (textures, materials, meshes), terrain tiles, road surfaces and map picture
│  └─ Weapons/Rifle, Pistol/  Epic's sample weapon models
├─ Tools/                     Content tools (BuildGameIconFont.py draws the game icon font)
└─ Source/
   ├─ Ironveil.Target.cs / IronveilEditor.Target.cs / IronveilServer.Target.cs
   ├─ IronveilEditor/         Editor-only module: the content commandlets (IronveilContent, IronveilBotBrain, IronveilArena, IronveilMap)
   └─ Ironveil/               Single runtime game module
      ├─ Core/                Log category, gameplay tags, collision channels, settings, travel
      ├─ Input/               Input action/mapping definitions (no gameplay)
      ├─ Player/              PlayerController (input + local feedback), PlayerState, camera manager (spectating)
      ├─ Characters/          Pawn (body, cameras, intents), movement component, locomotion driver, anim instance
      ├─ Combat/              Damage spec/result, damage pipeline, health, hit zones, feedback
      ├─ Weapons/             Weapon definition (data), weapon actors (behaviour), equipment
      ├─ Inventory/           Inventory component (stacks of item definitions)
      ├─ Items/               Item and ammo definitions
      ├─ Definitions/         Native starter content (the Phase 1 rifle and its ammo)
      ├─ AI/                  Bot controller (perception, aim, movement, activities) and its StateTree nodes
      ├─ GameModes/           Match rules (server), match state (replicated), frontend mode
      ├─ World/               Blockout geometry (the arena's boxes), test-range blockout and subsystem, training targets
      └─ UI/                  HUD actors and widgets (presentation only)
```

**Why one module:** Splitting into modules or Game Feature plugins pays off when there are independently shippable features, such as a game mode, a season, or a separate battle-royale ruleset. Until then, a single module avoids dependency boilerplate. The folders are already grouped the way modules would be split later.

---

## Gameplay Framework Mapping

| Engine class | Ironveil class | Responsibility | Exists on |
|---|---|---|---|
| `AGameMode` | `AIronveilGameMode` | Match rules: team mode, spawning, bot fill, loadouts, eliminations, win conditions, time limit, spectating, restart | Server only |
| `AGameState` | `AIronveilGameState` | Replicated match state: phase, team mode, lobby, pre-match, match-end and next-match times, planned bots, winning team, elimination feed | Server and all clients |
| `APlayerState` | `AIronveilPlayerState` | Per-participant record: team, kills, alive or eliminated status, placement | Server and all clients |
| `APlayerController` | `AIronveilPlayerController` | Local input binding, look sensitivity, combat feedback to UI, requests such as restart, owner-only inventory | Server and owning client |
| `AAIController` | `AIronveilBotController` | Bot perception, activities (run by the ST_Bot StateTree), aim and movement, plus its own inventory | Server only |
| `ACharacter` | `AIronveilCharacter` | The animated mannequin, the third-person and scope cameras, hitboxes, and the intent API (move, sprint, crouch, aim, fire, reload) | Server and relevant clients |
| `UCharacterMovementComponent` | `UIronveilCharacterMovementComponent` | Walk, sprint, aim, crouch and prone speeds, with sprint, aim and prone carried in saved moves (crouch is the engine's own flag) | Server and relevant clients |
| `UAnimInstance` | `UIronveilAnimInstance` | Native parent of the body anim blueprint: turns replicated state, the weapon in hand and the hand's reach into the graph's inputs | Clients (a dedicated server never animates) |
| `APlayerCameraManager` | `AIronveilPlayerCameraManager` | The player's own view (the character's camera), and the follow view while spectating | Server and owning client |
| `AHUD` | `AIronveilHUD`, `AFrontendHUD` | Builds UI and switches input mode | Local client only |

**Where state lives, and why it differs from a "put everything in PlayerState" approach:**

- **Health lives in `UHealthComponent` on the pawn.** Health belongs to a body, so bots, players and training targets all reuse it. It also replicates only to clients for whom that body is relevant, which matters at 100 players. PlayerState only records whether the participant is alive or eliminated, which is the information everyone needs.
- **The inventory lives in `UInventoryComponent` on the controller.** A controller replicates only to its owner, so other players never receive your inventory. This keeps bandwidth down and prevents a whole class of cheats. Lyra and Fortnite use the same placement.
- **Equipment, meaning what is in your hands, lives in `UEquipmentComponent` on the pawn,** because everyone who can see you needs to know it.
- **Team, kills, status and placement live on PlayerState.** They are needed by scoreboards, kill feeds and spectators, they change rarely, and they outlive the pawn.

---

## Systems

### Input

`UIronveilInputConfig` lists the Enhanced Input actions (move, look, jump, sprint, fire, aim, reload, menu, plus the optional ones below and crouch and zoom) and the gameplay mapping context.

**Today:** If no input config asset is assigned on the controller, `UIronveilInputConfig::CreateDefault` builds the actions and key bindings in code. Keyboard, mouse and gamepad are all covered. This lets the project run without any binary assets.

**Touch:** On phones (and on PC with `-faketouches`), `AIronveilHUD` shows `UTouchHUDWidget` (`UI/TouchHUDWidget`), code-built UMG controls laid out after the user's reference image (`Local/Design/Reference_Controls_and_Gun_UI.png`, kept out of git): the stick at the bottom left with the backpack under it; a large fire button with sprint, scope and jump in a column at the right edge and crouch and prone along the bottom; reload beside the fire button; and the weapon bar at the bottom centre.

- **Controls.** Each control (`UTouchControlWidget`: button, stick or weapon card) keeps its own finger; Slate captures each finger separately, so the stick, a fire button and another button can be held at once. A finger that misses every control still turns the view through `AIronveilPlayerController::InputTouch`.
- **Straight to the controller.** Touch calls `AIronveilPlayerController`'s touch API (`SetTouchMovement`, `AddTouchLook`, `HandleTouchAction`), which runs the same handlers as keys, so the same rules apply (menus open, spectating while dead). No gamepad keys are faked, and the engine's virtual joystick is switched off.
- **Fire buttons aim.** Dragging a finger that holds Fire turns the view while firing. There are two fire buttons; the left one can be switched off in the settings.
- **Move stick with sprint lock.** Pushing the stick past its top lights the lock; letting go there keeps running forward until the stick is touched again, or fire, scope or crouch is pressed. The sprint button does the same with a tap (and a second tap stops), lit while running. Four arrow ticks mark the stick's ring.
- **Buttons that appear when useful:** Zoom while scoped (showing the magnification), the heal button while healing is carried (showing the pictogram of what H would use, with the count and a ring while healing), and Pick Up beside a weapon to swap for (naming it). Scope, crouch and reload show an accent ring while they are on. Through the scope only the stick, fire, scope and zoom remain.
- **Weapon bar** at the bottom centre: a weapon card per weapon (`UWeaponCardWidget`, `UI/GearWidgets`, shared with the PC HUD), then the grenade slot. Tapping a card draws that weapon, and tapping the one in hand puts it away (free hands). Under them the vitals row: the helmet and vest chips (`UGearStatusWidget`), a heart with the health number, and a long thin health bar cut in four, with a medkit in use as a thin bar while it matters.
- **Grenade slot.** Held, it aims a grenade (dragging turns the view, as on the fire buttons); let go, it throws. It shows the throwable's own pictogram, its short name (Frag, Smoke, Flash, Fire) and the count, and greys out with none.
- **Backpack button** opens the bag screen, with the bag's level as its badge.
- **Prone** lies down or gets up to a crouch, lit while lying down.
- **HUD layout.** In touch mode the alive count (with the match timer) and the player's kills are pills at the top left with the kill feed under them; the HUD's health and ammo cards stay hidden, since the weapon bar shows both. The controls hide (and let go) while a menu is open. Settings, the scoreboard and the menu are at the top right.
- **Positions** are one table at the top of `TouchHUDWidget.cpp`: anchors as screen fractions and sizes in layout units (pixels on a 1080-tall screen). Tune them there for real phones.
- **Drag to look** sensitivity is `TouchLookSensitivity`, the degrees per screen-height of drag, times the player's look sensitivity.

**Settings.** The match menu's Settings button, the touch gear and the `ShowSettings` console command open `USettingsPanelWidget`: look sensitivity, scope sensitivity (on top of the slow-down that matches the magnification), and on touch screens the left fire button. Changes apply at once and are saved on the device when the panel closes (`UIronveilUserSettings`, a save-game slot). Keyboard, mouse and gamepad use the same sensitivities.

**Later:** You author `IA_*` and `IMC_*` assets, create a `DA_InputConfig`, and assign it to the controller. Player key remapping then uses Enhanced Input user settings. The controller's binding code does not change.

Input never contains gameplay logic. The controller translates input into *intents* on the pawn, and AI calls the same intents directly.

### Player Controller

The controller binds input, applies look sensitivity, and forwards intents to the possessed `AIronveilCharacter`. It also implements `ICombatFeedbackReceiver`, which receives "your shot hit" and "you were hit" events and re-broadcasts them to the HUD. Restart and quit requests go through the controller.

**Networking:** The server calls the feedback functions, and the controller forwards a small `FCombatFeedback` to its own client with unreliable Client RPCs. Restart is a reliable Server RPC. Restart and Main menu are also console commands (`RequestRestartMatch`, `ReturnToMainMenu`). On the listen-server host, Main menu sends every client back to the menu ("Host has left the game") and leaves one second later, so the clients disconnect cleanly. A client that leaves just disconnects; the server sees it as a `Logout`.

### Character and Movement

`AIronveilCharacter` is one pawn class used by both humans and bots. It contains:

- **The body:** Epic's UE5 mannequin (Manny or Quinn, picked by player number so every machine shows the same one), with the team colour on the material's `Paint Tint`. It animates only while someone can see it, so a dedicated server never animates it. (A realistic soldier driven by Epic's motion matching was tried in Part 3 and removed in Part 4 at the user's request; a new hero will be designed.)
- **Two cameras.** A spring arm holds the **third-person camera** over the right shoulder, the normal view. The **scope camera** at the eyes is active only while the player is aimed. While scoped the player's own body and weapon are hidden from them (`IsViewedInFirstPerson`, chosen per machine, because the engine's "owner can't see" flags follow the view and a spectator's view is attached to the character it watches). Through a crouch the cameras ease to the new eye height instead of jumping.
- **Hitboxes** for the body and head, the only things that block the `Weapon` trace channel. They are fixed shapes fitted to the mannequin and placed by stance (standing, crouched or prone, `ApplyHitboxStance`), not attached to bones. Lying down, the body capsule turns to lie along the ground from the shoulders to the feet and slims (22 cm radius), and the head sphere sits low and forward over the head. So the server never needs to animate the body, and the client and server agree exactly where a body can be hit.
- Health, armour and equipment components, and the intent API (move, sprint, crouch, aim, zoom, fire, reload, switch, heal, interact).

**Animation.** One anim blueprint, `ABP_IronveilBody` (generated by `IronveilContent`), holds every hold style. `UIronveilAnimInstance` feeds it speed, direction relative to the body, crouched, prone, in the air, sprinting and the aim pitch (normalised to the aim offsets' -1..1). Left to right, the graph:

- **The legs:** each hold style's movement blend space (idle, eight-way walk at 300 cm/s and jog at 620; sprinting plays the jog faster, `MovePlayRate`), the shared crouch blend space (the MoverExamples crouch clips), the style's prone blend space (eased in and out over 0.4 s), or the style's fall loop in the air.
- **The upper body:** the weapon held up, or carried at the run while sprinting (the moving body's own arms), with the montage slot, so fire and reload move the arms only.
- **Hold styles.** Each weapon names one (`FWeaponPresentation::HoldStyle`: `Rifle` or `Pistol`), and `Unarmed` is used with the hands free: its walk, jog and fall are the mannequin's unarmed clips and its upper body is the moving body's own, with no aim offset. The graph eases between styles over 0.25 s, so changing weapon never restarts the body's animation (a separate blueprint per weapon did, for a frame). The styles' names and measured left-hand grips are written into the blueprint's defaults by `IronveilContent`.
- **The upper body eases in over four spine bones** (`spine_01` to `spine_04`), in mesh space, so the chest stays upright and facing the view while the hips follow a strafe; the turn is shared up the spine as a person twists. Switching at `spine_01` alone folded the body at the waist (found in Part 3 testing); blending in local space instead stacked the hips' lean on the pose's and hunched the body.
- **Left-hand IK** holds the left hand where the aim pose holds it relative to the right hand, which holds the weapon (`IronveilContent` measures it from the clip: the rifle's grip is 31 cm along the hand, the pistol's beside it). It lets go while the weapon's reload montage plays, while the weapon changes, and with the hands free (`UIronveilAnimInstance::LeftHandIKAlpha`).
- **Changing weapon** is drawn by the hands, not a montage (see Switching below). The right hand turns (a bone rotation in component space) and reaches (two-bone IK) to where a weapon is carried, from `UWeaponCarryComponent::GetHandReach`. The left arm has its own layer and hangs as the moving body swings it (`LeftArmWeaponWeight`).
- **Lying down** the prone clips pose the whole body, weapon included, so the upper-body layers and the aim offset fade out (`UpperBodyWeight`, about 0.3 s); the left hand stays on the weapon by IK. Fire, reload and throw montages play on the upper-body layer, so they do not show while lying down.
- `UIronveilAnimInstance` reads only replicated state, so remote players and spectators are posed like the owner.

**Crouch** (C, Left Ctrl, right-stick click, the touch button) is the engine's own: the owner predicts it and the server replays it from the saved moves. Crouched speed is 250 and spread is lower; sprinting or jumping stands the character up.

**Prone** (X, holding the right stick in, the touch button) is a deeper crouch: it keeps the crouched capsule, and the wish to lie down travels in the saved moves (`FLAG_Custom_2`), so the owner predicts it, the server replays it and corrections keep it. The server copies it to `bIsProneReplicated` for other machines.
- Crawling is 100 cm/s in every direction, with no sprint; the eyes are 42 cm above the floor; spread is 0.55× (`ProneMultiplier`, instead of the crouch's 0.75×).
- Crouch or jump gets up onto the knees; sprint stands straight up and runs. Prone from standing crouches and lies down in one go.

**Vaulting** (`UIronveilCharacterMovementComponent`): Jump while facing something within reach whose top is 40 to 140 cm above the feet, with room above it, climbs over or through it instead of jumping: a low wall, a fence, sandbags, or a building's window (the map's windows run from 85 cm to 2.5 m and are 1.3 m wide for it).
- The owner and the server find the same obstacle from the same move (a knee-high trace for its face, one down behind it for its top, a crouched capsule swept over it and through, and the standing capsule's rise checked), so it needs no message of its own.
- Near a window counts, not only square in front of it: facing a wall within 45 degrees of square on, it looks along the wall up to 80 cm either side (nearest first) for an opening to go straight through (`VaultSideReach`, `VaultMaxAngle`), so the vault icon shows wherever a player standing there would expect to climb through.
- It runs as a custom movement mode: the character rises beside the obstacle (0.2 s), tucks into the crouched capsule (which keeps its middle in the air, so the feet come up), passes over the top at 4.3 m/s to just past the far side, and drops. It stays tucked until the feet touch the ground. Anything in its way, or 1.2 s gone, ends it in a fall from where it is.
- The saved moves carry its progress (start, top, end, time, tuck) and never combine during it, so a replay after a correction redoes it the same way.
- From a crouch, lying down or in water a jump stays an ordinary jump.
- The HUD shows when a vault is there to take (`CanVaultNow`, the same search the jump makes): "Space: vault" over the crosshair, and on the phone a Vault button breathing gently in the jump button's place.
- The body vaults with its hands: `AM_Vault`, authored in code by `IronveilProceduralAnimations` (the chest pitches over, both hands plant on the top in front, the body passes over them as they push down and back), plays in the upper-body slot on every machine as the movement enters the vault.

**Water** (`AWaterRipple`): a body wading in water from about knee depth spreads rings over the surface, drawn near the local view on every machine. A moving body leaves rings stretched along its path behind it (a wake) and a short-lived churn round its legs; both come more often, spread wider and show stronger the faster it goes, so a slow wade barely stirs the water and a run throws a wake. The ring texture and material (`T_WaterRipple`, `M_WaterRipple`) are generated by `IronveilWeaponEffectsContent`.
- **The prone clips are authored in code** (`IronveilProceduralAnimations::BuildProne`, one still and one crawl per hold style): the rest pose laid face down, the chest and head raised to look ahead, the legs placed by two-bone IK (a little apart, toes down), and the arms holding the weapon where the standing aim pose holds it before the eyes, so it stays level and on the sights; with free hands the forearms rest on the ground. The crawl draws each knee up and out in turn with the hips rolling toward it and the elbows working. `IronveilContent` logs where the head, hands and feet lie, which the prone hitboxes are fitted to.

On death, the character disables movement and collision, plays a fall (forward or backward by how it was moving) that holds its last frame, and hides its weapon.

`UIronveilCharacterMovementComponent` computes the maximum speed from sprint, aim, crouch and prone state.

`ironveil.CameraOrbit <degrees>` (test builds only) swings the local player's camera around the character without turning it, so the body can be checked from the side (90) or front (160) while it moves.

**Networking:**

- Sprint and aim are compressed flags (`FLAG_Custom_0` and `FLAG_Custom_1`) in `FSavedMove_Ironveil`, so the server simulates each move at the same speed as the client and corrections stay rare.
- On the server, the aim flag also sets the replicated `bIsAiming`, which server-side spread and other clients use.
- Death is shown from the replicated dead state (`UHealthComponent::OnDeathStateChanged`), so every machine plays it. That includes a client that joins after the body has already fallen.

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
- **Knock-downs** (battle-royale rules): a blow that would kill someone whose team still has somebody standing knocks them down instead (`AIronveilGameMode::ShouldKnockDown`, `UHealthComponent::ApplyKnockdown`); the last one standing of a team is eliminated outright, and when a team has nobody left standing its knocked-down members are eliminated too (`FinishTeamIfNoneStanding`). Free-for-all has no teammates, so no knock-downs.
  - Knocked down: weapon away, lying and crawling at 70 cm/s, nothing else (`AIronveilCharacter::CanAct`), with a 30 HP knock health that bleeds 1 HP a second; at zero they are eliminated, credited to whoever knocked them down. Enemies can still shoot them: damage then comes off the knock health.
  - Revive: a teammate within 2.2 m presses Interact (the touch context button reads "Revive <name>"); for 5 s they kneel and cannot act or walk off, the bleeding pauses, and the knocked one gets up with 20 HP. Interact again stops it. The kill feed and centre banners report knock-downs, and a knocked-down teammate's marker turns red.
- **Loot boxes** (`AIronveilLootBox`): an eliminated player's weapons, ammunition, healing, grenades and backpack are left in a crate where they fell, and their inventory is emptied. The crate rests on the ground under the body (traced against the world's static ground only, so the body itself never holds it up), lying flat on a gentle slope. Interact by a crate opens its window (`ULootBoxWidget`): the fallen player's name and how many items, then one row per item in the style of the nearby list (a tile edged in the item's tier colour, the name and count, a detail line, "Better" when it beats what is worn, dimmed when nothing carried can use it) with a Take button, scrolling when the crate holds more than fits; each take goes to the server (`ServerTakeLoot`, checked for reach) and follows the pickups' rules (`AIronveilItemPickup::GiveItem`), a weapon or bag swapped out going into the crate. Crates stay until emptied.
- **Teammates are not in the way.** With friendly fire off, a shot passes through teammates as if they were not there (`AIronveilGameState::IsShotProtected`, used by `AHitscanWeapon`'s trace): no damage, no blood, no hit sound or mark on them, and the enemy or wall behind is hit instead. The rule replicates with the game state, so the server's trace (the damage) and every client's (the blood and impacts) skip the same characters. The crosshair turns red on an enemy behind a teammate too.
- **The target side** is calculated in `UDamagePipeline`. It checks friendly fire through `AIronveilGameMode::CanDamage`, then asks the target's `UArmorComponent`: the helmet or vest covering the hit takes its level's share and wears down (see Inventory and Items), and world damage skips it. Resistances would plug in at the same stage. The Verbose damage log line shows how much the armour absorbed.
- **Hit zones** are resolved from component tags such as `HitZone.Head` on the component that was hit. Today the character has a head hitbox and a body hitbox, placed per stance. Per-bone hitboxes (physics-asset bodies carrying the same tags) are a later option; they would need the server to animate the bodies.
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
| Equipping | `UEquipmentComponent` on the pawn keeps one weapon actor per slot (`EWeaponSlot`: primary and sidearm) for the weapon items in the inventory. Only the one in hand can fire; the carried one keeps its magazine. `UWeaponCarryComponent` shows the carried weapon on the body and the hands changing weapon |

**Fire modes:** semi-auto, full-auto and burst. Shotguns use the same hitscan class with `PelletsPerShot > 1`. Spread uses a seeded `FRandomStream`, keyed on the weapon's shot counter, so the server can later reproduce it.
- Rounds group toward the middle of the spread: the angle off the aim is even from none to the edge, so half land inside half the spread (an even spread over the cone's area would put three quarters in its outer half). Shotgun pellets keep the even pattern.
- The shooter sends the spread it drew with (`FWeaponShotRequest::SpreadDegrees`), and the server judges the shot with it, never below 60% of its own spread for the weapon, so the bullet the server judges flies where the shooter saw it fly instead of drifting by the bloom each side had recovered. The server works out its own spread from the gap between the shooter's timestamps, so a settled first round counts as settled there too.

**Spread** (`GetCurrentSpread`, also the crosshair's gap), tuned to Free Fire's forgiving handling: the weapon's hip or aim spread (the rifle 0.85° and 0.1°), times a movement penalty that grows with speed (none standing still, up to `MovingMultiplier`, 1.4×, at a run, and on to `SprintMultiplier`, 1.9×, at a full sprint, so a running player still hits up close), or `AirborneMultiplier` (2.2×) in the air, times `CrouchMultiplier` (0.75×) crouched or `ProneMultiplier` (0.55×) lying down, plus a little bloom from sustained fire that recovers fast.
- **First round:** once the weapon has settled (no bloom and `SettleSeconds`, 0.3 s, since the last shot), the first shot's spread is scaled by `FirstShotSpreadScale` (0.2; half for an unscoped sniper rifle, none for the shotgun's pellet pattern), so a tap goes where the crosshair is.
- **Recoil** climbs little (the rifle 0.18° a shot) and settles back by itself: `RecoveryShare` (85%) of each kick eases back at `RecoverySpeed` (10 a second), while firing too, so a held burst stays close to where it began (`AIronveilWeapon::SettleRecoil`, on the shooter's own machine).
- **Nothing on the ground stops a bullet:** an item pickup's trigger ignores the Weapon channel (its overlap profile would otherwise block the project's own channel by default), so loot lying between a shooter and the target no longer eats the shots.
- Measured at a bot 15 m away on the test range with the rifle: single taps 8 of 8 on the body (3 of 8 before), a held 2 s burst 18 of 18 (3 of 19 before), a burst running at it from 22 m 7 to 8 of 11.

**Weapons today:** native definitions, each just an instance of the system, not a special case:

| Definition | Slot | Fire | Magazine | Damage | Ammo |
|---|---|---|---|---|---|
| `UWeaponDef_AssaultRifle` | Primary | Full-auto, 600 rpm | 30 | 20 | Rifle rounds |
| `UWeaponDef_SMG` | Primary (pickups only) | Full-auto, 900 rpm | 25 | 15, falls off sooner | Pistol rounds |
| `UWeaponDef_Pistol` | Sidearm | Semi-auto, 400 rpm | 12 | 26 | Pistol rounds |

**Models and animation.** Each definition names its world model (`WorldMesh`, Epic's sample rifle and pistol; the SMG is the rifle at 85%), which snaps to the body's `HandGrip_R` socket in the hand. Tracers start at the model's muzzle, the far end of its long axis from the grip. Fire and reload montages play on every machine: the owner and the server play them at the event, and other clients play fire from the shot multicast and reload from the replicated weapon state. Weapon pickups show the same model.

**Shot effects.** All cosmetic and local to each machine (never on a dedicated server), played wherever the shot is drawn: by the shooter at once, by the listen host from the server's resolution, and by other clients from the shot multicast. The art is drawn in code by `IronveilContent` (`IronveilWeaponEffectsContent`, `/Game/Weapons/Effects`, cooked by `DefaultGame.ini`): a star-burst flash texture, a soft puff, a bullet hole, and additive, translucent, decal and brass materials. Nothing in it is third-party, so it is committed; a pack's effects can replace it later.

- **Muzzle flash:** two crossed glowing quads along the barrel, on for 0.045 s, turned about the barrel and sized ±20% at random each shot so bursts flicker. On desktop a short point light goes with it; a phone's renderer skips the light. Hidden from the shooter's own scope view, like the model.
- **Spent cases:** brass cases thrown out to the right and up, spinning, bouncing off the ground up to three times and gone after 2.5 s (`AWeaponShellCasing`, moved in code, no physics body). Only within 15 m of the viewer.
- **Impacts** (`AWeaponImpact`): a hit on a character's hitbox throws a dark red puff; a hit on anything else throws a dust puff and a spark and leaves a bullet hole (a 10 cm decal) that fades out after 6 s. Surfaces have no physical materials yet, so every surface gets the same dust; per-surface looks (metal sparks, wood chips) come with the battle-royale map's materials.
- **Limits:** at most 40 impacts and 24 cases exist on a machine; past that the oldest go, so sustained fire never piles up decals on a phone.
- **Sounds** (placeholders): synthesized in code by `IronveilContent` (`IronveilWeaponSoundsContent`, `/Game/Weapons/Sounds`), so nothing third-party is needed; recorded sounds can replace them by changing the paths in the weapon definitions. Each is also written as a `.wav` to `Saved/GeneratedSounds` for listening.
  - **What plays:** a gunshot per weapon at the muzzle (rifle, SMG, pistol: a crack, the blast, a low thump and an echo), the reload (rifle and pistol: catch, magazine out, magazine in, bolt or slide), dry fire when the trigger is pulled with nothing to fire or reload, the draw and the put-away when the hand takes or stows a weapon, an impact (a crack on a surface, a thud on a body), and a brass ring when a case lands.
  - **3D:** every sound carries its own attenuation asset. Gunfire is full within 5 m, fades out by 145 m and grows duller with distance; handling sounds fade by 27 m; impacts by 42 m. At most 12 gunshots play at once; the farthest stop first.
  - **Variation:** each playback is pitched up or down by up to 4% (8% for impacts and cases), so repeats never sound identical.
  - Other players hear gunshots from the shot multicast, and reloads from the replicated weapon state. Per-surface impact sounds, like per-surface looks, wait for physical materials.
- **View kick:** each of the local player's shots pushes the shoulder camera back up to 6 cm and widens the view up to 1.5° (half that through the scope), settling in about a fifth of a second (`AIronveilCharacter::AddFireKick`). It is sized from the weapon's recoil climb, so the pistol kicks hardest. The climb itself (`ApplyRecoil`) and the fire montage are unchanged.

**Third-person aim.** The crosshair is the camera's centre, but shots leave the **eyes**: `BuildFireContext` traces from the camera (starting level with the character, so nothing behind it counts) to find what the crosshair is on, then aims from the eyes at that point. So the server's origin check and lag compensation are unchanged, and nobody can shoot round a corner their character cannot see past. When the scope is up the camera is at the eyes, so the two agree exactly.

**Shot assistance (Free Fire style).** Free Fire publishes nothing about its aim assistance; players describe shots that fire near an enemy landing on the body, with no camera pull. We do the same with "bullet magnetism" (`IronveilShotAssist::BendAim`, `Combat/ShotAssist.*`): a human player's shot that would just miss a visible enemy bends toward the enemy's torso, or to its head when the miss is over the shoulders (`bHeadPull`), so aiming at the upper body and dragging up finds headshots, as Free Fire players expect. Only the shot bends: the camera and crosshair never move and nothing locks on.

- **Who:** living, hostile characters (`AIronveilPlayerState::AreHostile`) whose body is inside a capture cone around the aim. The body is a line from the hips up the body hitbox to the head's middle (`AIronveilCharacter::GetTorsoLine`, `GetHeadCentre`); the shot bends toward its point nearest the aim line, the shortest way onto the body, or to the head's middle when that point is above the top of the chest. The cone is `CaptureRadius` (140 cm) around the aim line at the enemy's range, at most `MaxAngle` (12°) up close.
- **Choosing between enemies:** nearness to the crosshair (as a share of the cone), then range. The enemy assisted last stays preferred for `StickySeconds` (0.8 s) unless another is clearly nearer the crosshair, so the pull does not flick between two. Only the best three are traced.
- **Never through walls:** the first thing a trace from the eyes to the torso point hits must be that enemy.
- **Never worse:** a shot that already hits the enemy (anywhere) is not bent, so a headshot stays a headshot.
- **How much:** `Strength` (0.85) of the angle to the body, fading smoothly over the outer `EdgeSmoothing` (45%) of the cone and between `FullStrengthRange` (25 m) and `MaxRange` (60 m), and never more than `MaxCorrection` (5°). Each weapon scales it (`FWeaponAccuracyStats::ShotAssistScale`; 0.7 for the DMR, 0 for the sniper rifle). Aimed 32 cm over a bot's head 10 m away, three rifle taps were bent about 2° and all hit the head; with assistance off all three missed. Spread is applied after the bend. Bots are never assisted; they have their own aim error.
- **Where it runs:** the server decides it, for every shot it resolves; for a remote player's shot it runs inside the lag-compensation rewind, so enemies are where the shooter saw them. The shooter's client runs it too, to predict its own tracer, but sends the unassisted aim, so the server always bends the shot itself.
- **Settings:** Project Settings > Game > Ironveil > Shot Assistance (`UIronveilSettings::ShotAssist`, saved in `DefaultGame.ini`). Test tools (Development builds): `ironveil.ShotAssist 0` turns it off where it is run, `ironveil.DrawShotAssist 1` draws each bent shot, VeryVerbose logs every bend and every shot's hit part (head or body hitbox), `ironveil.AimAt head|body [up cm] [right cm]` puts the crosshair on or beside a bot, and `ironveil.PlaceTestTarget <cm ahead> <cm right>` parks a hostile bot in front of the player as a still target (single player, or on a server through `ServerExec`).

**Scope and zoom.** Aim opens the scope at the weapon's first magnification (`ScopeZoomLevels`: rifle 2× and 4×, SMG 1.5×, pistol 1.25×). Zoom (Z, D-pad right, the touch zoom button) steps through them. The HUD draws a red dot below 3× and a full scope (lens, duplex reticle, black surround) from 3× up. Look speed is divided by the magnification.

**Free hands.** Asking for the weapon already in hand (its weapon card on a touch screen, or its number key) puts it away, so every weapon rides on the body and the hands are free (`UEquipmentComponent::ToggleSlot` and `HolsterActiveWeapon`, predicted like a switch and sent as `ServerHolsterActiveWeapon`). The body then moves in the `Unarmed` hold style, the crosshair and ammo panel hide, and there is no scope. A weapon card or number key draws that weapon; Fire or switch (Q, wheel, RB) draws the last one held. Picking items up leaves the hands free (`bHandsFreeByChoice`, on the server); a new weapon goes to its carry spot. Bots never put their weapons away.

**Backpacks and the bag screen.**
- **Backpacks** (`UBackpackDefinition`, levels 1 to 3) are worn, not carried: a better one goes on and the old one is left on the ground. The worn bag replicates to its owner with the inventory (`UInventoryComponent::GetBag`).
- **Carry limits:** each stackable item's limit (`GetCarryLimit`) is its `MaxCarried` times the bag's multiplier (×1.5, ×2, ×2.5), rounded up. Pickups respect it.
- **The bag screen** (`UBagScreenWidget`: the touch backpack button, which shows the bag level as its badge; `I`; gamepad D-pad down) covers the match like the menu: gameplay input stops and the touch controls hide.
  - Left: both weapon slots as cards: the name with an In hand chip, a large silhouette (a faint outline of a rifle or pistol when the slot is empty), the magazine and reserve with the calibre, a row of the weapon's own attachment slots (what is fitted there bright and edged in amber, an empty slot as its faint pictogram) and Drop. At the foot, level with the action bar, the gear: square tiles for the helmet, the vest and the backpack, each named in its tier colour (Lv1 grey, Lv2 blue, Lv3 violet) with what is left of it and a bar (red at a quarter), or what the bag carries.
  - Right: one grid of tiles in category order (healing, throwables, ammunition, attachments), each with its pictogram in its category's colour, its name and its count against its limit; a slim scroll bar appears when there are more than fit.
  - An action bar for the selected tile: its name, what it does and how many Drop leaves, then Use (healing or a throwable), Drop (30 rounds of ammo, or one of anything else) and Drop all.
  - The menu key closes it first, and it closes on death or when a menu or the results take over.
- **Drop** goes to the server (`AIronveilPlayerController::ServerDropItem`). The server takes the items out of the inventory and leaves them as a pickup in front of the player. The player who dropped it cannot take it back for 3 s, so it stays on the ground. Dropped items stay 60 s.
- `ironveil.DropItem <item class> <count>` (test builds only) does the same from the console.

**Grenades** (`UThrowComponent` on the character, `UThrowableDefinition` items, `AIronveilGrenade`): hold G (gamepad D-pad left, or the touch grenade slot) to aim and let go to throw.
- **Aiming:** the pin comes out (a sound), the throwing arm cocks the grenade beside the head (a section of the throw montage that loops while held), and the HUD draws the flight as a red line (`AIronveilHUD::DrawThrowArc`) with a ring the size of the blast where it will go off. The line is the grenade's own physics (`AIronveilGrenade::PredictFlight`): gravity, a sphere of its size meeting the world, each bounce losing speed as its movement component's does, until it rests or the fuse runs out.
- **Which hand:** a weapon in the right hand stays there and the left hand throws (its IK lets go of the grip); with the hands free the right hand throws.
- **The throw:** the launch leaves from beside the throwing shoulder along the view tilted up 8°, at 1700 cm/s plus half the thrower's own speed. The client sends it (`ServerThrow`). The server checks the thrower is alive, carries one, is not throwing again within 1 s, and launches from within 1.5 m of their eyes. Then it takes one from the inventory and spawns the grenade, which replicates its movement. Other machines see the cock from a replicated aiming flag and the throw from a multicast.
- **The grenade:** it bounces low and rolls little off the world, passes through players, and bursts 3 s after leaving the hand.
- **The blast:** resolved on the server. Each character within 10 m whose chest or upper torso the blast can see (walls and other bodies shield) takes 50 damage, as `Damage.Type.Explosive`, through the pipeline and credited to the thrower; explosions hurt the thrower and their teammates too (`CanDamage`). Armour absorbs it like bullets.
- **The push:** everyone the blast reaches within 14 m is thrown away from it through the movement (`ApplyBlastLaunch`: the server launches the character and tells the owner to fly the same arc, so it is no teleport and no correction), at 35° with a flight that falls off with the square of the distance, up to 20 m at the centre. A flight of 3.5 m or more throws them over: they land lying down and get up 1.4 s later.
- **The effect:** the server then tears the grenade off and every machine plays `AIronveilExplosionEffect`: a white flash, a bright core and an orange fireball, rising smoke, a scorch that fades, the bang (`S_Explosion`, heard to 230 m), and a jolt to the local camera within 25 m.
- **The animations** have no source clip in the mannequin pack, so `IronveilContent` authors them (`IronveilProceduralAnimations`): key poses from the hold style's own aim pose, the throwing arm placed by two-bone IK, sampled at 30 frames a second into `AM_Rifle_Throw`, `AM_Pistol_Throw` and `AM_Unarmed_Throw`, each with the sections Cock, Hold (looping) and Throw.
- Players start with two; pickups on the test range and in L_Arena hold two each; at most 4 are carried.

**Switching** (Q, mouse wheel, 1 / 2, gamepad RB, the touch switch button): the controlling client starts the switch at once and sends `ServerEquipSlot`. The server switches too and replicates `ActiveWeapon`; when that arrives on the owner it matches what is already drawn, so nothing is redone. Other machines put the previous weapon away and draw the new one from `OnRep_ActiveWeapon`. Weapons use their owner's relevancy (`bNetUseOwnerRelevancy`), so a carried weapon replicates wherever its owner does.

- **Timing (gameplay).** The new weapon can fire after the old one's holster time plus its own equip time (`FWeaponFiringStats::HolsterDuration` and `EquipDuration`: rifle 0.35 + 0.4 s, pistol 0.25 + 0.25 s, SMG 0.3 + 0.35 s). The server and the owner run the same timer.
- **Carry spots (cosmetic).** A weapon not in hand rides on the body (`FWeaponPresentation::CarryBone` and `CarryTransform`, authored on the rest pose and then held relative to the bone): the rifle and SMG slung across the back on `spine_04`, the chest bone (so the rifle turns with the upper back), and the pistol muzzle down on the outside of the right thigh. A body whose mesh already has a holstered weapon can name that material slot (`CarriedBodyPart`): it then shows while the weapon is carried and is hidden while it is out, and the weapon model only appears in the hand. The mannequins have none, so the models ride on the body.
- **The hands (cosmetic).** `UWeaponCarryComponent` times one continuous reach to the gameplay timer: the right hand takes the old weapon to its spot and lets go 60% into the holster time, moves to the new weapon's spot (around the hip, not through it), takes it 30% into the equip time and brings it up. The hand is turned to hold each weapon exactly as it lies at its spot, so a weapon changes parent (body bone or hand socket) only where the hand holds it and never jumps. A switch can start in the middle of another; the hand carries on from where it is. Each machine runs this itself from the switch it sees; the weapon's visibility is the model component's, not the actor's replicated hidden flag, so the server's timing never overrides a client's. On death every carried weapon is hidden.

**Networked fire:** The machine that controls the weapon runs the fire loop: the server for bots and the host, and the owning client for a remote player.

- **The remote client predicts.** Recoil, bloom, tracers and the magazine count respond immediately. Each shot goes to the server as `ServerFireShot`, a reliable RPC carrying a timestamp on the synced server clock, the view origin, the aim direction and a shot number. The shot number derives the spread seed.
- **The server validates, then resolves the shot itself.** It checks that the owner is alive and the weapon is ready, that the magazine has ammo, that the shot numbers increase (so a shot can't be replayed), and that the origin is within `MaxShotOriginError` of the shooter's eyes.
  - **Fire rate** is held by a budget on the server clock: the fire rate, plus a burst of `MaxShotBurstSeconds` for packets that arrive bunched.
  - **Client timestamps** are only compared with each other, for spacing. A client's copy of the server clock is an average, and after a server hitch it can be most of a second off, so it is never compared with the server clock directly. An Android client that joined after a server hitch was the case that showed this.
  - The server then traces with its own spread and the shot's seed through the unchanged damage pipeline. Rejected shots are logged at Verbose.
- **Other clients** draw the shot from `MulticastShotCosmetics`, which is unreliable.
- **Ammo:** The magazine replicates to its owner together with the last processed shot number. The owner shows the server's magazine minus its unconfirmed shots, so the counter never jumps back.
- **Weapon state** skips the owner, who predicts its own equip and reload timers.
- **Reload** is a reliable `ServerReload`. The server credits up to `MaxClientLatency` of the reload as already done, so both machines finish close together. A shot that arrives within `ReloadCompletionGrace` of the server's reload end completes it first. Ammo leaves the inventory only on the server.
- **Lag compensation:** a remote player's shot is judged against where the other characters were on that player's screen, so they never have to lead a target to make up for their ping.
  - **History:** every character has a `ULagCompensationComponent`. On the server it records every hitbox's world transform each frame for `LagCompensationHistorySeconds` (1 s), so a crouch or stand-up is rewound too.
  - **Rewind:** `ServerFireShot` wraps the trace in an `FLagCompensationScope`. While it exists, every other character's hitboxes are moved to their interpolated past positions, and they move back when it ends. Only the query-only hitboxes move, so movement and physics are never affected. Bots and the listen host fire with no rewind, since they have no network delay.
  - **How far back:** the shooter's round-trip ping plus `LagCompensationOffsetSeconds` (−0.05 s), capped at `MaxLagCompensationSeconds` (0.4 s).
    - A shooter sees other players one round trip late: their update travels to the client, then the shot travels back. Clients only extrapolate other players between updates, and the visible body is the capsule, so there is no extra interpolation delay.
    - The engine's ping also counts the frames an acknowledgement waits for, so it reads slightly high, hence the small negative offset. Both values were measured; see [Verification Status](#verification-status).
    - The cap stops a deliberately slow connection from shooting far into the past. Above about 450 ms ping the compensation is partial.
  - **Testing:** `ironveil.LagCompensation 0` (a cheat console variable) turns it off. At VeryVerbose, the server logs each rewind, and the shooter and the server both log what every shot traced, keyed by the shot's seed, so the two can be compared shot by shot.

### Inventory and Items

- **`UItemDefinition`** is an abstract base class for item definitions. A definition is identified by its class, the way Lyra does it: designers create data-only Blueprint subclasses to add items. Subclasses are `UWeaponDefinition` and `UAmmoDefinition`.
- **`UInventoryComponent`** holds `FInventoryEntry` stacks (definition and count), respects `MaxStackSize`, replicates to the owner only, and broadcasts changes.

- **Item kinds** (all in `Definitions/IronveilStarterDefinitions`, listed by `IronveilItems::AllItems`), each with a model it lies as (`UItemDefinition::WorldModel`):
  - **Weapons:** assault rifle, SMG, shotgun (eight pellets a shell), DMR, sniper rifle (no shot assistance) and the pistol. Each says which attachment slots it has and the strongest sight it takes (`AttachmentSlots`, `MaxSightZoom`).
  - **Ammunition**, one calibre per family, each in its own colour (`UAmmoDefinition::Color`): 5.56 mm (rifle), 9 mm (pistol, SMG), 7.62 mm (DMR), 12 Gauge (shotgun), .338 Magnum (sniper). `MaxCarried` caps what pickups give (240, 150, 120, 40, 30), raised by the backpack.
  - **Armour** (`UArmorDefinition`, put on rather than carried): helmets and vests at levels 1 to 3, stopping 30, 40 and 55% of a hit they cover and lasting 80/150/230 (helmets) and 200/220/250 (vests) points of damage.
  - **Healing** (`UHealingDefinition`): bandage (+15, only up to 75 health, 2.5 s), first aid kit (up to 75, 5 s), med kit (to full, 7 s) and energy drink (+25 coming in over 12 s). `HealCap` and `OverTimeSeconds` say which.
  - **Throwables** (`UThrowableDefinition::Effect`): frag, smoke, flashbang and incendiary (which bursts where it lands).
  - **Attachments** (`UAttachmentDefinition`): red dot and holographic sights, 2x, 4x and 8x scopes (the 8x steps 4x/8x), suppressor, extended magazine, vertical and angled grips, tactical stock.
  - **Backpacks** at three levels (x1.5, x2, x2.5 of each carry limit).
- **Loadout:** humans start with the rifle, 120 rifle rounds, the pistol and 48 pistol rounds. Bots keep the rifle only until Part C gives them item behaviour.
- **`SwapItem`** replaces one item with another as a single change, so a weapon swap never shows the other slot's weapon in between.

**Pickups** (`AIronveilItemPickup`): a replicated actor with an `FItemGrant` and a trigger about 1 m across. Its model lies on the floor below it (traced), turned as it happened to fall, at its real size: no spinning, no pad. All of its rules run on the server:

- Walking over it takes what the player's auto-loot choices want (`IsWantedAutomatically`, from `FIronveilLootPreferences`, which the player's machine sends with `ServerSetLootPreferences`): by default everything usable, ammunition only for a weapon carried, attachments only when they fit one. Bots take everything useful. What does not fit the carry limit stays on the ground.
- Armour goes on when it is better than what is worn (a higher level, or the same with more left); the piece it replaces is dropped with what is left of it (`FItemGrant::Durability`).
- Everything left is listed nearby and taken by hand (`AIronveilCharacter::TakePickup` → `ServerTakePickup`, checked for reach), or with Interact (E) for the nearest.
- A weapon goes into an empty slot. The same weapon again gives a magazine of its ammo.
- A weapon for a slot that holds a different weapon waits. The HUD shows "Press E to swap for …", and Interact (E, gamepad B, the touch pick-up button) swaps it through `ServerInteract`. The server looks for the pickup itself within `InteractRange`, so a client cannot name one. The old weapon is dropped there for 30 s.
- Pickups placed in a map come back `RespawnSeconds` (25 s) after being taken.
- The test range places a supply line in front of each co-op human spawn (an SMG, armour, a medkit) and more pickups across the range.

**Healing** (`AIronveilCharacter::StartHealing`; H, gamepad D-pad up, the touch heal button):

- The server picks the item: the one asked for (the bag's Use) when it would help, else the one that heals the most now, the quicker on a tie. It refuses when nothing carried would help (a bandage above 75 health).
- It then times the use (`UseDuration`), replicating the end time for the HUD's progress bar, and finally removes the item and heals up to the item's cap, or starts the drink's health coming in every half second.
- Firing, sprinting, reloading, switching weapon and death interrupt it, and the item is kept. The server detects each of these itself: shots in `ResolveShot`, sprint from the saved moves, and reloads and switches where it runs them. The owner predicts the interruption for a responsive HUD.

**Armour** (`UArmorComponent`): the helmet and vest worn (`FWornArmor`: the item and what is left of it), replicated. A head hit goes to the helmet; a hit to the body, a blast or fire to the vest; limbs are not covered. The piece takes its level's share of the hit and wears by the full hit until it breaks. The HUD's gear chips show both pieces' levels and wear; the bag shows both; a death's loot box keeps them.

**Attachments:** carried in the inventory and mounted by the server on the carried weapons whenever the inventory changes (`UEquipmentComponent::AssignAttachments`): the primary first, for each of its slots the strongest sight it takes, or any grip, muzzle, magazine or stock it has. The weapon actor replicates them (`AIronveilWeapon::Attachments`) and shows their models (sight on top, suppressor at the muzzle, grip underneath); its magazine (`GetMagazineSize`), zoom (`GetZoomLevels`), spread, bloom and recoil read them. A suppressor quiets the shot, hides the flash and is heard a third as far by bots. A magazine that gets smaller gives its extra rounds back.

**Throwables:** the one thrown is chosen (T, or Use on it in the bag; `UThrowComponent::SelectThrowable`), else the first carried. Smoke leaves an `AIronveilAreaEffect` cloud (soft billboards, and spheres that block the Visibility channel bots see along, not bullets) for 20 s. A flashbang blinds everyone who can see it (`AIronveilCharacter::ApplyFlash`): the player's screen goes white and fades, bots hold their fire. An incendiary bursts where it lands into flames 4 m across for 8 s, burning everyone in them at 10 a second (`Damage.Type.Fire`, which like a blast ignores teams).

**Later:** The inventory array moves to `FFastArraySerializer` for delta replication. Melee weapons need a swing animation first.

### Match and Game State

`AIronveilGameMode` extends the engine's `AGameMode` match state machine.

| Ironveil flow | Engine `MatchState` |
|---|---|
| Main Menu | Frontend map, `AFrontendGameMode` |
| Lobby and Match Start (pre-match countdown) | `WaitingToStart` |
| Playing / Player Dead / Spectating | `InProgress`; the player's status on PlayerState is `Eliminated` |
| Match End (results, restart) | `WaitingPostMatch` |

**Team modes** (URL option `?Mode=`; the game mode class stays `?game=Elimination`):

| Mode | Sides | Ends when | Spawn tags |
|---|---|---|---|
| `Coop` (default) | Humans together (team 0) against one bot team (team 1) | One team is left, or the last human is eliminated (`bEndMatchWhenAllHumansEliminated`) | `Player`, `Bot` |
| `Teams` | Two teams. Each human joins the side with fewer humans, and bots fill the side with fewer members | One team is left, or the time limit | `TeamA`, `TeamB` |
| `FFA` | Everyone on a side of one | One participant is left, or the time limit | `FFA` |

How the rules work:

- Humans and bots are registered as participants with a team (`ChooseTeam`). Friendly fire between teammates is off unless `?FriendlyFire=1`; the rule replicates in `AIronveilGameState` so shots pass through teammates on every machine.
- **Bot fill:** with `?MatchSize=N`, the match starts with N − humans bots, limited by the spawn points the mode has. Without it, `?Bots=N` is used as before.
- Nobody respawns. An elimination credits the killer. In co-op and free-for-all it also sets the victim's placement (the number still alive). In Teams, the winning team is placed 1 and the other team 2 at the end.
- **Time limit:** `?TimeLimit=` seconds, 480 by default in Teams and free-for-all and none in co-op. The HUD shows the time left. At the limit, the side with the most participants alive wins; a tie goes to the side with more eliminations, and a further tie is a draw. In free-for-all, the survivors take the places above the eliminated, winner first, then by eliminations.
- **Lobby:** a dedicated server waits until `MinPlayersToStart` humans are connected (`?MinPlayers=`). It then keeps the lobby open for `LobbyDuration` (`?LobbyTime=`, 15 s) so others can still join, before the 3-second "Match Starting" countdown. The lobby screen lists the players (by team) and how many bots will fill the match. Standalone and listen servers skip the lobby, because the host is the match.
- **Spectating:** `SpectateDelay` (3 s) after a human is eliminated, the server makes a living participant that player's view target: a teammate first, otherwise anyone. The engine replicates the view target, and the server also uses it for relevancy, so the watched player keeps replicating. Fire watches the next player and Aim the previous one (`ServerSpectateCycle`). When the watched player is eliminated, every spectator watching them moves on. `AIronveilPlayerCameraManager` shows a third-person view behind the watched player, along their aim. A switch blends the camera over 0.45 s (ease in and out). Candidates are ordered by player id on the server and rebuilt the same way by the HUD, so its counter matches. Once a second the game mode sends each human their own teammates' supplies (`FTeammateStatus` through the unreliable `ClientTeamStatus`); inventories still replicate only to their owners, so an enemy's supplies never reach another client.
- **Restart:** `RestartGame()` server travel, which keeps the map URL options. In standalone the player restarts. On a listen server only the host may; requests from clients are ignored. A dedicated server restarts by itself `ServerRestartDelay` (15 s) after the results, and the results show "Next match in N s".
- **Late join:** In co-op, a player who joins mid-match spawns straight in with a fresh loadout, unless the match is already ending. In Teams and free-for-all, someone who joins after the first spawns has no team this match and spectates until the next. A player who joins during results waits for the restart. A spawn point is claimed only when someone actually spawns there, because the engine also asks for one at login.
- **Leaving:** A participant who logs out is removed, the match end is re-checked, and anyone watching them moves on.
- **Kill feed:** Eliminations reach every machine through a reliable NetMulticast on the GameState. The results screen is rebuilt if the winner, placement or kills arrive after the match-state change.

**Battle-royale path:** A `ABattleRoyaleGameMode` subclass will add custom match states (lobby, drop, storm phases, final circle) as additional `MatchState` names. The engine allows this. UI already reacts to replicated match state rather than calling the game mode.

### AI

`AIronveilBotController` (an `AAIController`) gives bots:

- A PlayerState, with a team and placement.
- Its own inventory.
- AI Perception: sight (60 m, a 150° view) and hearing. Weapons report every shot on the server as a noise, so bots hear gunfire within 50 m, through walls.

Bots possess the same `AIronveilCharacter` and use the same intent API as players.

**Decisions are a StateTree.** `/Game/AI/ST_Bot` is generated by the `IronveilBotBrain` commandlet and opens in the StateTree editor. Root has one child per activity, tried in priority order. Each child enters on `FIronveilBotActivityCondition`, runs `FIronveilBotActivityTask`, and goes back to Root when its activity ends, so the tree always picks the most important activity that can start. The nodes hold no logic: they call the controller (`CanStartActivity`, `BeginActivity`, `TickActivity`, `EndActivity`), which owns perception, aim and movement. Without the asset the controller makes the same choice itself. The tree starts when the match is in progress and the bot is alive, and stops on the death event.

| Activity | Starts when | What the bot does |
|---|---|---|
| Take cover | In a fight, below 40% health or reloading | Withdraws to the nearest reachable spot the enemy cannot see, still firing, and crouches if only crouching hides it. Holds 3 s, or heals there |
| Engage | An enemy is in sight | Reacts after 0.6 s, aims with an error that shrinks while it tracks, fires in bursts, closes in beyond 25 m, backs off within 7 m, and strafes in between |
| Heal | Below 65% health with a medkit, and no enemy in sight for 2 s | Uses the medkit |
| Loot | A useful pickup within 40 m (armour while not full, ammo with room, a weapon for an empty slot, a medkit) and no gunfire heard | Walks to it. A pickup it cannot reach is ignored for 12 s |
| Roam | Always | Goes to look where gunfire came from. After 15 s with no enemy seen, heard or felt, heads for the area (within 15 m) of the nearest enemy, so the last few always meet. Otherwise goes anywhere reachable, drifting toward the middle |

**Pressure on players** (`UIronveilSettings::BotPressure`, so a player is never mobbed while the game is play-tested):

- **Attack slots.** A bot claims one of a human's attack slots before it targets, hunts or follows the sound of that player's shots (`UIronveilBotAttackSlots`, a server world subsystem). One slot is open; a second opens once the first attacker has fought for 15 s (`SecondAttackerDelay`), or for a bot the player shot in the last 6 s. Never more than 2 (`MaxAttackersPerHuman`). After an attacker gives its slot back (target lost for 10 s, dead, or switched to another target) the player gets 4 s before the next (`AttackerCooldown`). A hunt toward a player whose slots fill up is called off. Bots fighting bots have no limit.
- **Damage.** Bots' hits on humans do 20% of the weapon's damage (`DamageToHumansScale`, applied by `AIronveilGameMode::ScaleDamage` in the damage pipeline, before armour): 4 per rifle body hit.

**Movement** follows the navmesh where the map has one (L_Arena). Strafe and retreat points are projected onto it, every move keeps the target in focus, and a move that makes no progress for 2.5 s is given up and logged (`stuck at`). On a map without a navmesh (the test range) bots hold their ground, sweep their view and side-step, as before.

Tuning is config-driven: `[/Script/Ironveil.IronveilBotController]` in `DefaultGame.ini`.

### World

- The **arena** `/Game/Maps/L_Arena` is the match map (`MatchMap`). The `IronveilArena` commandlet builds it from Template_Default's sun, sky, clouds and fog:
  - A 160 m square field inside a 6 m wall.
  - In the middle, a walled courtyard with a gate on each side, framed by orange posts, around a 3 m tower with a ramp and a parapet.
  - In each quarter, a building with doorways on three sides and a flat roof, reached by a ramp up the outer wall, with crates on the roof.
  - Team bases behind broken walls (with orange tops) at the west and east ends, crates and low walls mirrored over the open ground, and orange-capped crate stacks in the corners.
  - Spawns: `FFA` (16, in a ring near the edge, each behind its own low wall), `TeamA` and `TeamB` (8 each, behind the team walls), `Player` (2) and `Bot` (6).
  - 32 pickups that come back after 25 s: weapons, ammo, armour and medkits, including armour on the tower and on every roof.
  - The boxes live in one `AIronveilBlockoutGeometry`, with one instanced mesh per look (ground, walls, cover, buildings, accents), saved with the map. Select the actor in the editor and edit `Boxes` to change the layout by hand.
  - The navmesh is built by the commandlet and saved with the map. The commandlet then checks that bots can walk from the west end to the east end, onto the tower, and into and onto every building, and fails if any path is missing.
- The **test range** is generated by `ATestRangeBlockout`, which places instanced boxes from an editable layout. The layout includes a spawn area, a field with cover, a two-storey building with stairs, a ramped platform, and an enemy compound with a tower. The actor also spawns tagged `PlayerStart`s and training targets:
  - `Player` (2) and `Bot` (6) for co-op
  - `TeamA` and `TeamB` (8 each, at opposite ends) for Teams
  - `FFA` (16, spread over the range and facing the middle) for free-for-all
- **Known limit:** the range is open, so free-for-all opens in a crossfire: about ten of sixteen are eliminated in the first five seconds. In Teams the two ends are about 80 m apart, beyond the bots' 60 m sight, and without a navmesh the bots cannot cross, so a Teams match on it ends at the time limit. The arena puts spawns behind cover, and its bots move and hunt.
- **`UBlockoutWorldSubsystem`** spawns the blockout only in maps listed in **Project Settings › Game › Ironveil › Blockout Maps**. Each machine generates the geometry locally, and the geometry is not replicated. Every copy has the same fixed name and is marked net-addressable. Character movement needs that: corrections for a player standing on the geometry are sent relative to it, and without a shared name the client could not resolve them and ignored them.
- **Replacing it:** Author a real map with `PlayerStart`s tagged for the modes it supports (`Player` and `Bot`, `TeamA` and `TeamB`, `FFA`), set it as `MatchMap`, and remove it from `BlockoutMaps`. The game mode works the same way, because it only knows about tagged spawn points. A large battle-royale map would use World Partition with the same spawn contract.
- **`ATrainingTarget`** is a static dummy that reuses `UHealthComponent` and supports headshots. It is not a match participant.

**The Bengal Delta** `/Game/Maps/L_BengalDelta` is the battle-royale map (the spec, approved by the user, is `Local/Design/Bengal_Delta_Map_Spec.md`; on 2026-11-07 it was rebuilt as a compact round island). The `IronveilMap` commandlet generates it in about 30 s; apart from the photographs below, nothing is imported or bought.
- **Size and layout** (`IronveilMapLayout`): a roughly round island about 1.2 km across in the sea (about 1.1 km² of land inside the 1.5 km square the heightfield covers), sized for 16 players: every place is a short run from the next, with room between them to move and fight, and the middle can be reached under cover from every side. High mountains run down the east coast, the fort on their saddle and a quarry in their southern flank; a small island (about 580 by 150 m) lies off the west coast, cut off by a deep river crossed by two bridges. The abandoned palace stands on raised concrete ground in the exact middle, Old Town east of it; the village, the cantonment and the tea estate lie along the north; the brick fields, the Sundarbans' mangroves, the ship-breaking yard and the port along the south; the resort and the lighthouse on the island. Footprints fit their use: 155 m of quay at the port, a 150 by 130 m palace compound, one kiln's working yard at the brick fields, about 200 by 125 m of mangroves, a few hectares of tea round the factory and the manor, and no field of repeated objects anywhere. Each place's builder, and the ground made for it (its levelled area, ponds and hills), is written in its own design's coordinates and moved onto the map whole by its shift (`FIronveilMapGeography::FScopedShift`; while one is in force every lookup taking map metres takes the place's own), so streets and buildings keep their sizes.
- **Land and water** (`IronveilMapGeography`): a heightfield at 3.125 m over the 1.5 km square and a 500 m margin, from functions:
  - the coast: a closed curve through about 40 points (`CoastPoints`, a Catmull-Rom loop, a little ragged except along the quay) and a 2.5 m grid of signed distances to it, from which the land rises from about 0.6 m at the shore to 7 m some 200 m inland;
  - never flat: rolling country everywhere outside the places' level ground, the river's banks, the shore, the swamp and the paddies (swells and hollows 300 to 400 m across with smaller rises on them and unevenness underfoot, `ReliefWeight`), single low rises (by the crash site, south of Old Town, the radio mast's hill, on the island), the tea estate's hills (up to 26 m), the village in a shallow hollow; each place's ground is levelled at the land's own height there (some tilted a little), so every place stands a little higher or lower than the next;
  - the mountains: a ridge of peaks and saddles along the east coast (up to 130 m, the fort's saddle 30 m) falling steeply east into the sea and west over long walkable foothills (`Ridge`; the two profiles blend over 40 m, so the land never steps where they meet), bare rock at the tops;
  - the palace's raised ground: a flat top 6.5 m above the land round it, with gentle flanks;
  - the river (`RiverCenterX`, `RiverHalfWidth`): about 42 m wide, wider at its two mouths, a wader's chest deep in the middle, between banks about 6.5 m high on both sides (the land rises toward it). The banks (`RiverBankHeight`) are never one long wall: a strip of mud at the water, a lower bank up to a terrace or ledge 2.5 to 6 m up (somewhere to stand and fight from halfway), then the upper bank; stretches where it all comes down gently (ways down to the water), short stretches of bare rock bluff and hummocks, each side changing along the river on its own. Boulders on the ledges, the bank tops and the water's edge, and driftwood, give cover there (`IronveilMapRiver::BuildBanks`). Every walkable stretch is under about 37 degrees, and no point on the river is more than 20 m from a way up its bank;
  - the Sundarbans' channels, the village ponds and the brick fields' flooded clay pit cut in with banks as long as their depth needs to stay walkable, and the sea: beaches shelving into knee-deep water for 30 m everywhere, a tidal flat at the ship-breaking yard, low mud in the mangroves, rock under the mountains, a deep quay at the port.
- **Bridges** (`IronveilMapRiver`): two, each deck spanning from bank top to bank top level with the land: the **Arch Bridge**, a white steel through-arch (24 m rise, hangers, lamps, footpaths with railings, stalled cars) carrying the highway, and the **Old Timber Bridge**, a plank deck on trestle bents with railings, lanterns and a roofed rest in its middle, on stone abutments.
- **Terrain:** 225 static mesh tiles of 100 m (four LODs, skirts hiding the cracks between LODs, exact collision) and 16 surrounding 500 m tiles without collision. `M_BD_Terrain` blends photographed grass with patches of moss, gravel-and-earth dirt, slate where the ground is steeper than about 33°, and drawn mud, sand and paddy, by the vertex colours and the slope, with normal maps for the grass, dirt and rock (the tiles' UVs and tangents run along world X and Y for them). It reads eleven textures, inside phones' limit with the renderer's own.
- **Photographs** (`IronveilMapPhotos`): grass, moss, gravel, slate, old brick, poured and weathered concrete, pine and steel from Epic's Starter Content, scaled to 1024 (512 for normal maps and steel) and saved in `Art/Photo`. The commandlet reads them from `-StarterContent=<the Starter Content's Content folder>` (it ships with the engine's source, under `Samples/StarterContent/Content`), or uses the copies already in the project when it is not on the machine, so the map regenerates the same anywhere.
- **Water:** one translucent surface at Z = 0 out to the horizon (`M_BD_Water`: muddy in the river, blue-green at sea, by a mask). The river is waist to chest deep: `UIronveilCharacterMovementComponent` halves speed, stops sprinting and gets the character up from prone while the feet are more than 30 cm under the map's water level (`AIronveilMapInfo`). It needs no network message: the water is part of the map on every machine.
- **Art** (`IronveilMapArt`): tiling textures drawn per pixel in code, and `M_BD_Surface` (a pattern projected in world space along each face's main axis, so a box of any size shows bricks, plaster, tin, rust or container ribs at their real size, tinted per look by instances; brick, concrete, wood, steel and rock are photographs, plaster, tin, ship rust and container ribs are drawn; an off-white timber for window trims and a pale paving for the palace). Generated meshes: rocks, ship hulls (one cut open), a kiln chimney, a beach umbrella, a wedge (shed roofs' gable ends) and a curved end wall for the Quonset huts.
- **Plants** (`IronveilMapTrees.cpp`; the ground cover in `IronveilMapFoliage`): tall trees, as a battle royale needs them (clear trunks to see and shoot under, crowns well above the roofs): three big designs, each grown and young (mango about 16 and 13 m, rain tree 18 and 14 m, mast tree 20 and 16 m), so neighbours differ; on the island garden trees (cherry in blossom, red maple, a tall layered black pine); two coconut palms (12 and 15 m), bamboo clumps, mangroves on prop roots and two bushes. They are built the way production foliage is:
  - **Structure first** (`GrowTree`): a trunk with a root flare in lobes and an uneven section, then limbs, branches and twigs, each a continuous tapering tube along a curve (UVs a whole number of times round, square along it; tangents for the normal map), every child starting inside its parent with a swollen collar. Branches are aimed into the species' crown envelope (a mango's dome, a rain tree's flat-bottomed umbrella, a mast tree's tapering column, the pine's layered cone), so the silhouette comes from the branching.
  - **Leaves as cluster cards**: `T_BD_LeafAtlas` (2048 square) holds one painted spray per species in a 4 x 4 grid (mango rosettes with a bronze flush, bipinnate rain-tree shoots, hanging mast-tree branchlets of wavy leaves, black-pine needle brushes, mangrove leaf pairs with propagules, cherry blossom, maple leaves, hanging bamboo fans, a bush and a flowering ixora) and the palm frond along the bottom row; each spray's twig starts at the card's anchor, it is lit as one clump from above and graded toward olive. Cards are cut to each spray's eight-sided hull (less clear area to shade, which matters most on phones), spread evenly over the envelope (by height for a tall column, over flat pads for the pine), each anchored to its nearest leafy branch, facing out of the crown's surface and growing along it, cupped and folded, with normals rounded over the crown and tipped to the sky. `M_BD_Leaves` is masked, two-sided and uses the two-sided foliage shading model (sunlight through the leaves, so a crown's shaded side is never black; supported on phones), with little specular so leaves seen at a glancing angle do not mirror the sky.
  - **Bark as PBR**: `T_BD_Bark<Type>` (roughness in the alpha) and `_N` for fissured ridges (mango, rain tree, mangrove: two layers of wandering furrows interlacing, cracked across into long plates), black pine's plates, smooth bark with lenticels (cherry, maple, mast tree), a palm's ring scars and bamboo nodes; `MI_BD_Bark<Type>` instances of `M_BD_Bark`.
  - **Three LODs from one skeleton** (the shape never changes when they switch): full detail (about 1,500 to 5,800 triangles); 40 % of the cards, larger, and simpler stems; about two dozen large cards over the trunk and main limbs (under 500). Trees sway in one wind; bushes stand still (a bush that moved as the player passed read as wrong). `IronveilMapFoliage::CrownRadius` gives each kind's reach, kept clear of buildings when trees are placed, and the house catalog has a row of every plant for pictures.
- **Ground cover** (`AIronveilGroundCover`, run time): short grass, tall grass with seed heads, flowers and reeds, scattered round the camera rather than stored: the map stores the ground's height and a four-channel cover map over the playable square at 3.125 m (about 2.4 MB), and each kind is scattered from a lattice fixed in the world (the same clumps come back to the same spots) within its distance (35 m grass, 50 m tall grass, 30 m flowers, 55 m reeds), rebuilt one kind a frame as the camera moves on. The clumps are opaque geometry blades (no cut-out overdraw), sway, and `M_BD_Grass` presses them into the ground over the last stretch so the ring's edge never shows. The cover map keeps grass off the roads, the paving of Old Town, the port, the palace and the quarry floor, building footprints and water, puts tall grass in meadow patches away from the towns, flowers in drifts, young rice in the paddies and reeds on the river and pond banks. Purely visual: no collision, no shadows, nothing on a dedicated server. `ironveil.GroundCover 0` turns it off; `ironveil.GroundCoverDensity` and `ironveil.GroundCoverDistance` scale it (0.6 and 0.75 by default on phones).
- **Roads** (`FIronveilMapGeography::BuildRoads`, meshes by `IronveilMapPlaces::BuildRoadMeshes`), as the delta builds them:
  - one **highway**, 8 m with white edge lines and a 3 m centre dash every 9 m (`M_BD_RoadPaved`): the trunk road the evacuation took, from the Arch Bridge past the market, along the palace's north side and down Old Town's main street to the port's west gate;
  - narrow unmarked **local roads**, 5 to 6 m of older, greyer asphalt with worn wheel tracks and ragged crumbling edges (`M_BD_RoadLocal`): the south road over the Old Timber Bridge past the brick fields and the palace's south gate to the highway; the palace's two approaches; the village road; the clinic road up the tea hills to the manor; the cantonment's avenue; the village's road east to the clinic road; the island's road; the fort road up to the saddle; the ship-breaking yard's road; the quarry road from the port's east gate;
  - Old Town's **streets**, 4 to 5 m lanes: a ring round its blocks and the lanes between them;
  - 3 to 3.5 m **earth tracks** with ruts, puddles and grass down the middle (`M_BD_RoadTrack`) to every farm, ghat, para, yard, the forest office, the rice mill and the lighthouse.

  **Road profiles and ground** (`MatchJunctionHeights`, `BuildHeights`, checked by the road check in `BuildRoadMeshes`):
    - The land under a road is smoothed by distance (a bell about 15 m wide).
    - Each road's profile is faired in right-of-way order. It is pinned where it lies on, or (the more nearly the two run side by side) within a 5 m shared shoulder of, a road with right of way over it, and at an end on a pad or a bridge's ramp. The difference at each pin is spread evenly to the next. Kinks are relaxed out and the grade is held to 15% (tracks 20%) where the pins leave room. The wedge between two roads meeting at a narrow angle is therefore level, never a step.
    - The ground is levelled 9 cm under a road to 4.5 m beyond its edge (so no terrain triangle under the road or its verges is left out). It returns to the land over a bank at least 2.5 m wide for every metre of cut or fill (6.5 m at the least), never a cliff. A river bank, a pond or the shore never cuts under a road or its shoulders.
    - The verges dip 34 cm, deep enough to stay under the ground where the terrain's 3.1 m triangles cut across a change of grade.
    - Roads collide: players, bots, vehicles, checkpoints and pickups stand on the asphalt (`FIronveilMapGeography::GroundAt` gives a road's surface on its tarmac).
    - The road check samples every vertex of every road, and points between them, against the terrain. It logs ground showing through, a verge clear of the ground, a grade over 22% and a sudden change of grade. It ends with 0, 0, 0 and four grade breaks of 13 to 18% where farm tracks leave a road or crest a rise, pictured and natural.
    - Every road is walked end to end by the walk check, in stretches round what stands on it on purpose (`FIronveilMapKit::AddRoadObstacle`: abandoned traffic, the checkpoints, a gate's boom, Old Town's cars parked at the kerb), stopping 3 m short of a yard's gate. Nothing else stands on a road: the fuel station's tanker and bus and the rickshaws find the nearest spot clear of every road, haystacks keep off the farm tracks, and pieces set on open ground are checked over their whole footprint, not only at the corners.
    - The dirt tracks' rut puddles are damp mud rather than mirrors.
  Every road finishes at something (`FRoad::EEnd`, counted in the log): it ends on another road, flaring into its edge with a curb of 2 to 5 m (32 ends); runs on into a narrower one, tarmac becoming a lane (8); widens over 25 m to a bridge's deck between its parapets (4); or stops square at the edge of the apron, forecourt, landing or yard laid by the place it serves, its last 12 m easing to the levelled ground's own height so it never ends raised over a place on a slope (24); none is left ending in the open. Corners are rounded (a curve of 2.5 times the width, 9 m in town). A road that ends on another is narrower than it and gives way: where the two meet or cross it takes the other's height and blends back to its own over 25 m (`MatchJunctionHeights`), its ribbon is left out where it lies on the other's tarmac, so one surface and one set of markings shows. At a junction everything meets edge to edge (`BuildRoadMeshes`, `JunctionSurface`): within 6 m of the road with right of way (4 m for a track) every vertex of the one giving way eases to that road's surface where it actually is (it may slope along, or across the mouth), a few millimetres under it at its edge, and the ground under the mouth eases the same way, so no lip, step or shadow line shows; the road with right of way has rows every 0.75 m across each mouth and leaves out its verge where the other's tarmac lies, its texture starting inside its crumbled edge there (a highway keeps its edge line), so no strip of verge shows across the mouth; where two paved roads meet at a narrow angle, the one giving way widens on that side to close the sliver of ground between them. `LogRoadEnds` logs every end (kind, place, heading, width, the road it joins, height) for checking each one with pictures. The markings come from the roads' own UVs (across, and along in full precision), not from placed boxes. A road meets a bridge square to it, the last stretch straight along the deck.
- **Grade:** an unbound post-process volume adds a touch of contrast, a slightly warm white balance, a soft vignette and an exposure bias of -0.25.
- **Places** (`IronveilMapPlaces`, built with `FIronveilMapKit`): every part is a scaled cube, cylinder, wedge or generated mesh, gathered into instanced mesh components per 200 m cell and look (about 34,000 instances in about 1,700 components), drawn out to 650 m (buildings), 320 m (trees), 180 m (props) or 110 m (bushes and clutter).
  - A building generator makes plinths (or a podium), walls with doors and windows, floor bands, floors with a stair core, ceilings, flat roofs with parapets, water tanks and stair houses, or gable and shed roofs, plus furniture and loot. Most homes come from the house library (twelve European designs of one to three floors, the manor at most once), so a place reads as a few distinct houses rather than a grid of blocks.
  - **Floor plans** (`IronveilMapKitDetail::PlanFloors`; the research and rules are in `Local/Design/House_Architecture_Spec.md`). Rooms are planned first; the windows, inner walls, doorways, furniture and loot follow from them. `FBuildingSpec::EPlan` sets the kind of plan and `EUse` what the rooms are for:
    - **Central hall** (the family house, the villa): the front door on the line of the hall and the stair; the living room at the front with the study behind it, the dining room across the hall with the kitchen behind it; bedrooms above.
    - **Side hall** (the semi, the terrace, the townhouse): the stair along the party wall with the hall beside it, the front room and the kitchen off the hall.
    - **Great hall** (the manor, the palace): a hall two fifths of the width, open through every floor with galleries round its void; reception rooms either side below, suites above.
    - **Great room** (the barn conversion): living, dining and kitchen in one room below, bedrooms off a landing above.
    - **Corridor** (flats, the hotel, schools, offices): rooms either side of a corridor from the stair hall. Flats have a living room and bedroom to the front, kitchen and bath behind; the hotel has a lounge, restaurant, shop, kitchen, offices and store below and guest rooms above.
    - **Open** (warehouses, barns, stores, prayer halls): one room a floor, with shelves, or bare.
    - **Cottage** (one storey, under 10 m): the living room across the front, a kitchen, a bath and a bedroom behind it; an annex has only the bath and the bedroom.
    - **Upstairs in a home:**
      - a box room over the front door where the stair leaves the depth for it;
      - a room reached only through a bedroom is its en-suite (a dressing room with the bath behind it, where deep enough), or its dressing room;
      - a bedroom over 6 by 5 m against a side wall becomes a suite, with a dressing room and a bath in its outer half;
      - every floor of bedrooms has a bath.
    - **Fixed sizes and clear ways:** inner walls 12 cm, doorways 1.1 by 2.2 m, corridors 1.8 m. Halls, corridors and galleries carry no furniture.
    - **Doors:** the front door's opening, frame, canopy and steps share one line. A back door opens into the hall, the kitchen or another day room, never a bedroom or a bath, and only onto clear ground.
    - **Checking a plan:** with `-LogCmds="LogIronveilContent Verbose"` the generator logs every plan (`Plan|`, `Plan.Room|`, `Plan.Wall|`, `Plan.Void|` and `Plan.Opening|` lines), for drawing as floor plans.
  - **Windows:** an opening with a lining round its jambs and head (standing a little proud of both faces), a sill board and a head moulding in off-white trim, none of it lying in the wall's face (no flicker). Players vault through them (`UIronveilCharacterMovementComponent`, from a sensible angle and distance, not only square on).
    - **How many:** each room asks for windows on its own stretch of outside wall: one, two over 5.4 m, three over 9 m. A bath gets one small, high window. A hall gets none, except one over the front door on the floors above. A room the front door opens into lights the wall either side of the door.
    - **Lined up:** the first floor of rooms (over a shop, the floor above it) sets the bays, and every floor above puts its windows in them, so windows stand over one another however the rooms are divided.
    - **Facing a neighbour:** none looks into another building a metre or two away. The podium or landing a building stands on doesn't count.
  - **Walkable by construction.** Every size comes from the player's capsule (34 cm round, 176 cm tall, steps up to 45 cm, slopes to about 45 degrees):
    - **Stair cores** (`IronveilMapKitDetail::FStairCore`): never one straight flight from floor to floor. Two flights side by side, each 1.8 m wide (two players abreast, or passing each other) and half a storey (19 cm risers, 28 cm treads), the first from the core's open front toward the back wall, a half landing across the back as deep as a flight is wide (with a small window), the second back to the front, a wall between the flights and walls down both sides: a dog-leg stair against the back wall in the middle of the building, away from the corners and the doors, with 2 m of clear floor in front of it on every storey (room for two to turn from one flight to the next), never closer than 1.2 m to a side wall, a cupboard under it on the ground floor, a railing across the top storey's open side, no window within 2.2 m of where it arrives, and windows beside it on the back wall for climbing in a fight. On a flat roof it rises into a stair house with its door at the arrival; under a pitched roof the top floor has a ceiling.
    - **Stairs** elsewhere (`IronveilMapBuild::Stairs`): straight flights at least 1.8 m wide (the bazaar's, the fort's, the hulls', the lifeguard towers' and the walkways' steps), of 20 cm risers and 28 cm treads with a railing (posts, a top and a middle rail, and an unseen panel that holds players but lets shots and the camera through: `EMapCollision::Railing`) on every open side, following the pitch.
    - **Doors** (`IronveilMapBuild::DoorSteps`): steps of 18 cm risers from the ground in front of every door, porch or veranda up to the floor (railed when they rise over 90 cm, the rails flanking the way in), on a footing so they never stand clear of falling ground: houses, sheds, bunkers, towers.
    - **Before each door** (`FBuildingSpec::EFrontage`, `IronveilMapKitDetail::LayFrontage`): each design lays the ground at the foot of its steps as that kind of house would have it, never one road for all.
      - **What is laid:** a landing a little wider than the steps (most homes, and every back door); a garden path out through the gap in a front garden's wall (the cottage and the family house); or a forecourt centred on the door with a stone kerb, the road that serves it ending just under its front edge (the tea manor's cobbled court, 20 by 12 m, and the police post's concrete apron, 13 by 8 m).
      - **Meeting a road:** where a street, lane or track passes within about 6 m in front (Old Town's streets, the forest office's and the tea factory's tracks), the landing or path runs straight out on to it and meets its surface 1 cm under (`FIronveilMapGeography::RoadSurfaceAt`), stopping short of anything in the way. No road is drawn to a house just to reach its door.
      - **Height:** the paving follows the ground's fall and reaches below it at every edge, so it never floats. It stands at most 3 cm proud (a forecourt 9 cm, its kerb 2 cm more), well under the 20 cm a kerb may rise, so no step or vault prompt appears on a doorstep. It is left out where the ground in front is as high as the floor, and kept to a landing where a road climbs so steeply that it would reach into the door's clear space.
      - **Look:** each design has its own material (cut stone, old brick, red brick, cobbles, concrete), and its ground is reserved, so nothing grows or stands on it. The generator logs every forecourt and every path that reaches a road, for checking each one with pictures.
    - **Kept clear** (`FIronveilMapKit::KeepClear`, `AuditKeepClear`): every door and window records the space in front of it (2 m out, past any steps, head high), the ground before each door is reserved, furniture is set against walls away from windows and doors, and the generator logs anything solid standing in such a space (none).
    - **Stair towers**: flights 1.8 m wide, the tower as big as they need, railings along every flight's inner edge (they meet at each landing's corner) and round the lookout's well.
    - **One-offs**: the bazaar's stair stands between its rows of columns, railed both sides, with the roof open only over its upper steps and railed round; the fort's stairs have a brick parapet on their open side and a landing at the top where the wall-walk's lip is open, and the wall-walk's outer edge is a breastwork with merlons; the cut-open hulls stand upright with their floor just over the mud and their stair clear of the end bulkhead, landing on the half deck, whose open edge is railed; raised walkways have railings both sides (open where walkways join); jetties have steps up from a low bank; ghat steps (18 cm risers, 40 cm treads) follow the bank down into the water; the port's quay has a kerb and a players-only edge over its 4 m deep basin.
    - **Balconies** (`FBuildingSpec::bBalconies`, `UpperDoors`): every balcony has a door from the room behind it, from the floor itself (no sill, no step, no jump), its slab level with the floor inside and the wall under the door, and the floor band stopping either side of the threshold. They take turns along the front, the first on the side away from the front door, so none is ever over another (the townhouse has one, on its middle floor in the middle of the front). The manor's and the palace's portico roofs are balconies off their top floors through a door over the portico, level with that floor (the palace's roof was lowered 50 cm to meet it). The walk check walks out on to every one.
    - **Neighbours**: a building against another (pairs, terraces, wings, a lean-to) stops its roof flush over the shared wall and has no windows in it (`FBuildingSpec::bFlushLeft`/`bFlushRight`).
    - **Boundaries**: about ten homes have a wall round their yard or garden (the five farmsteads and front gardens), every one with gaps on several sides; the cantonment's fence, the port's fence, the palace's compound wall and the fort's walls (breached in three places) can all be entered from more than one side.
    - **Routes** (`FIronveilMapKit::Route`, stored as `AIronveilMapInfo::WalkRoutes`): every staircase and entrance of every building (out in the street, in at the door, up every flight to the top floor or out of the stair house on to the roof, and each climb from one floor to the next on its own for walking two abreast), the towers, bridges, walkways, jetties, ghats, checkpoint chicanes, garden gates and about 50 ways out of the river, ponds and sea (up the river's high banks where they are walkable). The commandlet also logs ground too steep to walk up and water over a chest deep inside the sea barrier.
  - **The story** (`IronveilMapStory`): a cyclone's surge came in from the sea, the delta was evacuated and the army held the roads, and the map shows it.
    - A coaster lies heeled over inland of the south beach between the ship-breaking yard and the port, a plank up its side to the best loot on its deck, its containers spilled round it.
    - A relief helicopter came down in the fields north of the palace: on its side, its tail broken off, its rotor and crates thrown about.
    - The south of Old Town took the surge: a southern lot can be a ruin (broken walls at uneven heights, a fallen floor, rubble), and its square keeps a clock tower stopped at ten past four.
    - The evacuation's traffic stands abandoned on the highway past the palace, on the south road and toward Old Town; power poles stand every 60 m along the roads, clear of every road and of the space before every door and window (a leaning one stands upright where its top would reach into one), one in five leaning and some down, always away from the road and only where there is open ground to lie on; fishing boats lie stranded in the fields.
    - Army checkpoints (a chicane of concrete barriers, sandbag posts and a booth) hold one end of each bridge, on the straight just off the deck, and the highway east of the palace; a relief camp of five tents (blue and yellow tarps, a white one, an army tent, each its own size and turn) stands between the river and the palace.
    - Landmarks to name every part of the map by: the red and white lighthouse on the island's point, the 48 m radio mast on its hill by the north coast, the village water tower and the clock tower. Each has its name on the map.
    - Open ground gets cover, one chance a 46 m square where nothing stands within 14 m and about a fifth taken: outcrops on slopes and hills, wrecked cars and sandbag nests by the roads, broken brick walls, pump houses, haystacks and fallen trees in the fields.
  - **New places** (2026-11-07):
    - the **palace** (`IronveilMapPalace`, the middle): its whole compound paved in concrete slabs on its raised ground (no earth), a waist-high stone wall broken open on every side with gate piers at the north and south gates, the three-floor palace on a podium with stairs on four sides, a balustrade, a portico with a balcony over it, a pediment and cupolas; the forecourt's dry fountain, planters, lamps and cars, statues (two fallen), a broken pergola, a lorry, sandbags at the south gate; three staff quarters, the kitchens, two gatehouses and the palace's three-bay garage (a side door at the empty bay's end);
    - **Blossom Bay** (`IronveilMapResort`, the island's west beach): a three-floor hotel facing the sunset, four cottages on decks, the drained pool on its raised deck, the beach bar, the lifeguard tower, a jetty, beach umbrellas and loungers in loose groups, a Japanese garden with a pavilion and stone lanterns, cherries, maples and black pines round it;
    - the **quarry** (`IronveilMapQuarry`, the mountains' southern flank): a level floor cut 20 m under its rock face, a haul ramp up the face, a crusher with its gravel heaps, cut blocks for cover, an excavator, a truck and the site office.
  - The rest: the village (three paras of three homes of different designs round their yards, each with a tube well, a haystack and a grove, the haat under a great rain tree, the school and the mosque, ponds), the cantonment (a compact base: a fence with gaps, a boom and a sentry box at its east and north gates, the avenue lined with rain trees from the east gate to the parade ground and its saluting dais; north of it two barracks of different ages, the mess, the headquarters, the quarter guard and the armoury; south of it the hangar, the motor pool, the helipad, the supply depot and a bunker; officers' houses in the north-west corner; a tower at each corner), the brick fields (one bull's-trench kiln with its chimney, stacks of fired bricks by its arches, a truck being loaded, the flooded clay pit, the workers' three huts, two open work sheds and the two-floor tailoring workshop), the Sundarbans (a patch of mangroves with winding channels, walkways on stilts, a 15 m tower and the forest office), the tea estate (the old tea grown out into loose clumps between shade trees round the factory and the hilltop manor, three workers' homes), Old Town (about 25 houses fronting its lanes on both sides of each block, closest in the middle, more gardens and empty lots toward the ring, a few ruins in the south; the clock tower square, the town mosque with two minarets, the covered bazaar), the fort (on the mountains' saddle: walls with a wall-walk breached on three sides, towers and gate, a cobbled forecourt with two old cannons where the road ends; inside, a garden with cobbled walks, hedges, shade trees and a well, the hall, a domed tomb, a three-domed mosque and the ruins of two barracks), the ship-breaking yard (three beached hulls, two cut open with stairs inside, scrap, two winch sheds and the loading apron) and the port (a wire fence with gaps round its landward sides, a boom and a sentry box at each road gate, about 240 containers stacked one to three high in four columns of blocks with 6 m lanes, the lanes from the gates to the quay kept open, two cranes, the warehouse, the office and fuel tanks).
  - The compounds between the places (`IronveilMapCompounds`), each on a road or track and on its own levelled ground, farmyards and landings trodden bare: the market by the Arch Bridge (fuel station, stalls, bus stop), five farmsteads (two by their small paddies), the rice mill with its ghat and the island's ghat, the fishing hamlet on the north-east shore, the clinic, the police post on the fort road, the launch ghat (landing, steps, pontoon, a moored river launch, ticket office, tea stall) and the ship-breaking yard's loading apron.
  - **Trees laid out for play** (`BuildFoliage`, `FIronveilMapKit::HasRoomForTree`): about 1,200 trees, palms and mangroves, and about 600 bushes and rocks, by region.
    - Woods are copses of three to six trees whose crowns meet, on about a quarter of a wood's ground (a noise at about 32 m), with open ground between them holding a lone tree or a bush. That leaves cover to fight from, sight lines, and ground to cross under fire, never one wall of leaves.
    - The Sundarbans' mangroves stand in thickets on about half the mud, with open flats and channels between.
    - Every tree any code plants is recorded by the kit (every mesh culled as a tree), and no new one may stand closer to another than 7.5 m trunk to trunk (5 m inside a mangrove thicket), or 0.65 of their two crowns' reach for big crowns. Roadside rows, homestead groves and the palace's wild gardens (clumps of one or two trees) keep the same distance.
    - Fewer overlapping leaf cards also keeps phones fast.
  - Spawns and pickups: for every mode (`FFA`, `TeamA`/`TeamB`, `Player`/`Bot`; the 22 free-for-all ones one to a 200 m square, at least 130 m apart, so nobody starts beside an enemy); about 630 pickups chosen by the kind of place and its tier (`ELootTheme` in `FIronveilMapKit::Loot`: homes keep pistols, shotguns, bandages and light gear; shops a bit of everything; the brick fields, factories and the ship-breaking yard shotguns, frags and incendiaries; the cantonment and the fort rifles, scopes and heavy armour; the relief camp mostly healing; the port's containers and warehouse ammunition, backpacks and attachments; the stranded ship's deck the rare things; every weapon with a box of its rounds; respawning after 90 s in the elimination modes); invisible walls 32 m out to sea all round (at the quay's edge there).
- **Map picture:** a 2048-pixel top-down map drawn by the commandlet over the 1.3 km square round the island (`IronveilMapLayout::ViewMin`, `ViewSize`; relief shading and 5 m contour lines, every fifth one stronger, water, roads, every footprint, trees), stored on `AIronveilMapInfo` with the place names and that square's corner and size, for the HUD's minimap and full map. A PNG copy is written to `Saved/BengalDelta_Map.png`.
- **Navmesh:** built over the whole map in about 7 s; the commandlet checks paths from the brick fields to Old Town, from the village to the cantonment, from Old Town to the port and from the resort over the Arch Bridge to the palace. `-NoNavigation` skips it for quick layout checks.
- `ironveil.ViewFrom <X> <Y> <Z> <pitch> <yaw>` (test builds only) looks through a still camera there, for pictures of a map; it keeps screenshots working, unlike the debug camera. `ironveil.GoTo <X> <Y> [<yaw>]` stands the player on the ground there (single player), and `ironveil.AimAt [head|body]` puts the crosshair on the nearest living enemy's head or chest.
- **Map checks** (test builds only): `ironveil.WalkRoutes [<names split by +>|*] [<first> <count>] [quit] [shots=<folder>] [pics] [pair|pass]` walks the player along the map's routes with real movement (no teleporting between points), each there and back (`pair`: a second player of the same class, driven by an AI controller, walks beside them 80 cm apart; `pass`: it walks the same route the other way, so the two pass each other on the stairs; each keeps 40 cm right of the route), and logs every route it cannot finish with where the player stood, the point it could not reach and what blocked it, with a picture (`pics`: a picture at every point). `ironveil.AuditMap` logs every solid box standing on the ground with a corner in the air, every pickup inside something or over nothing, and every blocked spawn point.

### UI

`AIronveilHUD` builds the in-match HUD and the match overlay (lobby and countdown, menu, results), and decides the input mode. `AFrontendHUD` builds the main menu, the lobby (below).

**The lobby** (`UI/MainMenuWidget` over `L_Lobby`, the game's startup map and `FrontendMap`): the battle-royale home screen laid round the hero on a 3D stage. Sections not built yet answer with a short "Coming Soon" note (`ELobbyFeature`), never an empty screen.
- **Scene:** `L_Lobby` is generated by the `IronveilMap` commandlet from the Bengal Delta's art: a round wooden stage on a beach at golden hour. Everything else is added at runtime, so the generated map stays the commandlet's:
  - `ALobbyHero` (`Characters/LobbyHero`) stands at the target point tagged `LobbyHero`: the mannequin in the friendly colour, unarmed, the rifle slung across the back where a match carries it. A drag turns it left and right, at most half a turn either way, smoothed, with a fling that slows to a stop.
  - `ULobbyHeroAnimInstance` evaluates it without an animation graph: the idle, and emotes blended in and out on top. Spar chains the unarmed combo clips; Wave, Salute and Cheer pose the arms from the idle with two-bone IK, a lifted collarbone, an aimed hand and curled fingers, reading every direction from the skeleton.
  - `ALobbyBackdrop` (`World/LobbyBackdrop`) hides the beach's holiday props (umbrellas, loungers, the pleasure boat), adds cool and warm rim lights behind the hero (low specular, so they shape the outline without flaring white on phones) and a thicker haze, and gives the camera its lens: a focus region from the hero to 4.5 m behind with no near blur, so the hero and the stage under them stay sharp, the background softening over the next 9 m (cinematic on PC, high-quality gaussian on phones); no motion blur, so emotes stay crisp; low bloom and a grade.
  - `AFrontendHUD` frames the hero in the middle at a fixed vertical field of view, from the direction of the point tagged `LobbyCamera`, low and looking a little up, with a slow drift. On a map without the two points it circles a camera instead.
- **Screen:** top: the player's card (callsign: the PC's user name, or "Operator NNNN" from the device's login id on phones; rank, level, experience), the sections (Play; Armory, Operators, Store and Veil Pass are coming soon), the currencies, and Inbox, Friends, Settings and Quit (with a confirmation). Left: the event carousel (three slides, real clocks: the week's event ends Monday at midnight, the season with the quarter), the daily operations (resetting at local midnight), the Veil Pass and the Field Manual (the controls for keyboard or touch). Right: the match card (the map's picture, Solo / Teams / Co-op side by side, Change opens the Select Mode panel with the maps, the modes and the modes still to come) and Start. Bottom left: the squad's slots. The profile, currency and pass numbers are a new recruit's, as placeholders until accounts exist (`MainMenuWidget.cpp`).
- **Hero:** the open floor of the screen (`ULobbyStageInput`, under the cards) turns the hero on a horizontal drag; a tap on the hero (its box on screen) opens `ULobbyEmoteWheel`, a fan of emote chips beside them on the tapped side. The hero turns to face the camera to perform.
- **Start** counts down on the button itself (5 s, players filling up, tap again to cancel) while `UIronveilMapPreloader` (`Core/IronveilMapPreloader`, a game-instance subsystem) loads the chosen map in the background, as seamless travel does. It holds the loaded world through `LoadMap`'s garbage collection (marked inactive meanwhile, or `LoadMap` reports it as a leaked world), so the map then opens without the disk load. When both are done the lobby slides away, the view fades, and the map opens with `?Mode=` and `?MatchSize=` (solo, teams) or `?Bots=` (co-op) behind the deploy screen (`UI/IronveilLoadingScreen`: a Slate widget the movie player draws on its own thread while the game thread is busy in `LoadMap`). If the map is still loading when the countdown ends, the button shows Deploying with the load's progress.
- **Test hook:** `ironveil.Lobby turn|fling|tap|emote|start|open|close|soon|mode|deployscreen` drives the screen in development builds.

- **Scoreboard** (`UI/ScoreboardWidget`): every participant's eliminations, status (alive, out, or a placement) and ping, grouped by team or as one ranked list in free-for-all. The local player is outlined. The same widget is the in-match scoreboard, the lobby roster and the results table (the Scoreboard button). `AIronveilHUD::GatherScoreboard` builds the rows from the GameState, at most four times a second.
- **Loot layer** (`UI/LootHUDWidget`, over the touch controls, fed by `AIronveilHUD::GatherLootView`). Items on the ground carry no floating names, as in the mobile battle royales: they lie there as their models. Walking up to them brings the **Nearby** list (beside the fire buttons on a phone, right of the crosshair on PC), up to five rows with "Nearby · 3 of 7" when there are more: a tile with the item's pictogram edged in its tier colour (`IronveilItemPresentation::GetTierColor`: armour, backpacks and scopes by level, everything else by category), the name and count, a detail line from `UI/ItemPresentation` (what a weapon takes, whether ammo or an attachment fits a weapon carried, what is left of armour and whether it beats yours, what healing does), a green "Better" chip for an upgrade, dimmed when nothing carried can use it. Tap a row to take it; it reads Swap when taking it means dropping a carried weapon. The item Interact takes heads the list and carries the key on PC ("E  Take" or "E  Swap"). Toasts at the left say what was just picked up or put on: a card with the pictogram, "+30" and the name, or an Equipped or Ready chip, found by comparing what is carried and worn with the frame before.
- **Weapon cards and gear chips** (`UI/GearWidgets`, the same widgets on PC and the phone). `UWeaponCardWidget`: the magazine count large over "/ reserve", the weapon's silhouette, the calibre and fire mode ("5.56 mm · Auto") or Reloading / Reload / No ammo, the fitted attachments' pictograms, and a row of pips for the rounds in the magazine (white, amber at a quarter, red near empty; filling amber as a reload runs). The card of the weapon in hand is bright; the other is dimmed. `UGearStatusWidget`: a chip each for the helmet and vest (and on PC the bag), its level in its tier colour over a thin durability bar. On PC the health card holds the health number and bar, the heal chip (H, with the pictogram of what it would use and the count) and the gear chips; the ammo card holds the throwable chip (G), the other weapon's line and the card.
- **Inspection panel** (while spectating, bottom centre, 560 px): "Inspecting" with a Teammate or Enemy tag and the place in the list (2 / 4); the name in the team colour and the status (alive, knocked down); health as a bar and a number, or the red knock health while down; the weapon in hand and whether armour is worn, which anyone can see. For a teammate only, the armour bar and a row of supplies (magazine and reserve ammunition, healing, throwables, bag level) from `ClientTeamStatus`; for an enemy, "Supplies and ammunition are not visible". A change of player fades and slides the panel in over 0.3 s while the camera blends. PC shows the Aim / Fire hints; touch gets previous and next buttons either side of the panel, shown when there is more than one player to watch.
- **Match timer:** beside the alive count while the match has a time limit, in red for the last 30 seconds.
- **Shooting feedback** (`UIronveilHUDWidget`, fed by `AIronveilHUD`):
  - **Damage numbers:** every bullet that hits shows its damage where it hit (`FCombatFeedback::HitLocation`, the server's impact point, or over the target for splash damage), red for the head and yellow for the body, the head's figures a fifth larger. A number pops in large, settles, drifts up and fades in 0.9 s; quick shots fan out over five places so each stays readable; a kill's pops largest. Twelve are pooled. They come with the unreliable hit confirmation the hit marker already used, so nothing new crosses the network.
  - **Crosshair:** white, and red while its centre is on a living enemy within the weapon's range (`AIronveilHUD::IsAimOnEnemy`: one trace a frame on the weapon channel, from level with the character as the weapon aims, so nobody between the camera and the player counts; teammates and the dead stay white).
  - **Hit marker:** white ticks for the body, red for the head; a kill's are red and pop larger.
- **Teammate markers** (Teams and co-op): a small triangle in the team colour over every living teammate, with their name within 60 m, drawn on the HUD canvas (`AIronveilHUD::DrawTeammateMarkers`). Teammates stand out at any range, as in battle royales. Free-for-all has none.
- **Map layer** (`UI/MapWidgets`), only on maps with an `AIronveilMapInfo` (the Bengal Delta):
  - **Minimap** in the top right corner, as in the user's reference: the map picture about 320 m across, north up, the player's arrow turned to their heading, teammates as blue dots (held on the edge when beyond it), and the place name in a pill under it. On PC the kill feed moves down under it; on touch the settings, scoreboard and menu buttons stand in a column beside it, and a tap on it opens the full map.
  - **Compass** along the top: headings every 15 degrees (N, NE, E and so on) sliding under a fixed mark, with the heading in degrees. The marks fade out over the last 32 degrees before either end and the dark backing fades out with them, so nothing is cut off at a hard edge. Top centre on touch, under the match timer on PC.
  - **Full map** (`UFullMapWidget`: `M`, holding the gamepad's View button, or a tap on the minimap): the whole picture with an eight by eight grid (A to H, 1 to 8; about 160 m squares on the Bengal Delta), every place's name (long ones on two lines), the player's arrow and teammates, and where the player is ("Village, grid B2"). It covers the match like the bag screen: gameplay input stops, and Close, `M` or the menu key shut it.
  - `AIronveilHUD::GatherMapView` reads the watched pawn (the player, or whoever they spectate), the view's heading, the place they are in (`AIronveilMapInfo::FindPlaceAt`) and their teammates.

Widgets are `UUserWidget` subclasses that build their widget tree in C++ only when no tree exists. A designer-made Widget Blueprint subclass therefore takes over the layout without any code change: it only has to name its widgets like the `BindWidgetOptional` members.

UI only reads gameplay state, through getters, the GameState and the controller's feedback events. It never changes gameplay state directly. Restart and quit go through the controller.

**Look and feel.** A tactical, military look: neutral near-black translucent panels with nearly square corners (`IronveilUIStyle::MakeRoundedBrush` caps every radius at 3 px and turns former pills into plain boxes), off-white text, one desaturated amber accent for what matters now, a muted blue for information and red for danger. Health reads white and turns red when low, cut into four segments on the phone. Touch buttons and the move stick are flat dark octagons with thin light edges (cut corners, not round glossy discs), the minimap and the full map have amber corner brackets, and the compass is a flat strip. Titles, captions and buttons render in capitals.

| Piece | Where | Notes |
|---|---|---|
| Theme | `UI/IronveilUIStyle` | Colour tokens, the type ramp (Hero, Display, Title, Heading, Number, Button, Body, Label, Caption) and builders for text, icons, panels, buttons, images and bars. Restyling the game is a change here |
| Fonts and icons | `UI/IronveilUIResources`, `Content/UI/Fonts` | Rajdhani (display) and Barlow (body), plus one icon family from two fonts: the game's own action and weapon icons (`GameIcons.ttf`, U+F300 up) and Material Icons for menus and system buttons. They are loose TTF files loaded at runtime, like the engine's own Roboto, and staged with `DirectoriesToAlwaysStageAsUFS`. Licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) |
| Item models | `IronveilItems` commandlet → `Content/Items/Models` (`SM_Item_*`, `SM_Gun_*`) and `Content/Items/M_Item` | Every item built from boxes, tubes and domes at real size, coloured by vertex colours (alpha marks bare metal) |
| Game icons | `Tools/BuildGameIconFont.py` → `Content/UI/Fonts/GameIcons.ttf` (`IronveilIcons::Fire` and on) | Our own pictograms, drawn in code in one style (solid white shapes, people with thick rounded limbs, weapons as side-on silhouettes): fire (a cartridge), scope, crouch (a helmeted soldier on one knee, rifle shouldered), jump (a leap), reload (a magazine in a turning arrow), medkit, pick up, swap, health, armour, sprint, rifle (with optic, vents and curved magazine), pistol, SMG, headshot, kill (a skull), prone (a soldier lying behind a rifle), grenade and backpack, in the style of the user's reference; and for items: helmet, shotgun, DMR, sniper rifle, smoke, flashbang, incendiary, bandage, first aid kit, energy drink, ammunition, red dot, scope, suppressor, grip, magazine and stock (`IronveilItemPresentation::GetGlyph` picks each item's). Each weapon definition names its silhouette (`FWeaponPresentation::HudIcon`), shown on the touch weapon cards and the PC ammo panel. To change an icon, edit its drawing and rerun the tool |
| Generated art | `UI/IronveilUIResources` | The damage vignette and arc, glows, fades, spinner, scope lens, red dot and touch-control art are textures generated in code at startup. There are no image assets for the UI |
| Motion | `UI/IronveilUIMotion.h` | Easing and a small tween clock. Widgets animate render opacity and transforms in their tick: the menu intro, button presses, the countdown pop, kill-feed slides, hit-marker pops, the health damage trail and the results count-up |
| Safe zone | `IronveilUIStyle::AddSafeCanvas` | Screen content sits in a `USafeZone`, so phone notches and rounded corners never cover it |

Rounded panels use `MakeRoundedBrush`, which draws the outline at the fill's opacity. Slate's default draws outlines at a fixed opacity, so they would stay visible while a panel fades.

**Replacing the art.** The theme tokens, the fonts in `Content/UI/Fonts` and the generated textures are the swap points. Real key art, a logo and illustrated icons need an artist; they go in `/Game` and are picked up by a Widget Blueprint layout or by changing the builders.

### Audio and Cosmetics

- Cosmetic effects are kept separate from gameplay. The `PlayFireCosmetics` and `PlayImpactCosmetics` functions on `AIronveilWeapon` handle tracers, impact markers and sounds. They never run on a dedicated server.
- `UWeaponDefinition` holds soft references to sounds. They are empty in Phase 1, so the game is silent until audio assets are assigned.
- Characters and weapons use Epic's sample art (see [Bootstrap Content](#bootstrap-content)); armour, medkit and ammo pickups and the test range are still basic engine shapes.

### Networking

Players join either a listen server (one game hosts and plays, the others join) or a dedicated server (no local player; see [Run a Dedicated Server](#run-a-dedicated-server-current-engine)). Bots and all rules run on the server.

- **Dedicated-server rules** live in `AIronveilGameMode` and apply only in `NM_DedicatedServer`: wait for `MinPlayersToStart` humans before the countdown, restart the match by itself after the results, and log joins, leaves and a periodic status line. A listen server and single player behave as before.

- **Server-owned state replicates:** health and the dead state, match data, participant data, the inventory and magazine (owner only), the equipped weapon, and aim.
- **Every outcome-changing path is gated on authority.** Damage is applied only on the server; clients only receive its results.
- **RPCs:**
  - Server: fire, reload, restart.
  - Client: combat feedback.
  - Multicast: shot cosmetics (unreliable) and eliminations (reliable).

  Each one is described with its system above.
- **Unattended tests (Development builds only):** console variables in `Core/IronveilTestCommands` take `Seconds:Command;...` and run those console commands at those times. They are compiled out of Shipping builds.
  - `ironveil.TestCommands` runs after each spawn.
  - `ironveil.HUDTestCommands` runs when the main menu or a match HUD opens, before any spawn, for menus and pre-match screens.

  Together with the engine's `Input.+key` / `Input.-key` and `-RenderOffScreen`, these let games be played and screenshotted with no window and no person at the keyboard.

### Persistence

Persistence is deferred. Nothing is saved in Phase 1. Account data, progression and settings will later live in backend services and `USaveGame` (local settings). Match code must not read from or write to persistence directly.

---

## Network Responsibility Matrix

| System | Client | Server | Replicated | Predicted | Server-validated |
|---|---|---|---|---|---|
| Input | Reads devices, binds actions | — | No | — | — |
| Movement | Simulates locally | Authoritative simulation | Yes (movement) | **Yes**, via saved moves with sprint and aim flags | Yes (CMC corrections) |
| Aim / ADS | Sets locally | Uses it for spread | Yes (`bIsAiming`) | Yes | Yes (travels with each move) |
| Shooting | Runs the fire loop, sends each shot, plays cosmetics | Validates the shot and traces it itself against rewound hitboxes | Cosmetic events | Recoil, bloom, tracers and ammo | **Yes**: rate, ammo, origin, timestamp spacing; the rewind is capped |
| Damage | Shows feedback | Authoritative pipeline | Results via health and RPCs | No | — |
| Health | Displays it | Authoritative | Yes (pawn relevancy) | No | — |
| Inventory | Displays it | Authoritative | Yes (owner only) | No | Yes (all changes are server-side) |
| Reload | Requests it and shows a prediction | Authoritative ammo transfer | Magazine (owner only) | Yes | Yes |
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
6. **Systems are defined in code; art comes from assets that can be rebuilt or replaced.** Input, weapons, items, the test range and the UI are defined in code or config, so they build and run from a clean checkout and in CI. The character and weapon art is Epic's sample content copied from the engine's own template packs (`Content/Characters/Mannequins`, `Content/Weapons`). The animation assets built on it are generated by the `IronveilContent` commandlet, so they can be rebuilt instead of edited by hand. The UI fonts are plain TTF files in `Content/UI/Fonts`. Each piece has a documented replacement path (see [Bootstrap Content](#bootstrap-content)).
7. **Native delegates are used for C++ events.** Blueprint-exposed events are added only when designers need them.
8. **GAS, Mover, Iris settings and ReplicationGraph are deferred,** with the boundaries explained above.

## Deferred Systems

The following are intentionally deferred:

- Host and Join buttons in the main menu (Phase 2 hosts and joins from the command line), and team choice in the lobby
- A Linux dedicated server, which most VPS hosts run (the Windows server is packaged; Linux needs Unreal's cross-compile toolchain and the Linux dependencies)
- Lag compensation for projectiles (hitscan is compensated)
- Matchmaking and backend services
- Accounts
- Persistence
- Monetisation
- Melee weapons (they need a swing animation) and projectile weapons
- Separate sounds for the shotgun, DMR and sniper rifle (they share the rifle's)
- Fire and reload animations while prone; a backpack worn on the back (the rifle would then sling over it; there is no model yet); recorded weapon sounds and per-surface impacts (physical materials on the battle-royale map)
- Audio assets
- VFX (Niagara)
- Storm or zone
- Touch-control customisation (moving and resizing buttons); sensitivity is in the settings
- iOS builds (need a Mac)
- Graphics, audio and key-binding settings (the settings panel has the control sensitivities)
- Gameplay Ability System

---

## Bootstrap Content

| Content | Phase 1 source | Production replacement |
|---|---|---|
| Input actions and bindings | `UIronveilInputConfig::CreateDefault` | Assign a `DA_InputConfig` asset on a Blueprint subclass of the controller |
| Weapons, ammo, armour, healing, throwables, attachments and backpacks | `Definitions/IronveilStarterDefinitions` (C++ classes) | Data-only Blueprint subclasses of `UWeaponDefinition`, `UAmmoDefinition`, `UArmorDefinition` and `UHealingDefinition` |
| Pickups | `AIronveilItemPickup` actors placed in L_Arena by `IronveilArena` (and by `ATestRangeBlockout` on the test range) | The same actors placed by hand in an authored map |
| Starting loadout, bot count, rules | Defaults on `AIronveilGameMode` | Blueprint subclass of the game mode, set as the default mode |
| Frontend map | The test range (`Template_Default`) in the `Frontend` mode, also the startup map (`GameDefaultMap` with `LocalMapOptions=?game=Frontend`) | `/Game/Maps/L_Frontend` (set `FrontendMap` and `GameDefaultMap`) |
| Match map | `/Game/Maps/L_Arena`, generated by `IronveilArena`: blockout boxes, tagged spawns, pickups and a saved navmesh | Edit L_Arena in the editor (then stop regenerating it), or an art map with the same tagged spawns and a NavMeshBoundsVolume (set `MatchMap`) |
| Bot decisions | `/Game/AI/ST_Bot`, generated by `IronveilBotBrain` | Edit the tree in the StateTree editor (then stop regenerating it) |
| Characters | Epic's UE5 mannequins (Manny and Quinn) | A designed hero on the UE5 mannequin rig, in `AIronveilCharacter::BodyMeshes` |
| Character animation | The crouch clips, movement blend spaces, montages and the body anim blueprint generated by `IronveilContent` (`Content/Characters/Animations`) from the mannequin's clips | Re-run the commandlet after changing it, or edit the generated blueprints in the editor (then stop regenerating them) |
| Weapon models | Epic's sample rifle and pistol (`Content/Weapons`, from `Templates/TemplateResources/Standard/Weapons`); the SMG, shotgun, DMR and sniper rifle generated by `IronveilItems` and sized against the rifle | Real models in `FWeaponPresentation::WorldMesh` |
| Item models | Generated by `IronveilItems` (`Content/Items`): ammunition boxes, helmets, vests, backpacks, healing, grenades, attachments | Authored meshes in `UItemDefinition::WorldModel` |
| Other visuals | Engine basic shapes and materials (test range) | Authored meshes and materials |
| Touch control art | Generated textures (`EIronveilUITexture::TouchDisc`, `TouchDiscPressed` and the stick textures: dark glass lenses with a crisp white rim and a soft outer shadow), with the game icons on the buttons at half the button's size | Designed button art in a Widget Blueprint layout of `UTouchHUDWidget` |
| UI fonts | Rajdhani, Barlow, Material Icons and the generated game icon TTF files in `Content/UI/Fonts` | Any licensed fonts with the same file names, or imported font assets in a Widget Blueprint layout |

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
   It starts at the main menu, over the test range.
4. Or open the editor and press **Play**. The editor opens the match map directly.
   - In Play-in-Editor, `Esc` stops the session, so use `M` to open the match menu.
   - To start from the main menu in Play-in-Editor, open `/Engine/Maps/Entry` first. The menu then has an empty background.

### Rebuild the Generated Content

The animation assets, the weapon effects and sounds, the bots' StateTree, the arena and the Bengal Delta are generated, not hand-made. After changing a commandlet in `Source/IronveilEditor` (or what it reads), build the editor target and run the one you changed:

```
"<UE>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\learning purposes\ironveil\Ironveil.uproject" -run=IronveilContent -unattended -nullrhi
"<UE>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\learning purposes\ironveil\Ironveil.uproject" -run=IronveilBotBrain -unattended -nullrhi
"<UE>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\learning purposes\ironveil\Ironveil.uproject" -run=IronveilArena -unattended -nullrhi
"<UE>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\learning purposes\ironveil\Ironveil.uproject" -run=IronveilMap -unattended -nullrhi
"<UE>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\learning purposes\ironveil\Ironveil.uproject" -run=IronveilItems -unattended -nullrhi
```

| Commandlet | Builds | Logs |
|---|---|---|
| `IronveilContent` | `Content/Weapons/Effects` (the shot effects' textures and materials), `Content/Weapons/Sounds` (the synthesized weapon sounds, their attenuation and voice limit), `Content/Characters/Animations` (crouch clips, movement blend spaces, montages, the body anim blueprint) | The clips' measured speeds, the left-hand grips, each blueprint's compile result |
| `IronveilBotBrain` | `Content/AI/ST_Bot` | The StateTree compile result |
| `IronveilItems` | `Content/Items` (every item's model and the guns the rifle does not cover, and `M_Item`) | Each model's triangles and size; the rifle's bounds the guns are sized against |
| `IronveilArena` | `Content/Maps/L_Arena` (layout, spawns, pickups, navmesh) | What it placed and whether each navigation check found a path |
| `IronveilMap` (`-StarterContent=<folder>` to read the photographs afresh) | `Content/Maps/L_BengalDelta`, `Content/Maps/L_Lobby` and `Content/Maps/BengalDelta` (art, photographs, plants, terrain, roads, map picture, the lobby's ground) | Mesh triangle counts, buildings, containers, tea rows, plants, instances and pickups placed, the ground cover's share of the map, the navigation checks |

Each replaces only the assets it owns. Close the editor first; a package the editor has open cannot be regenerated. Changing the arena's layout is a design decision: agree it before regenerating.

### Play Two Players (Listen Server)

There are no Host or Join buttons yet, so both games start from the command line.

1. Start the host, which also plays:
   ```
   "<UE>\Engine\Binaries\Win64\UnrealEditor.exe" "D:\learning purposes\ironveil\Ironveil.uproject" "/Game/Maps/L_Arena?game=Elimination?listen" -game -log -windowed -ResX=1280 -ResY=720
   ```
2. Start the client on the same PC. On another PC, use the host's IP address instead of `127.0.0.1`:
   ```
   "<UE>\Engine\Binaries\Win64\UnrealEditor.exe" "D:\learning purposes\ironveil\Ironveil.uproject" 127.0.0.1 -game -log -windowed -ResX=1280 -ResY=720
   ```

Notes:

- The countdown is three seconds, so the client usually joins mid-match and spawns straight in.
- Humans are one team against the bots. To let the two humans damage each other, add `?FriendlyFire=1` to the host's map URL. The other [server URL options](#server-url-options) work here too.
- To simulate a 150 ms ping with 2% packet loss, add `-PktLag=75 -PktLoss=2` to both games. Each machine delays its own outgoing packets by 75 ms.
- Play-in-Editor with two players and *Play As Listen Server* should also work, but it has not been tested.

### Run a Dedicated Server (Current Engine)

The launcher engine cannot package a server, but the editor binaries can run the game as a real dedicated server: no local player, no rendering, and net mode `NM_DedicatedServer`. It loads uncooked content, so it is for development only.

1. Start the server. `-log` opens a console window with the server log:
   ```
   "<UE>\Engine\Binaries\Win64\UnrealEditor.exe" "D:\learning purposes\ironveil\Ironveil.uproject" "/Game/Maps/L_Arena?game=Elimination?Bots=2" -server -log
   ```
2. Connect clients exactly as for a listen server: `127.0.0.1` on the same PC, the server PC's LAN address from another PC, or `10.0.2.2` from the Android emulator. The server listens on UDP port 7777. The first time, Windows Firewall asks whether to allow it.
3. To stop the server, close its console window.

What the server does on its own:

- It waits in "Waiting for Players" until `MinPlayers` humans have joined, then runs the countdown.
- After the results it restarts the match after `ServerRestartDelay` (15 s). The URL options carry over.
- Every `ServerStatusInterval` (30 s) it logs a status line (match state, players connected, humans and bots alive, frame time, average ping). It also logs each join and leave.

#### Server URL Options

Append these to the map URL, on a dedicated or listen server:

| Option | Effect | Default |
|---|---|---|
| `?Mode=Coop\|Teams\|FFA` | Team mode (see [Match and Game State](#match-and-game-state)) | `Coop` |
| `?MatchSize=N` | Fill the match to N participants with bots (limited by the mode's spawn points); overrides `Bots` | Off |
| `?Bots=N` | Number of bots (limited by the map's bot spawns) | 5 |
| `?MinPlayers=N` | Dedicated server: humans needed before the lobby countdown starts | 1 |
| `?LobbyTime=N` | Dedicated server: seconds the lobby stays open once `MinPlayers` are in | 15 |
| `?TimeLimit=N` | Seconds until the match ends; 0 for none | 480 in Teams and FFA, none in Coop |
| `?FriendlyFire=1` | Teammates can damage each other (`?FriendlyFire=0` turns it off) | Off |
| `?BotSkill=0..1` | How well bots fight (`AIronveilBotController::SetSkill`): at 0 they react 2.5× later, miss by up to 3× more, settle their aim 2× slower and pause 2× longer between bursts; 1 is the full tuning | 0.3 (low while play-testing) |

Lag compensation can be switched off for comparison with `-ExecCmds="ironveil.LagCompensation 0"` on the server (Development builds).

### Build a Packaged Server (Phase 3 Part B)

A packaged `IronveilServer` needs Unreal built from source. The launcher engine still builds the editor, the Windows client and the Android client. On this PC the source engine is in `C:\UE_5.8_Source` and is used only for the server.

1. **Get access to the source.** Sign in at epicgames.com, open **Account → Apps and Accounts**, and link your GitHub account. Then accept the email invitation to the *EpicGames* organisation on GitHub.
2. **Get the engine source** (about 11 GB):
   ```
   git clone --depth 1 --branch 5.8.4-release https://github.com/EpicGames/UnrealEngine.git C:\UE_5.8_Source
   ```
3. **Download the binary dependencies for Windows only.** `Setup.bat` downloads every platform's files (about 91 GB). It also installs prerequisites behind an administrator prompt and registers the engine, which a PC with the launcher engine and Visual Studio does not need. Instead, run its downloader with the unused platforms left out (about 35 GB):
   ```
   cd C:\UE_5.8_Source
   Engine\Binaries\DotNET\GitDependencies\win-x64\GitDependencies.exe --exclude=Mac --exclude=Linux --exclude=LinuxArm64 --exclude=LinuxAArch64 --exclude=Unix --exclude=TVOS --exclude=VisionOS --exclude=Android --exclude=HoloLens --exclude=osx --exclude=osx64 --exclude=WinArm64 --exclude=arm64 --exclude=x86_64-unknown-linux-gnu --exclude=aarch64-unknown-linux-gnueabi --exclude=MetaHumanCharacter --exclude=MetaHumanAnimator --exclude=MetaHumanCoreTechLib --exclude=MetaHumanCoreML --exclude=ToolTips --exclude=PropertyNames
   ```
   - Do not exclude `Apple` or `IOS`. The Windows shader compiler needs a file from `Apple`, and the packaging tool compiles its iOS scripts on every run.
   - This PC excluded `IOS` and then fetched only the 22 files the packaging tool needs, which saves 3.2 GB.
4. **Make a copy of the project for the source engine:**
   ```
   git clone "D:\learning purposes\ironveil" C:\IronveilServerBuild
   ```
   Building the project with the source engine writes its own `UnrealEditor-Ironveil.dll`, which the launcher editor cannot load. The copy keeps that DLL out of the main project. After each commit, run `git pull` in the copy.

5. **Build the engine tools and the editor** (5.3 hours on a Ryzen 5 5600G). `-NoDebugInfo` saves tens of gigabytes. No project files or engine switching are needed, because each engine's `RunUAT` uses that engine:
   ```
   Engine\Build\BatchFiles\Build.bat ShaderCompileWorker Win64 Development -WaitMutex -NoDebugInfo
   Engine\Build\BatchFiles\Build.bat UnrealPak Win64 Development -WaitMutex -NoDebugInfo
   Engine\Build\BatchFiles\Build.bat IronveilEditor Win64 Development -Project="C:\IronveilServerBuild\Ironveil.uproject" -WaitMutex -NoDebugInfo
   ```
6. **Package the server.** The first package takes about 2.5 hours, and later ones take a few minutes. With full debug info, the server build would need an estimated 20 GB more. Packaging uses `-nocompileeditor`, so after a `git pull` that changes C++, first re-run the `IronveilEditor` build from step 5 (about 2 minutes): the cook loads the project's editor modules, and the animation blueprints need the current `UIronveilAnimInstance`:
   ```
   C:\UE_5.8_Source\Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project="C:\IronveilServerBuild\Ironveil.uproject" -platform=Win64 -server -serverplatform=Win64 -noclient -serverconfig=Development -build -cook -stage -pak -archive -archivedirectory="C:\IronveilServerBuild\Saved\PackagedServer" -nocompileeditor -unattended -ubtargs=-NoDebugInfo
   ```
7. **Run it:**
   ```
   C:\IronveilServerBuild\Saved\PackagedServer\WindowsServer\IronveilServer.exe "/Game/Maps/L_Arena?game=Elimination?Bots=2?MinPlayers=2" -networkversionoverride=55116800 -log
   ```
   - **`-networkversionoverride=55116800` is required.** A source build reports network changelist 0. The launcher-built clients report 55116800, the compatible changelist of Unreal 5.8. Without the override, the server turns them away with "incompatible version of the game". Both engines are the same 5.8.4 release, so this is safe. If the clients are ever built with the source engine too, leave the override out.
   - Clients connect as before (see [Run a Dedicated Server](#run-a-dedicated-server-current-engine)). The packaged client is `Saved\Packaged\Windows\Ironveil.exe 127.0.0.1`. The first time the server runs on all network interfaces, Windows Firewall usually asks whether to allow it. Allow it on private networks for a LAN game. Add `-multihome=127.0.0.1` to keep the server reachable from this PC only, as the tests did.

### Build for Android

1. **One-time setup:**
   - In the Epic Games Launcher, open **Unreal Engine 5.8 → Options → Target Platforms**, tick **Android** and click **Apply**.
   - The Android SDK in `%LOCALAPPDATA%\Android\Sdk` needs NDK **27.2.12479018** (r27c), platform **android-36** and build-tools 36, plus Java 17 in `JAVA_HOME`.
   - Unreal finds the NDK through the `NDKROOT` environment variable.
2. **Package:**
   ```
   set NDKROOT=%LOCALAPPDATA%\Android\Sdk\ndk\27.2.12479018
   "<UE>\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="D:\learning purposes\ironveil\Ironveil.uproject" -platform=Android -clientconfig=Development -cookflavor=ETC2 -build -cook -stage -pak -package -archive -archivedirectory="D:\learning purposes\ironveil\Saved\Packaged" -nocompileeditor -unattended
   ```
   - The output in `Saved/Packaged/Android_ETC2/` is `Ironveil-arm64.apk` for phones and `Ironveil-x64.apk` for the emulator.
   - The first run compiles every mobile shader and takes about 20 minutes. Later runs are faster.
3. **Install on a phone:** turn on USB debugging, then run `adb install -r Ironveil-arm64.apk`.
4. **Use the emulator:**
   - Install `emulator` and `system-images;android-36;google_apis_playstore;x86_64` with `sdkmanager`, then create a Pixel 6 device with `avdmanager`.
   - **Start it with `-gpu host`.** Its software renderer offers only OpenGL ES 3.0 and a Vulkan device Unreal rejects, so the game shows an error dialog instead of starting. `-no-window` keeps it off screen.
   - From the emulator, the PC is at `10.0.2.2`.
5. **Pass a command line (Development builds):**
   ```
   adb shell am start -n com.ironveil.game/com.epicgames.unreal.SplashActivity --es cmdline "'10.0.2.2 -project=../../../Ironveil/Ironveil.uproject'"
   ```
   - A server address must be the first word, as it is on PC.
   - A `UECommandLine.txt` pushed with adb is ignored, because the app cannot read files adb creates in its folder.

### Controls

| Action | Keyboard and mouse | Gamepad |
|---|---|---|
| Move / look | `WASD` / mouse | Left stick / right stick |
| Jump (stands up when crouched, kneels when prone; running at a low wall or a window, vaults over or through it) | `Space` | A |
| Sprint (hold) | `Left Shift` | Left stick click |
| Crouch (toggle) | `C` or `Left Ctrl` | Right stick click |
| Prone (toggle) | `X` | Hold the right stick in |
| Scope (hold) | Right mouse button | Left trigger |
| Zoom (while scoped) | `Z` | D-pad right |
| Fire | Left mouse button | Right trigger |
| Reload | `R` | X |
| Match menu | `Esc` | Start |
| Full map (maps with one) | `M` | Hold View |
| Switch weapon | `Q`, mouse wheel, `1` / `2` | Right shoulder (RB) |
| Put the weapon in hand away (free hands) | Its number key (`1` / `2`) | - |
| Swap for a weapon pickup | `E` | B |
| Heal (the item that helps most) | `H` | D-pad up |
| Take the nearest item | `E` | B |
| Grenade (hold to aim, let go to throw) | `G` | D-pad left |
| Next kind of grenade (frag, smoke, flash, incendiary) | `T` | - |
| Backpack screen | `I` | D-pad down |
| Scoreboard | `Tab` (hold) | View (toggle) |
| Spectating: next / previous player | Fire / Aim | Right / left trigger |

---

## Verification Status

| Check | Status |
|---|---|
| Architecture and docs | Written |
| C++ written against the UE 5.8 API | Compiles with UE 5.8.4 and MSVC 14.50.35738 (`Ironveil` and `IronveilEditor` targets, 0 warnings) |
| Build and launch | Done. The game module loads and the main menu appears |
| Phase 1 play-test against the [ROADMAP.md](ROADMAP.md) exit checks | All 12 checks pass. Check 10 (Victory) was tested with one non-firing bot, set at launch with `-ExecCmds="set IronveilGameMode BotCount 1, set IronveilBotController ReactionTime 100000"`, because no full 5-bot match was won during testing |
| Phase 2 build | Both targets compile with no compiler warnings |
| Phase 2 exit check 1: each player sees the other move, shoot, take damage and die | Pass. The client walked, sprinted, jumped, aim-walked and fired, and its shots killed the host (friendly fire on). Bots damaged and killed both players. Each screen showed the other player moving and its tracers. The victim's health bar dropped, both screens showed the kill feed, and both showed the results screen |
| Phase 2 exit check 2: damage is applied only on the server | Pass. Every damage log line in every session came from the listen server, or from "Standalone" in single player. The clients logged none. All health changes are behind authority checks |
| Phase 2 exit check 3: 150 ms ping and 2% packet loss | Pass. 149 of 150 client shots were accepted; the one rejected shot arrived 0.77 s late, so `MaxClientLatency` was raised to 1 s. Movement produced only small isolated corrections. Results and a restart started by the client worked |
| Phase 2 late join and leaving | Pass. Mid-match joins and rejoins spawn at player spawns. A client that quits leaves the host's match running. When the host goes to the main menu, the client gets "Host has left the game" and returns to the menu with no errors |
| Phase 1 regression after Phase 2 | Pass, in single player. Firing, ammo, death, Defeat results, restart and return to the main menu work |
| How Phase 2 was tested | Unattended, on this PC: a listen-server host and a client, both windowless (`-RenderOffScreen`), driven by `ironveil.TestCommands` scripts and in-game screenshots. For the hit checks the client's recoil was set to zero (`set WeaponDef_AssaultRifle Recoil (...)`), so its aim stayed level. For the tracer screenshots, beams were lengthened with `set WeaponTracer BeamDuration 1.5`. No person played these sessions |
| Phase 2.5 build | Android packages (arm64 and x86_64 APKs) with 0 cook errors. Both PC targets compile with no compiler warnings |
| Phase 2.5 exit check 2: install, launch, main menu by touch | Pass, on the Android emulator (Pixel 6 profile, Android 16, `-gpu host` on the PC's GTX 1650). Start match, the match menu and its Resume and Main menu buttons all work by touch |
| Phase 2.5 exit check 3: touch controls | Pass, with injected touches. The stick moves, drag turns the view, both Fire buttons fire at the rifle's rate, Reload, Aim on and off, and Menu all work. Sprint and Jump press their keys the same way; on PC, the keys they send gave 500 → 850 → 500 cm/s and an upward jump |
| Phase 2.5 exit check 4: HUD | Pass. Health and ammo move to the top left, the kill feed sits left of the Menu button, and the controls hide on menus and results |
| Phase 2.5 exit check 5: Android client in a PC-hosted match | Pass. The emulator joined the PC host at `10.0.2.2`. Its shots were accepted by the server (27 in one run), it took damage and died on the server, and its health, death and kill feed showed on its screen. The host saw it move and fall |
| Phase 2.5 exit check 6: logs | Pass. No game errors or ensures in the Android or PC logs |
| Phase 2.5 exit check 7: real phone | Not done yet. Frame rate and touch feel need a real phone. The emulator renders through the PC's GPU and runs slowly, so its frame rate means nothing |
| Found and fixed during Phase 2.5 | The shot timestamp window rejected every shot from a client whose copy of the server clock ran 0.7 s ahead after a server hitch. Fire rate is now held by a server-clock budget, rechecked on PC at 150 ms ping and 2% loss with 90 of 90 shots accepted |
| Phase 3 Part A build | Both PC targets compile with no compiler warnings. Android packages with the Phase 3 code |
| Phase 3 dedicated server (editor binaries, `-server`) | Pass. The server waited, and the Android client showed "Waiting for Players", until `MinPlayers` (2) had joined. Then the countdown ran and the PC client killed the Android player (friendly fire on). Results showed, and 15 s later the server restarted by itself with `Bots`, `MinPlayers` and `FriendlyFire` kept. When the PC client left, the match ended and the server waited again. Joins, leaves and the 30 s status line were logged. No game errors or ensures on the server, the PC client or Android |
| Phase 3 lag compensation | Pass, measured shot by shot. A target strafed across a shooter's fixed line of fire, and the shooter's and server's traces were paired by shot seed. At 150 ms and 300 ms emulated ping with 2% loss: with it off, the server agreed with 0 of 24 hits the shooter saw; with it on, 22 of 31, and every remaining disagreement was within one shot (0.1 s) |
| Found and fixed during Phase 3 | The planned rewind (ping + 0.1 s for interpolation) went too far: the server agreed with only 2 of 12 hits. Clients do not draw other players in the past, so there is no interpolation delay. A sweep of fixed rewinds at 150 ms ping put the best value at about 0.15–0.17 s. Comparing with 300 ms ping showed it tracks the full ping minus about 60 ms, so the rewind is now ping − 0.05 s |
| Phase 1 and 2 regression after Phase 3 | Pass. Single player: the countdown starts at once, the bots kill the player, and Defeat shows. Listen server: the countdown starts at once, the client joins mid-match, and 27 of its shots were accepted, rewound by 28–49 ms |
| Phase 3 Part B build | Unreal 5.8.4 built from source (engine tools and the editor, no debug info). `IronveilServer` packages with 0 cook errors and 0 warnings. The Windows client and the Android APKs, built from the same commit with the launcher engine, package with 0 errors |
| Phase 3 exit check: a packaged server and two packaged clients play a full match | Pass, on one PC over loopback (`127.0.0.1`), all windowless. The server waited, and the first client showed "1 / 2 Players", until the second client joined; then the countdown ran. With friendly fire on and no bots, the shooter's five hits were applied on the server and Victory showed with 1 elimination. The eliminated player also saw Victory, at placement #2, because humans are one team. 15 s later the server restarted by itself, both clients rejoined, and a second full match ran the same way. No errors in the server log or either client log |
| Phase 3 packaged server with the Android client | Pass. The Android emulator joined first, with the same version checksum as the server, and showed "Waiting for Players". It then played two full matches against the packaged PC client and started a third. When the PC client left mid-match, the server ended the match and restarted. No game errors on Android |
| Found and fixed during Part B | A source-built engine reports network changelist 0, so the server turned away the launcher-built clients as an "incompatible version"; the server now runs with `-networkversionoverride=55116800`. Separately, the `ironveil.HUDTestCommands` poll timer cleared itself from inside its own callback, which freed the callback's captures while it was running and crashed a packaged client; the poll is now a one-shot timer that re-arms itself |
| Phase 4 Part A build | Both PC targets compile with no compiler warnings in full unity mode. The Windows client and the Android APKs package with 0 errors and 0 warnings, and the packaged server builds |
| Phase 4 Part A: free-for-all on the packaged server | Pass, with the Android emulator and two packaged PC clients (3 humans), `?Mode=FFA?MatchSize=16?MinPlayers=3?LobbyTime=10?TimeLimit=120`. The lobby showed the roster and "+13 bots fill the match", and the match started with 16 participants. On the phone's scoreboard the eliminated held places #4 to #16 with no repeats. Eliminated players spectated and moved on when the watched bot fell. The phone's scoreboard button and its Fire button (next player) worked. The time limit ended the match as a draw, and the server restarted with all three back in the lobby. No game errors on the server, the PC clients or Android |
| Phase 4 Part A: Teams (editor-binary dedicated server) | Pass. Humans were split 2–1 across the teams, and a player who joined during the lobby was in the match. One player's 13 shots at teammates were all blocked. A mid-match joiner spectated until the next match and could switch who to watch. With 3 humans and a 20 s limit, the two-player team won on players alive: both its players saw Victory (#1 of 2) and the other saw Defeat (#2 of 2) |
| Phase 4 Part A regression | Single player: no lobby, the immediate countdown, then Defeat with Play Again. Listen server: a client's restart request was refused ("only the host restarts the match") |
| Found and fixed during Part A | Spectators saw no body on the watched player, and its first-person weapon floated in view, because the engine's "owner can't see" flags follow the view target. Visibility is now chosen per machine (`IsViewedInFirstPerson`). Also, a wall behind the watched player pushed the follow camera into their head; it now rises above the head before backing away |
| Not checked in Part A | A Teams match won by eliminations with bots (on the test range the bots can neither see across nor move until Part C), the 150 ms / 2% loss run, a real phone. The camera rise was checked with the editor binaries after the packaged run |
| Phase 4 Part B build | Both PC targets compile with no compiler warnings in full unity mode. The Windows client and the Android APKs package with 0 errors and 0 warnings, and the packaged server builds |
| Phase 4 Part B: weapons | Pass. Single player (editor binaries): the swap prompt showed at the SMG, and E swapped it in for the rifle, which was left on the ground. 2 drew the pistol; three shots left it at 9 of 12, and 1 found the SMG still at 25. Q switched too. On a dedicated server, the other client's log showed the shooter draw the pistol and then the rifle. On the Android emulator, the touch switch button changed the rifle (30) to the pistol (12) |
| Phase 4 Part B: armour and healing | Pass (dedicated server, two clients). Each 40-damage headshot became 20 to health with 20 absorbed, until the 50-point plate was down to 10. A medkit use was interrupted by firing and the medkit kept; the next use healed 40 to full and used it up. The server refused healing at full health, and with no medkit (pressed with the Android heal button). Pickups came back after 25 s |
| Phase 4 Part B regression | Free-for-all with 16 on a dedicated server (lobby, spectating), and single-player Defeat. No game errors in any log |
| Not checked in Part C | A real phone (16 animated characters and the arena's frame rate), and a real LAN. Bot difficulty is tuned only by watching logs and screenshots |
| Part 3 (realistic hero) builds | Both PC targets in full unity mode, the Windows client and the Android APKs build and package with 0 errors and 0 warnings. The arm64 APK is 249 MB (186 MB before): the motion-matching animations and databases add most of it, the soldier little, since its textures are capped at 1024 |
| Part 3 on PC (windowless, L_Arena) | The soldier idles, starts, runs, sprints, stops, crouches, crouch-walks, strafes, walks backward, turns in place and jumps with the sample's motion matching, holding the rifle up (carried while sprinting) and aiming up and down. In Teams the teammate marker and name show over a teammate across the arena |
| Part 3 on a dedicated server (editor binaries) | Two clients and 14 bots in free-for-all: other players and bots move with motion matching on both clients. On the test range a second player watched the first from the front: crouch, look up, fire, strafe both ways and walk backward all show on the other machine, with the co-op teammate marker. No game warnings on the server or clients |
| Part 3 on the Android emulator (packaged x64 APK, L_Arena, 16 players) | The soldier and motion matching work with the touch controls: run, sprint lock, stop, crouch-walk. 34 to 43 FPS on the emulator (it renders on the PC's graphics card, so this says nothing about a phone). No warnings from the game's own code. The engine's file loader logs about 775 "OpenMappedEx failed" errors while loading (memory-mapping parts of the pak inside the APK fails, and it reads them normally instead); see Not checked |
| Found and fixed in Part 3 | The driver was attached under the body, and attached components tick after their parent, so the two tick rules formed a loop: it now stands beside the body and copies its offset. The sample's anim blueprint reads its own console variables and its animations use its gameplay tags; both are now registered. In the editor, the first match after the import stalled for seconds while motion matching built its search indices; the sample's prebuilt derived data is now imported too, and packaged builds are unaffected |
| Part 3 on the packaged server (Android emulator and two packaged PC clients, bots to 16) | The source engine rebuilt the editor modules with the new animation plugins, and `IronveilServer` packaged with 0 errors and 0 warnings. A free-for-all with 3 humans and 13 bots started, the phone spectated a bot running with its rifle up, and the server restarted the match. 0 game warnings on the PCs |
| Not checked in Part 3 | A real phone (16 soldiers' frame rate, and how far away the lower levels of detail switch in). The Android "OpenMappedEx failed" errors: they were also in the earlier Android runs (27 to 91 of them; the earlier checks filtered the device log by a pattern that missed Android's log lines), and grew with the larger pak. The game runs, but whether they cost loading time on a phone, and whether storing the data outside the APK (an OBB) avoids them, is open |
| Part 3 body fix (after the first phone test) | The body folded at the waist when the hips turned away from the view. Fixed as above; checked from the front, the side and a second player's view while idle, turning on the spot both ways, starting, running, stopping, walking backward, strafing, sprinting, crouching, crouch-walking, jumping, landing, firing and reloading: one upright, connected body, both hands on the rifle (the left lets go to reload). Both targets build in full unity mode with 0 warnings |
| Part 3 weapon carry and switching | Rifle to pistol and back, in slow motion, from behind, the left and the right: the right hand takes the rifle to the back and lets go, goes down to the holster, draws the pistol and brings it up, and the reverse; the left arm hangs free and returns to the grip. The rifle lies flat on the vest and turns with it; the soldier's own pistol is in the holster while the rifle is out and the holster is empty while the pistol is out. A second player on a dedicated server (editor binaries) saw the same sequence. The rifle hold, idle, turns, run, strafe, sprint, crouch, jump and fire are unchanged (front contact sheet). Both PC targets build in full unity mode with 0 warnings |
| Part 4 shot assistance (single player, test range) | Pistol with spread and recoil zeroed at a bot parked by `ironveil.PlaceTestTarget`: 10 m ahead and 45 cm right, both shots were bent 1.93° of 2.75° and hit the body; with `ironveil.ShotAssist 0` both missed; 150 cm right (outside the cone) nothing was bent and both missed; 30 m ahead the bend was only 0.36° of 1.10°; crosshair on the bot pulled shots onto the body; shots that already hit the head (4, 8 and 12 cm right) were not bent and stayed headshots (52 damage) |
| Part 4 shot assistance (dedicated server, 60 ms each way) | The server bent a remote client's shot itself, inside a 348 ms rewind (2.02° of 2.89°, hit), and the client's prediction computed the same bend; with assistance off on both, both shots missed on both; outside the cone nothing was bent; a shot already on the head was left alone on both |
| Part 4 shot effects (single player, slow motion) | A rifle burst at a parked bot and at the floor, from behind and from the side: the flash shows at the muzzle on about half the frames (it lasts 0.045 s), cases fly out to the right and lie on the floor, a hit on the bot throws a red puff, and floor hits throw a spark and a dust puff and leave dark bullet holes around the crosshair. Holes were first invisible: the engine culled the small decals a few metres away and the hole was too faint, so the size cull is off and the hole is larger and darker |
| Part 4 weapon sounds | All eleven sounds are generated, imported and load in game with no warnings; their loudness envelopes were checked from the `.wav` files (the gunshot's loud part was shortened from about 180 ms to 110 ms for the rifle and 70 ms for the others). Not listened to: every test runs with `-nosound` so nothing plays on this PC |
| Not checked for shot effects | A phone (the decals and the translucent puffs on the mobile renderer, and the cost of many shooters) |
| Not checked for shot assistance | An enemy behind a wall (the line-of-sight trace is checked in code only) and two enemies competing for the pull. A real phone with touch aiming |
| Not checked for weapon carry | Death hiding the carried weapons was checked in code only (the death camera on the test range does not look at the body). A real phone |
| Part 4 mannequin hero back (editor binaries, test range, from behind and the side) | The editor target compiles with no compiler warnings in full unity mode, and `IronveilContent` rebuilds the crouch clips, the rifle, pistol and free-hands blend spaces and `ABP_IronveilBody` with no errors. Rifle, pistol (rifle on the back), free hands (rifle on the back, pistol on the thigh), free-hands walk and sprint, Fire drawing the last weapon (the pistol), rifle run and sprint, crouch, crouch-walk, putting the rifle away with its own key, and a jump all pose as expected |
| Part 4 free hands on a dedicated server (editor binaries, two clients) | The second client saw the first go rifle, pistol, free hands, rifle, free hands, as the first pressed 2, 2, 1, 1: the server applied every holster. The first client's crosshair and ammo panel hid with free hands, and Fire drew the pistol |
| Part 4 bot pressure (co-op on L_Arena, 7 and 9 bots, the player standing) | Only one bot ever fought the player at a time: with 9 bots, one took the slot for 15 hits, gave it back when it lost the player, and a second took over for 10. Every bot hit did 4 (20% of the rifle's 20), 8 for a headshot. On a dedicated server a remote client took the same 4 per hit from one attacker |
| Part 4 mannequin hero back: packaged builds and the Android emulator (packaged x64 APK, test range) | The Windows client and the Android APKs package with 0 errors and 0 warnings; the arm64 APK is 187 MB (249 MB with the motion matching). On the emulator, by injected touches: tapping the rifle's card put it on the back (neither card lit), the stick walked with free hands, tapping the card again drew the rifle, the pistol's card switched, tapping it again freed the hands, and Fire drew the pistol. Only the known "MapRegion failed" log lines |
| Part 4 touch layout after the user's reference (PC `-faketouches`, then the packaged x64 APK on the emulator against the packaged server) | Both PC targets compile with no compiler warnings; the Windows client and the Android APKs package with 0 errors and 0 warnings. Screenshots show the alive and kill pills at the top left, the stick with its arrow ticks, the weapon bar (ammo left, silhouette right, a white edge on the weapon in hand, the greyed grenade slot) over the health strip, the right-hand column (sprint, scope, jump), crouch and the greyed prone at the bottom, and the greyed backpack. Through the scope only the stick, fire, scope and zoom remain. On the emulator, joined to the packaged server (co-op, 5 bots): the rifle's card put it away and drew it again, the sprint button locked a run and a second tap stopped it, and one bot at a time fought the phone player at 4 per hit |
| Grenades (editor binaries, test range, from behind and the side; then a dedicated server with one client) | The throw montages and the four grenade sounds are generated with no errors. Holding G showed the cocked left arm (the right with free hands), the dotted arc and the blast ring landing by a parked bot 12.5 m ahead; letting go threw overhand and followed through. The blast showed a flash, fireball and scorch. The bot 3.3 m from the blast took 79, and the second grenade finished it. On the dedicated server the client's arc, throw and blast showed and the server applied 79 |
| Backpacks and the bag screen (editor binaries; test range, then a dedicated server with one client) | Walking the supply line took the armour, medkit, grenades and the level 2 bag; the bag screen then showed both weapons, the armour, Lv 2 (carries ×2) and limits doubled (grenades 4 / 8, rifle rounds 120 / 480). On the dedicated server, dropping 30 rifle rounds and the pistol left them on the ground in front of the player without being taken straight back. The screen then showed 90 / 480 and No sidearm |
| Prone (editor binaries; test range from behind and the side, then a dedicated server with two clients, then `-faketouches`) | The editor target compiles with no compiler warnings in full unity mode, and `IronveilContent` writes the prone clips and blend spaces for the rifle, pistol and free hands with no errors. X lays the hero down (the body eases forward over 0.4 s), the rifle stays level before the eyes, crawling measured 100 cm/s with the knees drawn up in turn, free hands rest on the forearms and crawl with the rifle on the back, the scope works lying down (low view) and firing works. The drawn hitboxes cover the lying body and head. Jump and C got up to a crouch, and sprint stood up and ran. On the dedicated server the second client saw the first lie down, crawl and put the rifle away while lying, and the first logged no movement corrections. With simulated touch the prone button is live and lit while lying down (crouch unlit) |
| Bengal Delta map (editor binaries, windowless pictures from a still camera over each place, then on foot) | The editor target compiles with no compiler warnings; `IronveilMap` builds every asset and the map with 0 errors and 0 warnings in 35 s, and all three navigation checks find paths (623 m from the brick fields over the bridge to Old Town). Pictures of the village and its haat, Old Town from above and in a lane, the bridge from the river and on its deck, the port, the ship-breaking yard, the tea gardens, the Sundarbans, the brick fields, the sea beach, the cantonment and the fort. On foot: 250 cm/s wading in the Padma (half the 500 walk), the bazaar hall, and up the garment factory's stairs to its first floor; about 85 FPS at 1280x720 in the editor's game mode |
| Map layer (editor binaries on the Bengal Delta, PC and `-faketouches`; then the arena) | Both PC targets compile with no compiler warnings in full unity mode. The minimap shows the village round the player with the arrow, the "Village" pill and north; the compass turned with the view (221, between SW and W); `M` opened the full map with the grid, all eleven names and "Village, grid B2", and `M` closed it. On touch the system buttons stand beside the minimap and the compass is top centre. On the arena there is no map layer, `M` does nothing and `Esc` still opens the match menu |
| Lobby (editor binaries, the game's startup, PC and `-faketouches`) | Both PC targets compile with no compiler warnings in full unity mode; `IronveilMap` writes `L_Lobby`. The game opens on the beach stage with the blue hero holding the rifle, the player card ("Zahin"), the map card (the Bengal Delta's picture, description, 1 / 2), Solo chosen, "16 players · bots fill the empty places", and Start reading "Bengal Delta · Solo". Start itself is checked on the emulator (below) |
| Shooting feedback (editor binaries, single player on the test range) | Pistol with spread and recoil zeroed at a bot parked 10 m ahead, aimed with `ironveil.AimAt`: the crosshair was white with the bot 3 m to the side and red on its head and on its chest; two headshots showed red 52 and then 48 over the head (the kill popping larger, the hit marker red), four chest shots showed yellow 26, 26, 26 and 22 fanned apart, and the crosshair went white again once the bot was down; the numbers had faded a second later. The server log's damage matched every number |
| Real terrain and plants (editor binaries, windowless pictures stood on the ground with `ironveil.GoTo`) | Both PC targets compile with no compiler warnings in full unity mode; `IronveilMap` builds with 0 errors in about 40 s and the three navigation checks still find their paths (623, 312 and 794 m). Pictures on a meadow running up to the eastern ridge, from the ridge top (41 m) over Old Town, on a village track (ruts, grass between), on the paved road (edge lines, dashes, cracks), at the Padma, in the tea gardens, at a forest edge, in Old Town (no grass on the paving), at the ship-breaking yard, on the knoll and lying prone in tall grass. About 50 to 75 FPS at 1280x720 in the editor's game mode, against 85 before the ground cover and the new plants |
| Real terrain, plants and shooting feedback on the Android emulator (packaged x64 APK, standalone; Win64 client, Android APKs and the dedicated server all package with 0 errors and 0 warnings; arm64 APK 240 MB, up from 227) | The lobby's Start loaded the Bengal Delta in about 12 s. Stood by `ironveil.GoTo` in the meadow under the eastern ridge, on the paved road, in Old Town and on a village track: the photographed ground, leaf-card trees, rocks, the ground cover (lighter, as on phones), the road's lines and the track's ruts all render, at about 21 to 31 FPS on the emulator. At a bot parked 10 m ahead the crosshair turned red, and a body hit showed a yellow 10 with the white hit marker. Prone in the tall grass worked. The packaged dedicated server brought the map up with no warnings |
| Smaller map, trees and vaulting (editor binaries, windowless pictures stood on the ground with `ironveil.GoTo`) | Both PC targets compile with no compiler warnings in full unity mode; `IronveilMap` builds the 1.5 km map with 0 errors in about 30 s: Old Town keeps its 194 buildings and the port its 405 containers, 39 free-for-all spawns, and the navigation checks find shorter paths (481 m from the brick fields over the bridge to Old Town, 345 m village to cantonment, 499 m Old Town to the port). Pictures under the eastern ridge, from its top over Old Town, on a village track, the paved road, by the Padma, in the tea gardens, at a forest edge, in Old Town, at the ship-breaking yard and among the trees. Stood 1.6 m from a cantonment barracks window, a run and a jump vaulted over the 108 cm sill and through into the barracks; at the next window, a jump after the run had stopped against the wall vaulted too. Two faults found and fixed on the way: a palm frond's last leaflets reached the exact tip, where the sine under a power came out a hair below zero and painted a solid block into the leaf atlas (pale flags on far palms); and a jump just after touching the wall did not vault until pushing toward it counted as running at it |
| The map's story, cover, accuracy, teammates and the tactical UI (editor binaries, windowless) | `IronveilMap` builds with 0 errors: Old Town 166 buildings, 22 ruins and the clock tower square (194 buildings before), the port 273 containers (405 before), 12 abandoned vehicles, 107 power poles and 262 pieces of open-ground cover, both new footbridges (109 m and 56 m), the navigation checks unchanged (481, 345 and 499 m). Pictures of the stranded ship (from its end and broadside), the crash site, the lighthouse, the radio mast, the water tower, the relief camp, the clock tower, the ruined south of Old Town, a checkpoint, the coast road's abandoned traffic, a footbridge, field cover and the port. In Teams mode with friendly fire off, a teammate parked 7 m ahead in line with an enemy 14 m ahead: three aimed shots each traced the enemy behind on the server (20 damage each), none touched the teammate, and no blood showed on it. The touch HUD at 1280x576 with simulated touch: octagonal buttons and stick, square chips, segmented health, bracketed minimap; a red 40 on a headshot |
| House library, thinner map, knock-downs, loot boxes, grenade arc and push, vault icon and animation, water (editor binaries, windowless) | All targets compile with no warnings. `IronveilMap` builds with 0 errors: Old Town 25 houses and 3 ruins round its square, the village 13 homes, the brick fields 66 drying rows, 31,600 instances (70,000 before); `-CatalogOnly` builds `L_HouseCatalog`, whose twelve designs were pictured and checked one by one. In Teams with friendly fire off: an enemy knocked down (its team still standing) and finished with body shots left a loot box of 3 entries; a take converted a second rifle into ammunition; a teammate knocked down was revived in 5 s with 20 HP ("Revive Bot 2", then the Reviving panel); a grenade thrown at an enemy 10 m off showed its red arc and blast ring, did 50 to the enemy 3.25 m from the blast and threw it over at 11 m/s, and pushed the nearby teammate too; the player knocked down showed the red knock bar bleeding. On the phone layout the Vault button showed in front of a barracks window and the run and jump vaulted it; a run into the Padma left a wake of rings |
| The same on the Android emulator (packaged x64 APK, started straight into a Teams match) | Old Town's street and square drawn with the new houses; the barracks window vaulted (over the top at 108 cm); an enemy knocked down and finished left a loot box; a grenade did 50 to an enemy 3.24 m from the blast and threw it over at 11 m/s; the player knocked down showed the knock panel. Win64 and Android packaged with 0 errors and 0 warnings; the dedicated server was not repackaged |
| Lobby lens, inspection panel and fewer homes (editor binaries, windowless; then the Android emulator) | All targets compile with no warnings; Win64 and Android packaged with 0 errors and 0 warnings. `IronveilMap` builds with 0 errors: Old Town 5 buildings round its square, the village 8 homes, 26,477 instances, the navigation checks unchanged (481 and 499 m). In the PC lobby the hero and stage are sharp during four emotes. On the phone build the lobby shows no white halo round the hero, the hero and the floor under them are sharp and only the beach behind is blurred. Inspection in Teams: knocked down and finished by `ironveil.KnockDown self`, the panel showed a teammate with their supplies row, Fire moved to the next teammate ("2 / 3"), the supplies on one line inside the panel, and Aim back. In free-for-all on the phone layout (1280x576, simulated touch) it showed an enemy with only what can be seen and the note that supplies are hidden, with the previous and next buttons beside it |
| Fewer copies of the same object across the map (editor binaries, windowless pictures) | `IronveilMap` builds with 0 errors: the brick fields 9 drying rows and 11 stacks (66 identical rows before) and two kilns (four), the port 122 containers in blocks (210 scattered), the tea gardens 4,531 rows (6,269), two barracks, two bunkers and two towers in the cantonment (three, four, three), three hulls (four), five different relief tents (eight alike), three checkpoints (four), 66 power poles (110), 127 pieces of open-ground cover (159), 4 cars in Old Town (10); 23,761 instances (26,477), the navigation checks unchanged (481, 345 and 499 m). Pictures of the brick yard from the air and on foot, the cantonment, the port, the ship-breaking yard, the relief camp, the tea gardens, the bazaar, Old Town's square and the whole map |
| Loot ecosystem (editor binaries, windowless; then the Android emulator) | Both targets build in full unity mode; Win64 and Android packaged with 0 errors and 0 warnings (arm64 APK 227 MB). `IronveilItems` saved all 36 models; `IronveilMap` builds with 0 errors and 282 pickups chosen by kind of place, the navigation checks unchanged. `ironveil.ItemCatalog` on the cantonment's parade ground: every item lying flat on the floor at its size, guns on their sides, labels in their category colours stacked without overlap, dimmed where nothing carried can use them. Given a 4x, suppressor, vertical grip and extended magazine: the scope opened at 4x, the magazine reloaded to 45, the bag listed them under the rifle; a Vest Lv3 and Helmet Lv2 showed 250/250 and 150/150. A flashbang blinded the player 2.4 s at 13 m (full white, then fading) and a bot facing away 0.9 s; an incendiary burst where it landed and burned a bot 12 m off from 100 to 25 over 7.5 s; smoke rose into a cloud. Walking into a pile took a helmet and a bandage by itself; the nearby list sat under the minimap on the phone layout with Take on each row. A Teams match with 12 bots ran 150 s with no errors. On the emulator: labels, list and toasts on the phone screen, the bag with the rifle's attachments, the incendiary's flames, and the flash logged (1.9 s at 16 m) |
| Smaller map, trees and vaulting on the Android emulator (packaged x64 APK, standalone; Win64 client, Android APKs and the dedicated server all package with 0 errors and 0 warnings; arm64 APK 223 MB, down from 240 with the smaller map) | The lobby's Start loaded the 1.5 km Bengal Delta; stood by `ironveil.GoTo` under the eastern ridge, on the paved road, in Old Town and on a village track, the new trees, ground cover, roads and buildings render. At the cantonment barracks the run and jump vaulted over the 108 cm sill into the window (tucked, the crouch button lit), and two shots at a bot parked 10 m ahead hit its chest for 20 each |
| Before-Phase-5 batch on the Android emulator (packaged x64 APK, standalone; Win64 client, Android APKs and the dedicated server all package with 0 errors and 0 warnings; arm64 APK 227 MB) | The app opens on the lobby (1.2 s to load it); Start loaded the Bengal Delta in 8.5 s as a 16-player solo match. The player started alone in the woods; the minimap, compass and place name show; a tap on the minimap opened the full map ("Brick Fields, grid B5" while spectating, in the first run) and Close shut it; the prone button laid the hero down (lit), the stick crawled, and a second tap got up to a crouch. The first run's spawns (three per place) had the idle player out within a minute; spread spawns fixed it |
| Lobby home screen (editor binaries, windowless at 1280x576 and 1280x720, driven by `ironveil.Lobby`) | The Ironveil module compiles with no warnings in full unity mode. The screen builds with every section in place and nothing overlapping at 20:9 or 16:9. `turn 90` and `turn 180` showed the side and the back with the slung rifle; `tap` opened the emote fan beside the hero; Wave, Salute, Cheer and Spar each played and blended back to the idle. A section's note showed "Coming Soon" over the screen, and Select Mode, the Field Manual and the Quit confirmation opened and closed. Start counted down 5 to 1 on the button while `L_BengalDelta` loaded in the background in about 3 s; the lobby slid away, and `LoadMap` then took 1.25 s (the deploy screen's 1.2 s minimum included) into a 16-player match. Two bugs were found and fixed before the commit: the preloaded world was collected inside `LoadMap` (travel failed back to the lobby) until the world itself was held, and then `LoadMap` crashed on it as a leaked world until it was marked inactive while waiting |
| Lobby home screen on the Android emulator (packaged x64 APK, standalone; the Android APKs package with 0 errors and 0 warnings; arm64 APK 224 MB) | Real touches through adb: a drag on the open floor turned the hero round to the back; a tap on the hero opened the emote fan, on the side the finger landed; a tap on Cheer made the hero throw both fists up and the hint faded. Store showed its "Coming Soon" note; Start counted down on the button ("4 · 11 / 16 players · Cancel"), a second tap cancelled, a third started again; the deploy screen showed (the movie player draws it on Android) and the Bengal Delta match began with 16 alive. Depth of field works on the phone renderer. The callsign read "Operator 1789" (the device reports a generic user name). The deploy screen's map name ran into the picture on the phone (the safe zone moves the text in); it was made smaller afterwards and checked on PC |
| Found in Part 3 | Running the emulator (6 GB of RAM), the packaged server and two packaged PC clients at once took drive C below its 25 GB floor (22.4 GB) for a moment before the space guard stopped the emulator: Windows grew its page file on C to cover the memory. The emulator now runs beside at most one other game process |
| Not checked in Part B | Armour used up completely (the test took it from 50 to 10). A touch swap completing: the emulator's walk stopped short, and the server refused the pick-up button as out of reach; the same swap passed on PC. Bots using items (Part C) |
| Not tested in Phase 3 | Two separate PCs on a real LAN, or a VPS: the exit check ran on one PC over loopback. That the server draws no cosmetics was checked in code (`ShouldPlayCosmetics` is false in `NM_DedicatedServer`), not counted at run time |
| Third-person hero build | Both PC targets compile with no compiler warnings in full unity mode. The `IronveilContent` commandlet builds every asset and both anim blueprints compile with no errors; its only warnings are the editor noting the copied crouch clips' old import records. The Windows client and the Android APKs package with 0 errors and 0 warnings; the arm64 APK grew from 173 MB to 186 MB |
| Third-person hero: single player | Pass, from windowless screenshots (editor binaries). The mannequin holds the rifle over the right-shoulder camera; jogging, strafing, crouch idle and crouch walk animate; the 2× red dot and the 4× scope show, with zoom stepping between them; firing leaves tracers from the barrel; the pistol is held with the pistol animations; death plays a fall. The hitboxes, drawn with `ironveil.DrawHitboxes 1`, cover the body standing and crouched |
| Third-person hero: two clients on a dedicated server | Pass. Each client saw the other's mannequin and weapon, its crouch and its aim pitch. All 8 shots fired from the third-person camera were accepted (no origin rejections). A scoped shot at a crouched player's head did 40 damage, the rifle's head multiplier, so the crouched head hitbox matched on the server |
| Third-person hero: Android emulator | Pass (single player, touch). The third-person view, the Crouch button (lit while crouched), Scope (2× red dot), Zoom (4× scope) and Fire all worked. The log shows the engine failing to memory-map some animation data inside the APK and loading it normally instead (`ForceBulkDataResident`); nothing was missing on screen |
| Third-person hero regression | Free-for-all with 7 bots on a dedicated server: death, the killer in view, then spectating bots, with no warnings. Listen server: the client joined mid-match and all 14 of its shots were accepted. Pickups and the medkit chip still work in single player |
| Found and fixed for the third-person hero | The mannequin aim offsets' pitch axis runs from -1 to 1, not degrees, so any upward look raised the arms fully; the anim instance now sends pitch / 90. Separately, a camera aim would fail the server's origin check (the camera is 2.6 m from the eyes), so shots leave the eyes toward the camera's aim point |
| Third-person hero: packaged dedicated server | Pass. The server copy took the commit, the source engine rebuilt the project's editor modules (the cook loads the anim blueprints' parent class from them), and `IronveilServer` packaged with 0 errors and 0 warnings. The packaged Windows client joined it, showed the mannequin, crouched and scoped, and all 10 of its shots were accepted |
| Not checked for the third-person hero | A real phone, and 16 animated characters on a phone |
| Touch controls build | Both PC targets compile with no compiler warnings in full unity mode. The Windows client and the Android APKs package with 0 errors and 0 warnings |
| Touch controls on PC (`-faketouches`, screenshots) | Pass. The layout (stick, both fire buttons, scope, jump, crouch, reload, weapon cards, top-right buttons) clears the health card. Pick Up appeared at the SMG naming it, the medkit button appeared with its count once one was carried, crouch and scope lit up, and through the scope only the stick, fire, scope and the zoom chip remained. The settings screen opened from the console and from the menu's button |
| Touch controls on the Android emulator | Pass, by injected touches. The sprint lock kept the hero running after the finger lifted, and a tap on the stick stopped it; the run collected the armour and medkit. Tapping the medkit button reached the server ("health is full"), the pistol card switched weapons, crouch, scope (2×) and zoom (4×) worked, and holding Fire while dragging fired 14 rounds as the view turned. The gear opened the settings, a slider drag set look sensitivity to 1.62×, and the value was there after the app restarted. Joined to a dedicated server, all 13 touch-fired shots were accepted |
| Touch controls regression | Keyboard and mouse single player (all the third-person checks), gamepad keys (right-stick click crouches, left trigger and D-pad right give the 4× scope, right trigger fires), and the listen server (14 of the client's shots accepted) |
| Found during the touch controls | The emulator could not save the settings because its app folder held a `shell`-owned `UnrealGame/Ironveil` directory left by an earlier test's `adb push`. Removing it fixed the save; a normal install creates the folder itself. A first windowless PC run also stalled once on opening the settings, and three later runs (with and without simulated touch) did not, so it is put down to a one-off shader compile in the editor binaries |
| Not checked for the touch controls | Two fingers at once (adb drives one finger), and the feel and button positions on a real phone. The packaged server was not rebuilt: nothing replicated changed |
| Phase 4 Part C build | The editor target compiles with no compiler warnings in full unity mode. `IronveilBotBrain` compiles ST_Bot with no errors. `IronveilArena` places 173 boxes, 40 spawns and 32 pickups, builds the navmesh in 0.1 s, and finds every checked path (west to east end 148 m, the tower top, and inside and on the roof of all four buildings). Both commandlets give the same result when run again |
| Phase 4 Part C: bots on the arena (single player, editor binaries) | 16-player free-for-all: fighting began right after the start, bots took 30 pickups and healed, and the match ended with one survivor (in 32 to 88 s over three runs). Co-op soak with 6 bots set not to fire, 4 minutes: 43 pickups taken, 98 roams, 0 stuck moves |
| Phase 4 Part C: dedicated server (editor binaries, two PC clients, bots to 16) | Free-for-all: both clients were in the lobby, the match started with 16 (2 humans, 14 bots), results came after 48 s, and the server restarted with both rejoined. Teams: two full matches in 4 minutes (96 s and 81 s), each won by eliminations and restarted. Bots took cover 30 times, went to gunfire 48 times, hunted 7 times and healed 15 times; shots at teammates were blocked. 0 stuck moves, no errors on the server or either client |
| Phase 4 Part C: 150 ms ping and 2% loss | Pass (`-PktLag=75 -PktLoss=2` on the server and both clients; measured ping about 230 ms). Two free-for-all matches ran to their results, both clients rejoined after the restart, and the last bot found the idle human. No errors |
| Phase 4 Part C regression | Co-op on the test range (no navmesh): the bots hold, turn and fight as before, and Defeat shows |
| Phase 4 Part C packaged builds | The Windows client and the Android APKs package with 0 errors and 0 warnings (the arm64 APK is 186 MB). The source engine rebuilt the project's editor modules and `IronveilServer` packaged with 0 errors and 0 warnings |
| Phase 4 exit check on the packaged server (Android emulator and two packaged PC clients, bots to 16) | Pass. **Free-for-all:** the lobby held all three, every match started with 16 (3 humans, 13 bots) and ended with one survivor, and the server restarted with all three back; four matches over two runs. **Teams:** two matches in 4 minutes (116 s and 92 s), each won by eliminations and restarted, with shots at teammates blocked. The phone showed the arena, the touch HUD and the kill feed, spectated a bot after dying, and its shots were accepted. 0 stuck moves, and no game errors on the server, the PCs or Android |
| Found and fixed on the packaged server | A Teams match ran to its time limit: the last bot kept walking from ammo box to ammo box, because ammo has no small carry limit, and after taking cover it forgot where its enemy was. Bots now fetch ammo only for a carried weapon with under two magazines in reserve, and go back to where they last saw an enemy. Separately, the Android emulator's disk image on C: grew fast enough to take the drive below the 25 GB floor before the space guard stopped it; the image now lives on D:, the guard checks every 2 s, and the emulator is never run beside builds |
| Found and fixed during Part C | A bot killed between its controller's tick and its StateTree's tick left the tree with nothing to enter ("Failed to select root state"); the tree now stops on the death event, and restarts if it ever stops by itself. Two stuck moves were at the top of a roof ramp that ran along the wall, where the ramp's side met the roof's edge; the ramps now climb straight onto the roof. In Teams the last two bots never found a human waiting at the far end, so the match would have run to the time limit; bots now hunt after 15 s without contact and go to gunfire they hear. Duplicating Template_Default through AssetTools failed whenever an earlier L_Arena existed (its cached file check), so the commandlet duplicates the world straight into a fresh package. StateTree also requires instance data on every node, even an empty struct |
| Map reorganised: places, roads and their ends (editor binaries, windowless pictures from still cameras and on foot) | The editor target compiles with no compiler warnings; `IronveilMap` builds with 0 errors: 34 roads, their ends 30 at junctions, 6 running on, 6 at bridges, 10 at yards and gates and 16 rounded off, no road ending on the side of one that gives way to it; Old Town 26 houses and 3 ruins, the port 478 containers, the brick fields 51 rows and 35 stacks; the three navigation checks find their paths (481, 345 and 499 m). Pictures: the cantonment from the air and at its gate, the Padma Bridge's approach, the main street meeting the highway square with flared curbs, Old Town from above and in its lanes, the launch ghat, the fort's gate and garden, the port from the air and at its west gate, the brick fields, the ship-breaking yard's apron, the village, a farm track into its yard, a footbridge's ramp, the tea factory's road, the football ground and the North Bridge's approach. Found and fixed on the way: the Padma Bridge's road ran through the cantonment's fence; a storm-felled power pole lay across a road on its crossarm; a branch the same class as the road it joined showed through it; Old Town's houses could not front the main and cross streets once the streets narrowed |
| Weapon, gear and loot UI redesign (editor binaries, windowless at 1280x720 and at 1280x576 with touch; then the Android emulator) | Both PC targets build in full unity mode with no compiler warnings (the full-unity build caught the loot box's helpers clashing with the loot layer's; they now live in a named namespace). Win64 and Android packaged with 0 errors and 0 warnings (arm64 APK 228 MB), carrying the map reorganisation and the accuracy retune as well. On the football ground: the weapon card showed 45 / 225, "5.56 mm · Auto", the red dot and extended magazine pictograms and a pip per round, and Reloading in amber with the pips filling; helmet Lv2 and vest Lv3 chips; toasts "+1 Red Dot Sight" and "Backpack Lv2 Equipped". With every item laid out: no names over the items on the ground, the Nearby list headed by the DMR that Interact would take, "E  Swap" on PC and Swap on touch, matching the prompt "E: Swap for DMR" (two guns equally near had been ordered differently by the list and the prompt). The bag: both weapon cards with their own slots (red dot and extended magazine bright on the rifle, the pistol's three empty), Helmet Lv2 150 / 150, Vest Lv3 250 / 250, Backpack Lv2 carries x2, eight kinds in two rows, "Extended Magazine" on two lines above its count. In free-for-all a bot eliminated 1.4 m ahead left its crate on the floor (an earlier picture showed it raised off the ground), and the crate's window listed the rifle and 600 rounds in the new rows under "2 items", its world prompt hidden while open. The compass's marks and backing faded out at both ends. On the emulator: the same weapon cards, gear chips, ground loot with Swap rows, the bag and the opened crate on the phone screen; no game errors (only the I/O dispatcher's memory-map fallback lines, as in the previous build) |
| Whole-map walk and placement check (editor binaries, windowless; `ironveil.WalkRoutes` at double speed, `ironveil.AuditMap`) | Both PC targets build in full unity mode with no compiler warnings; `IronveilMap` builds with 0 warnings and lays out 257 routes. The first full walk passed 454 of 556 walks and found: cupboards standing behind back doors (12 houses), a veranda post in the middle of the bungalows' steps, the roof stair houses' 57 cm way out (narrower than a player), the bazaar's stair climbing into its solid roof past a column, the fort's stair arriving by a 40 cm lip, the open hulls' stairs starting behind their end bulkhead with their floors under the mud, walkway spans 54 cm apart where a bank fell away, the checkpoints' 40 cm gaps (no chicane at all), the manor wings' eaves reaching into its stair, and a launch ghat's steps buried in a level bank. The audit found pickups inside counters, tents (which leaned outward like a V), containers, a hut and a ferry's cabin, loot floating on hill slopes at the crash site and under the ground at a checkpoint, and the port's 4.2 m deep basin with no way back up its quay. After the fixes: 512 of 514 walks pass, both ways (every building's entrance and every flight to its top floor or roof, the towers, bridges, walkways, jetties, ghats, checkpoint chicanes, garden gates and ways out of the rivers, ponds and sea); the two left end against a mangrove's trunk. The audit finds no box standing on the ground with a corner in the air, none of 683 pickups inside anything or over nothing, and no blocked spawn point among 62. Pictures walked up a town house, the manor, a stair tower, the bazaar and the fort show the railings following each flight and round each well. Win64 and Android packaged with 0 errors and 0 warnings (arm64 APK 228 MB); on the Android emulator the same check walked both stair towers, the bazaar's roof stair and a town house to its top floor, there and back, 8 of 8, with no game errors |
| Stairs for two abreast (editor binaries, windowless; `ironveil.WalkRoutes` alone, `pair` and `pass`) | Every stair core, stair tower and straight flight widened to 1.8 m, landings as deep, 2 m clear in front of each core. `IronveilMap` builds with 0 warnings, lays out 335 routes, and nothing solid stands in any of 1,334 kept-clear spaces. Walking two abreast up and down every climb (166 routes) first passed 162: the cut-open hulls' stair started too close to its bulkhead and arrived on too short a landing; after moving it those four pass too (166 of 166 side by side), and 166 of 166 pass with the two players passing each other. The full walk, alone, passes 670 of 670 walks (335 routes, there and back) |
| Road walks round what stands on roads (editor binaries, windowless) | `IronveilMap` builds with 0 errors; the road walks cover 7,020 of 7,178 m of road in 50 stretches, round 16 things on roads on purpose (abandoned traffic, three checkpoints, the cantonment's gate boom, Old Town's parked cars); all 104 road walks pass (84, then the 20 on Old Town's streets after its cars were registered); the road check finds no faults but the four natural grade breaks; nothing stands before any of 1,323 doors and windows; the placement audit finds 0 faults (600 pickups, 54 spawn points); pictures of the fuel station's tanker clear of the track and an Old Town street clear |
| House frontages, woods thinned into copses, balconies, and the whole road network (editor binaries, windowless pictures; road check in the generator) | Both editor builds compile in full unity mode with no compiler warnings; `IronveilMap` builds with 0 errors. Frontages: 28 forecourts and paths to roads, each pictured from above, from the side and on foot, and every catalog design. Trees: 1,187 trees in copses (plants and rocks over the land 3,581 before, 1,532 after), every tree at least 7.5 m from the next, pictured before and after in eight woods. Balconies: every one with a door, staggered, pictured in the catalog and on the map. Roads: the new road check found ground through the tarmac (up to 1.1 m), verges in the air (up to 1.7 m) and grades up to 65% on 13 roads; after the fixes it finds none, and nothing steeper than 22%. All 68 road ends and the remaining four grade breaks were pictured. Nothing solid stands before any of 1,323 doors and windows, the four navigation checks find their paths (427, 289, 297 and 496 m), the placement audit finds 0 faults (600 pickups, 54 spawn points), and the full walk passes 742 of 762 walks (381 routes there and back): every building, stair, balcony, bridge and bank route passes; the 20 that stop are the new end-to-end road walks, blocked by things standing on roads (abandoned traffic, checkpoints, a yard's gate, and three misplaced: Old Town's parked cars in the middle of the streets, a haystack on a farm track, a boat across a track), dealt with in the next update |
| Trees rebuilt and every road end checked (editor binaries, windowless; the house catalog's plant row from near, middle and gameplay range; every one of the 68 road ends from above and on foot, before and after) | Both editor builds compile with no compiler warnings; `IronveilMap` builds with 0 errors in about 30 s (the one warning is the crowd manager's, already there). Trees: 15 plants of 1,300 to 5,800 triangles near, 700 to 1,800 in the middle LOD and 96 to 480 far, every big tree 13 to 20 m tall; pictures of each at close, 30 m, 80 m and 120 m and of the big trees' bark and from under their crowns, checked round by round until the crowns were full from every side. Roads: the first pictures found the main road's crumbled verge and edge band across side roads' mouths, broken and offset edge lines at highway junctions, verge wedges at flare corners, a raised lip with a shadow where tracks met roads on a slope, and ten ends stopping short of the yard, forecourt or door they serve (four farm tracks outside their yard walls, the police post, the forest office, the brick yard, the tea manor, the cantonment's parade ground); a first fix's sliver-filling made shelves at oblique junctions and a slab on a track, and was cut back to paved roads at narrow angles. After: all 32 junctions meet edge to edge, every end reaches what it serves, nothing solid stands before any of 1,334 doors and windows, the placement audit finds 0 faults (594 pickups, 51 spawn points) the navigation checks find their paths (427, 289, 297 and 496 m), and the full walk passes 670 of 670 walks (335 routes, there and back) with the new trees and roads |
| Floor plans and windows by room (editor binaries, windowless; plans drawn from the generator's `Plan|` log at Verbose) | Both editor builds compile in full unity mode with no compiler warnings; `IronveilMap` builds with 0 errors. Every design's floor plans were drawn and reviewed: central-hall, side-hall, great-hall, great-room, corridor, open and cottage plans, box rooms, en-suites, dressing rooms and suites, a bath on every floor of bedrooms. Window audit of the 103 enterable buildings: 980 windows and 166 doors, none with a blank front or a floor without windows; before, the frame of a side-hall house's front door stood beside its opening (the user's picture) and the palace had lost every window to its own podium; both fixed. The walk check passed 1,028 of 1,030 walks, the two failures the manor's top-floor route ending on its gallery railing (now ending on the landing; all 14 manor walks pass). The placement audit found 3 pickups spread into a wall or furniture; loot inside rooms now lies within 25 cm of its spot and is placed with its whole spread clear: 0 faults, 490 pickups, 54 spawns. Nothing solid stands before any of the 980 doors and windows |
| UI overhaul build | Both PC targets compile with no compiler warnings. Android packages with 0 errors, and the fonts and their licences are staged inside the package |
| UI overhaul screens | Checked from windowless screenshots on PC: main menu and its intro, countdown, Waiting for Players, HUD in a fight, reload bar, damage arc, vignette and health trail, death banner and kill feed, hit and kill markers, match menu, Victory, Defeat, and the touch layout with Aim and Sprint lit. On the Android emulator: menu, touch HUD while firing, the Aim highlight, low ammo, Defeat. The fonts load on both. No errors in any log |
| Regression after the UI overhaul | Single player (death, then Defeat), listen server (27 of the client's shots accepted), dedicated server (waiting, a friendly-fire kill, Victory) |
| Not checked for the UI | A real phone: frame cost of the menu's 3D backdrop and of the UI, and the safe zone on a real notch (the emulator's camera cutout moved the menu inwards as intended) |

A phase is complete only when its exit checks in [ROADMAP.md](ROADMAP.md) pass on a real build.
