# NerevarMoon engine (OpenMW 0.52.0 + additions)

Built for Windows by the workflow "NerevarMoon Engine" (release `nerevarmoon-052-build-N`). Everything here is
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

- `animation.setBoneOverride(self, bone, {rotation=, offset=} | nil)`, `animation.clearBoneOverrides(self)`: a turn
  and an offset on top of a bone's animation, in the actor's local space. Marker `animation.boneOverride`.
- `animation.setLegIK(self, {pelvisDrop=, left={position=, yaw=, normal=, lift=, weight=}, right={...}} | nil)`:
  two-bone leg IK and pelvis drop, solved by the engine. Marker `animation.legIK`.
- `animation.getLegIK(actor) -> {left={animatedPosition=, position=, yaw=}, right={...}} | nil`: the feet as drawn.
  All three are documented in `files/lua_api/openmw/animation.lua`; example in
  `docs/nerevarmoon/leg_ik_example.lua`.

## Procedural locomotion (branch nm-locomotion)
- Frame order: Lua `onFrame`, queued Lua actions, animation times, physics (the actor moves), update traversal
  (keyframes write the bones), draw together with Lua `onUpdate`. A bone rotation computed by a script therefore
  misses the movement of its own frame, and a planted foot would slide by one frame of walking. The script gives world
  goals instead and the engine solves the legs inside the update traversal, where the actor's position and the
  animated pose are those of the frame being drawn.
- `components/sceneutil/legik.*`: the maths, no scene graph; tests in `components_tests/sceneutil/testlegik.cpp`.
  The knee keeps the bend plane of the animation. Near full extension it turns to the front of the foot and the last
  4% of the leg length is approached asymptotically: a foot can stop up to about 1 unit short of a goal at the limit
  of the leg, so lower the pelvis rather than stretch the leg.
- `mwrender/bonecorrection.*`: `BoneOverrideController` (overrides, pelvis drop on `Bip01`) and `LegIkController` (on
  each thigh, solves after the leg's own controllers have run). The legs are solved in object space, because the
  actor's scale (race height and weight) is uneven.
- `mwrender/animation.*`: `addBoneCorrections()` puts them in the callback chains after every `resetActiveGroups()`.
  Without a script call nothing is added. `NpcAnimation::acceptsBoneCorrections()` leaves out first person.
- `setBoneOverride` is a new implementation of the one of e8bf08b46c, removed by 3ba50e074f with the whole Lua combat
  API. The old one used `RotateController`, whose offset is turned by the bone's own rotation: "down" on a pelvis was
  not down.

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
  (async callbacks and every other call), and the script `[gc]` for the Lua garbage collector. 0.52 collects on the
  Lua worker thread between frames, so with `lua num threads` above 0 the `[gc]` time is not frame time.
- Only the outermost call counts when calls nest. Unlike the F10 Lua profiler (instruction counts, slows Lua
  down a lot) this is wall time, with two clock reads per call when on and one boolean test when off.
- Code: `components/lua/luatiming.*`, `LuaUtil::call(ScriptId, ...)` in `luastate.hpp`, labels in
  `scriptscontainer.*`, flush in `mwlua/luamanagerimp.cpp` (`LuaManager::update`).

## Hit outcome, knockdown, time scale (P5)
- Local event `NMHitResult` (marker `types.Actor.hitResult`): `HitAction` in `mwlua/types/actor.cpp` applies the hit
  and sends the event through `LuaManager::addLateAction`, when every queued action of the frame has run. In 0.52 the
  Lua hit handler (`data-mw/scripts/omw/combat/local.lua`) decides the knockdown and queues it after the hit. It goes to
  the victim and to the attacker if it has Lua scripts. Fields: `victim`,
  `attacker`, `damage` (health removed), `killed`, `blocked`, `critical`, `knockdown`, `successful`, `sourceType`,
  `weapon`. `critical` and `blocked` come from `Npc::hit` / `Creature::hit` through two new arguments of
  `LuaManager::onHit`, so the `Hit` event table also has `critical` and `blocked`.
- Local event `NMSpellHit` (marker `types.Actor.spellHit`): a spell reached an actor, dead ones included. Sent to the
  target and to the caster. Fields: `caster`, `target`, `spell`, `range` (`self`, `touch`, `target`), `effects`
  (`id`, `magnitude`, `attribute`, `skill`), `hitPosition`, `direction`, `exploded`. The engine sends it from
  `CastSpell::inflict` (`LuaManager::onSpellHit`); 0.52 inflicts bolts and explosions from Lua, so
  `data-mw/scripts/omw/spellcasting/common.lua` (`sendSpellHit`) sends the same event for those.
- `types.Actor.isKnockedDown`, `isKnockedOut`, `knockDown` (queued `KnockDownAction`, sets
  `CreatureStats::setKnockedDown`; the knockdown animation decides the duration).
- `types.Actor.setTimeScale(actor, 0..2)` / `getTimeScale`: `CreatureStats::mTimeScale` (not saved) multiplies the
  duration of the actor's `CharacterController::update` (`mwmechanics/actors.cpp`), its turning and the walking,
  swimming and flying speed queued to the physics (`mwmechanics/character.cpp`). AI decisions run at normal speed.

## Simulated hair (branch nm-hair)
- A hair model with `<model>.hair.json` next to it (`meshes/x/loose.nif.hair.json`) is simulated: locks fall on head,
  neck, trunk, arms and shoulder plates of the actor who wears it. Without the file nothing changes.
- The bones of the locks come from the hair NIF and are grafted onto the actor's skeleton (`sceneutil/hairhelmet.*`,
  called from `sceneutil/attach.cpp`). They must be children of `Bip01 Head`, listed in the skin of the shape `Hair`, and
  the root node of the file must not be named `Hair...`.
- `components/sceneutil/hairsolver.*`: XPBD solver, 60 steps a second with 6 sub-steps, metres with Y up. It is the solver
  of `nmtools/cloth-studio/src/hair/HairChainSolver.ts` line by line: change both, then compare with
  `tools/hair_golden.ts` (2160 of 2160 steps bit-equal).
- `components/sceneutil/hairworn.*`: capsules for the body and points on the outer side of pauldrons, measured from the
  meshes the actor wears at rest. About 60 ms, then about 30 ms to drape the hair: done once per outfit on the work queue
  and shared by all actors who wear the same. Until it is done the hair falls on a bare body.
- `components/sceneutil/hairphysics.*`: reads the json, runs the solver after the pose of the body (update callback of the
  `Skeleton`), writes the bones. Far from the camera (`BonePhysicsController::isFar`) the hair lies as it was draped.
- `NpcAnimation::updateParts` hands over what is worn; `RenderingManager::update` hands over wind speed (times 10 m/s, none
  indoors) and storm direction.
- Cost: 0.2 to 0.4 ms per actor and step on a Ryzen 9 7940HX.
- Not there yet: contact with cloaks, `_hh.nif` models for closed helmets, creatures.

## Simulated cloaks (branch nm-cloth)
- A cloak model with `<model>.cloth` next to it (`meshes/x/iron.nif.cloth`) is simulated: it falls on 20 capsules fitted
  to what the actor wears, on the ground and on itself. Without the file nothing changes.
- It is worn as the body part `Tail` of a CLOT. Humans have no such node: `NpcAnimation` then hangs the part from `Bip01`,
  which is enough for a skinned mesh. The shapes must be named `Tail...`, the root node of the file must not.
- The 45 bones `NMCloth 00` to `NMCloth 44` are children of `Bip01` in the NIF and are grafted onto the actor as those of
  the hair. The cloth moves the bones, the engine skins the mesh.
- `<model>.cuts` names another model for each cuirass (lines of a key and a model below `meshes`, `-` no cuirass, `*` any
  other): a cloak is cut to lie under the pauldrons of one armour.
- `components/sceneutil/clothsolver.*`: XPBD solver, 60 steps a second with 4 sub-steps, metres with Y up. It is the solver
  of `nmtools/cloth-studio/src/xpbd` line by line: change both, then compare with `tools/cloth_golden.ts` and
  `nmtools/cloth-engine-test/golden.cpp` (1800 of 1800 steps bit-equal).
- `components/sceneutil/clothworn.*`: the capsules, 4 to 8 ms per outfit on the work queue, shared by actors who wear the
  same. `clothphysics.*`: the actor; it uses the outfit, wind and queue of `hairphysics.*`. Far from the camera
  (`BonePhysicsController::isFar`) the cloak only follows the body.
- Cost: 0.6 to 1.4 ms per actor and step on a Ryzen 9 7940HX, on the main thread.
- Not there yet: slopes and stairs under the hem (the ground is a plane at the feet), contact with hair, creatures.
