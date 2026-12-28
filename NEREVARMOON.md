# NerevarMoon engine (OpenMW 0.51.0 + additions)

Built for Windows by the workflow "NerevarMoon Engine" (release `nerevarmoon-build-N`). Everything here is
additive: a stock OpenMW mod keeps working, a mod that uses these additions needs this build.

## Lua API additions
- `animation.addVfx(self, model, {offset = util.transform})`: the model placed in the bone's space;
  marker `animation.vfxOffset`.
- `animation.hasBonePhysics(actor, bone)`: is the node driven by the bone physics solver
  (`<model>.physics.yaml` chains, e.g. flail chains).
- `animation.getBoneTransform(actor, bone) -> util.transform | nil`: world transform of a bone of the
  actor's current model. It is the pose drawn this frame, so a camera placed from it lands one frame later.
  The matrix includes the actor's scale (a bone-local offset scales with race height). Read only; nil if
  the bone or the model is missing.
- `animation.setHeadHidden(self, hidden)`: player only (error otherwise). Hides the head, hair and helmet
  parts from the main camera; they keep casting shadows and show in water reflections. Kept across
  equipment changes and rebuilds, cleared when the player switches to first person view. A new player
  model (game load, new game, chargen race/sex/head/hair change) starts with the head shown, so Lua calls
  it again. Applied at the start of the next frame. Marker `animation.bodyview`.

## Engine changes for Bodyview (all marked `NerevarMoon` in the code)
- `mwrender/vismask.hpp`: `Mask_PlayerHidden = (1 << 21)`.
- `mwrender/renderingmanager.cpp`: the main camera cull mask leaves out `Mask_PlayerHidden`; the shadow
  casting mask takes it with `Mask_Player`; `ShadowManager::setShadowOnlyMask(Mask_PlayerHidden)`.
- `components/sceneutil/shadow.*`, `mwshadowtechnique.*`: `setShadowOnlyMask`, bits the shadow pass casts
  even when the viewing camera culls them (the shadow cull starts from the viewing camera's mask).
- `mwrender/water.cpp`: reflections at detail 4+ draw `Mask_PlayerHidden` with `Mask_Player`.
- `mwrender/npcanimation.*`: `setHeadHidden`, re-applied in `addOrReplaceIndividualPart` and `rebuild`.
- `mwrender/animation.*`: `getBoneWorldTransform`.
- `mwlua/animationbindings.cpp`, `files/lua_api/openmw/animation.lua`: the bindings.
- `mwmechanics/character.cpp`: with the Static camera and head tracking on, the player's spine pitch factor
  is 1 for every weapon state (stock: ranged attacks only), so arms and weapon follow the look pitch.
  The bend is capped at 50 degrees of look pitch (factor 50/|pitch| beyond), so looking straight down keeps the
  shoulders behind the head camera.
- `mwmechanics/character.cpp`: with the Static camera and head tracking on, the player skips the turn animations
  (`turnleft`/`turnright`) like first person: the mouse turns the body and started a cut turn on every move.

## Jolt Physics (branch nm-jolt, sub-project 1 of the ragdoll work)

- Jolt Physics v5.6.0 (MIT) fetched in `extern/CMakeLists.txt`, static, SSE4.2 only.
- `apps/openmw/mwphysics/joltworld.*` and `joltshapes.*`: a Jolt world beside Bullet. Bullet keeps actors, rays,
  projectiles and the navmesh. Jolt gets a copy of the loaded terrain and of the static World/Door objects
  (converted from their Bullet shapes) and simulates dynamic bodies only.
- `World::doPhysics` steps Jolt at 1/60 s after the actors and moves the simulated objects with `moveObject` and
  `rotateObject`; a body that falls asleep becomes a normal object again.
- `[Physics] jolt = true` (settings-default.cfg); false creates nothing.
- Lua (global): `world.physicsAvailable`, `world.physicsSetDynamic(object, velocity|nil)`.

## Lua timing log
- Setting `[Lua] lua timing log = false`. With `true`, every 600 frames `openmw.log` gets the real time
  (`std::chrono::steady_clock`) spent per Lua script and handler, summed over all instances of the script:
  `NMLUA|frames=<f>` followed by up to 40 lines
  `NMLUA|<script>|<label>|calls=<n>|ms_total=<x>|ms_per_frame=<y>|ms_max=<z>`, sorted by `ms_total`.
- Labels: engine handler name (`onUpdate`, `onFrame`, `onHit`...), `event:<event name>`, `timer`, `callback`
  (async callbacks and every other call), and the script `[gc]` for the Lua GC step of `gc steps per frame`.
- Only the outermost call counts when calls nest. Unlike the F10 Lua profiler (instruction counts, slows Lua
  down a lot) this is wall time, with two clock reads per call when on and one boolean test when off.
- Code: `components/lua/luatiming.*`, `LuaUtil::call(ScriptId, ...)` in `luastate.hpp`, labels in
  `scriptscontainer.*`, flush in `mwlua/luamanagerimp.cpp` (`LuaManager::update`).

## Hit outcome, knockdown, time scale (P5)
- Local event `NMHitResult` (marker `types.Actor.hitResult`): sent from `HitAction` in `mwlua/types/actor.cpp` right
  after `Class::onHit` applied the hit, to the victim and to the attacker if it has Lua scripts. Fields: `victim`,
  `attacker`, `damage` (health removed), `killed`, `blocked`, `critical`, `knockdown`, `successful`, `sourceType`,
  `weapon`. `critical` and `blocked` come from `Npc::hit` / `Creature::hit` through two new arguments of
  `LuaManager::onHit`, so the `Hit` event table also has `critical` and `blocked`.
- `types.Actor.isKnockedDown`, `isKnockedOut`, `knockDown` (queued `KnockDownAction`, sets
  `CreatureStats::setKnockedDown`; the knockdown animation decides the duration).
- `types.Actor.setTimeScale(actor, 0..2)` / `getTimeScale`: `CreatureStats::mTimeScale` (not saved) multiplies the
  duration of the actor's `CharacterController::update` (`mwmechanics/actors.cpp`), its turning and the walking,
  swimming and flying speed queued to the physics (`mwmechanics/character.cpp`). AI decisions run at normal speed.

## OpenMW-CS: "Game" view (branch nm-cs)
Built alone by the workflow "NerevarMoon CS" (tag `nm-cs-build-N`, release `nerevarmoon-cs-build-N`). The game itself
is not changed.

- The lighting button of the 3D view has a fourth mode, "Game", beside Day, Night and Bright. It shows light, fog, sky,
  water opacity and distant terrain as the 0.51 engine draws them. The other three modes look as before.
- A bar under the view sets Time (0..24), Weather (the 10 weathers, with the chances of the region), Distance
  (0..50 cells of distant terrain) and Game fog. All views of a document share these values. No record is changed.
- The values come from the `fallback=Weather_*` and `fallback=Water_*` entries of `openmw.cfg`, and from
  `defaults.bin` and `settings.cfg` of the game, which are only read.
- Two depth ranges, split at 8192 units, keep near objects free of z-fighting with terrain many cells away.
- Differences from the game: at most 8 lights per object, no shadows, moons, sun glare, water reflections,
  precipitation, distant objects or RTX. The water has the look and the opacity (`Water_World_Alpha`) of the simple
  water of the game, also when the game is set to its water shader.
- "Run OpenMW" does not work in this package: the editor starts `openmw.exe` from its own folder
  (`apps/opencs/model/doc/runner.cpp`), and the package does not contain it. Start the game from MO2 instead.
- The shaders are those in the folder of the editor, so shader edits made in the folder of the game do not show.
- Code: `components/weather/*` (formulas), `apps/opencs/model/doc/gameview.*` (state),
  `apps/opencs/model/world/gamesettings.*` (settings of the game), and in `apps/opencs/view/render` `gameviewbar.*`,
  `gamesky.*`, `depthsplit.*`, `farcells.*` and `farterrain.*`.
