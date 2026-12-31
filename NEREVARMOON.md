# NerevarMoon engine on openmw-rtx

Branch `nm-rtx-2612`: branch `nm-rtx` at `97bcd2d5a8` with the tag `rtx-v26.12.5` of xorza/openmw-rtx (`bb3d6e0e29`, Vulkan ray tracer) merged into it by `5c1d2f2d36`, and the NerevarMoon commits made since. `nm-rtx` is the tag `rtx-v0.4.5` (OpenMW 0.53) plus one squash commit of the NerevarMoon engine additions from branch `nm-jolt` (`f4bec41444..88c0458a58`, OpenMW 0.51 line) and the commits after it.

Lua API added by the fork: `types.Actor.knockDown/isKnockedDown/isKnockedOut`, `types.Actor.setTimeScale/getTimeScale`, `types.Actor.sever/isSevered/isRagdoll/setLowerBodyLocked`, event `NMHitResult`, `animation.getBoneTransform/hasBonePhysics/setHeadHidden`, `animation.addVfx` option `offset`, `camera.setStaticHeadTracking`, `world.physicsImpulse/physicsSetDynamic/isRagdoll`, `core.weather.setSoundGain(gain)`, `core.weather.setRainLook(streak, haze, mx, my)` (RTX only: carried through `WeatherResult` and `Rtx::WorldReading` to the tracer). Engine side: Jolt Physics ragdolls and knockdown (`[Physics] jolt`), dismemberment, bone physics chains (`<model>.physics.yaml`), Bodyview (`Mask_PlayerHidden`), `[Lua] lua timing log`.

Patches to the ray tracer: the eye's view mask skips `Mask_PlayerHidden` (`renderingmanager.cpp`) and the world walk places it as `Rtx::InstanceClass::ShadowOnly` on `MASK_SHADOW_ONLY`, the sprite bit, which the eye's ray drops and every other ray keeps (`mwrender/rtx/classmasks.hpp`, `components/rtx/shaders/scene.h`): the hidden head still shadows the ground; an occluded window keeps the game running (`components/sdlutil/sdlvideowrapper.cpp`); a blended sheet's own emissive colour keeps the rasterizer's level instead of the tracer's `EMISSIVE_INTENSITY` gain of 8 (`Rtx::sheetGlowShare` in `components/rtx/scene/material.hpp`, applied by `materialresolver.cpp`), so Morrowind's sparks, smoke, blood and dust stop lighting the room; glow maps and opaque glowing surfaces keep the gain; a lamp's intensity and flame size stop growing at a recorded radius of 512 while its reach still follows the record (`sIntensityRadiusCap` in `components/rtx/mirror/lightbuilder.cpp`), so the content's fill lights of 768 to 4096 units (`red_3000`, `lava_light_4096`, the `blue water ref` records beside every waterfall) tint instead of flooding; the rain haze from `core.weather.setRainLook` scales the air's extinction by `1 + 1.5 * haze` (`describeWorld` in `components/rtx/world/frameworld.cpp`); its streak strength draws rain streaks on the lens after the tone pass (`RainLensPass`, `shaders/display/rainlens.comp`, the 0.51 `nm_rain.omwfx` formulas): on a frame with streaks of 0.01 or more the curve writes the pass's own image and the pass writes the shown picture, otherwise nothing is dispatched.

CI: `.github/workflows/nerevarmoon-rtx.yml` builds the Windows package on every push to `nm-rtx`, `nm-rtx-rain` and `nm-rtx-2612`, uploads it, runs the host tests (`omw release test components-tests`, suites `RtxAirStateTest`, `RtxSeaPacerTest`, `RtxFrameWorldTest` and one test of `RtxSkyBuilderTest`) and publishes the release `nerevarmoon-rtx-build-N`. A failing test stops the release; the package stays on the run as an artifact.

Next rtx tag: `git fetch rtx --tags`, then on `nm-rtx-2612` `git merge rtx-vX.Y.Z`, resolve, commit, push. A merge and not a rebase: the branch already holds the merge of `rtx-v26.12.5`, so git compares with that tag, and a rebase would replay every NerevarMoon commit and drop the conflicts resolved in `5c1d2f2d36`.

## Air state (branch `nm-rtx-2612`)

A script states what the air, the clouds, the sea and the ground's wetness are like, over what the weather records. A neutral state leaves the frame as the weather alone draws it. RTX only: the rasterizer stores the state and reads none of it.

Lua, in `core.weather` (documented in `files/lua_api/openmw/core.lua`):

- `setAir(table)` writes the named fields and keeps the rest. Numbers are clamped, and NaN reads as neutral. An unknown field, a value of the wrong type or a read-only table raises an error. The write lands on the main thread.
- `getAir()` returns a copy of the state as the engine holds it.
- `resetAir()` puts every field back to neutral. A new game and a load do the same (`WeatherManager::clear`); no save holds the state.

| field | range | neutral | drawn by |
|---|---|---|---|
| `fogDensity` | 0.25 to 4 | 1 | fog extinction (`describeWorld`) |
| `fogLift` | 0.25 to 4 | 1 | fog layer height (`describeWorld`) |
| `fogEven` | 0 to 1 | 0 | even share of the fog (`describeWorld`) |
| `shaftGain` | 0.5 to 2 | 1 | sun and moon light in the air (`fog.glsl`) |
| `seaHeight` | 1 to 40 | 9.4 | the sea (`SeaPacer`) |
| `seaWavelength` | 150 to 900 | 420 | the sea (`SeaPacer`) |
| `cloudDepth` | 0 to 1 | 0 | the slab a sky ray marches through (`cloudSlab`) |
| `cloudDensity` | 0.25 to 4 | 1 | the slab's extinction, in full at a `cloudDepth` of 1 (`cloudColumnDepth`) |
| `cloudShadow` | 0 to 1 | 0 | sun and moon light at surfaces, in the air and in water (`cloudShadeToward`) |
| `cloudRoll` | 0 to 1 | 0 | where the cloud sheet is read: deck, slab and shadow (`cloudRolled`) |
| `dustDensity` | 0 to 4 | 0 | nothing yet |
| `dustHeight` | 0.5 to 16 | 4 | nothing yet |
| `dustColour` (`util.vector3`) | each 0 to 1 | (0.55, 0.42, 0.30) | nothing yet |
| `motes` | 0 to 1 | 0 | nothing yet |
| `wetness` | 0 to 1 | 0 | nothing yet |
| `puddles` | 0 to 1 | 0 | nothing yet |

The fields marked "nothing yet" are stored and written to the frame block (`VisibilityConstants::mNmAir`), and no kernel reads them.

Path of a value: `Sky::AirState` (`components/sky/airstate.hpp/.cpp`) is held in `MWRender::SkyState::mAir` and patched by `WeatherManager`. `SkyReader::read` copies it into `Rtx::WorldReading::mAir`. `describeWorld` turns it into the fog figures, `Shaders::NmAir` (`components/rtx/world/airstate.hpp/.cpp`, `components/rtx/shaders/nmair.h`, offsets from neutral, all zero bytes when neutral) and `WorldOptions::mSea`.

- Indoors, `Sky::indoors` sets the cloud, wetness and puddle fields to neutral and passes the rest through. The sea ignores doors, because a door would send it to calm and back.
- Fog: `fogDensity` times the rain haze's `1 + 1.5 * haze` is capped at four times the weather's extinction (`Rtx::airExtinction`).
- Sea: `VulkanRenderer` asks `Rtx::SeaPacer` before it records a frame. The pacer moves the held height and wavelength by a factor of at most 1.1, at most once every 10 seconds of the water's clock, and leaves a sea within 1% of the asked one. On the first frame, or when the asked height or wavelength differs from the last frame's by more than a factor of 1.25, the pacer lands on the asked sea at once, whatever the time since the last draw: a load, a new game, `resetAir` or a settings switch jumps like that, and the director's smoothing does not. `TraceMedia::describeSea` draws it. `WorldOptions::mSea` is optional: a frame that asks for none keeps the sea that is drawn.
- Cloud shadow: `cloudShadeToward` (`lib/nmair.glsl`) reads the cloud sheet once where the way to the sun or a moon meets a flat deck, and multiplies that source's light. It leaves the shadow ray's answer alone, which is one drawn bit at a surface. A cloud passes `1 - 0.75 * alpha * luminance / mean`, set against the same figure for the sheet's mean alpha (`CloudSheet::mCover`, `Rtx::cloudCover`), so the average light stays the weather's. The factor stops at 2. `panes.comp` divides the air's sun by `skyBeamAt`, so a change to that function changes both.
- Cloud slab: with `cloudDepth` over nought, `cloudDeck` (`lib/sky.glsl`) marches a slab that stands on the painted deck (`cloudSlab`, `lib/nmslab.glsl`), 60 m thick at a depth of 1. The puffs of the sheets are 60 to 110 m wide, and a thicker slab draws them out into streaks. Eye rays take 24 steps, mirrors and water 6, diffuse bounces none. A step reads the fog's noise field once and the cloud sheet once, which is a fetch of the near sheet and one of the next. A still column gives the flat deck's cover and colour (`nmair.h`, `RtxAirStateTest`). The relief toward the sun comes from one pair of reads a ray, whose average is nought. Where every step read an opaque sheet, the cover is exactly one, or the sun's disc would show through the rest. The clouds' shadow still reads the flat sheet.
- Cloud roll: with `cloudRoll` over nought, `cloudRolled` (`lib/sky.glsl`) shifts the point where a ray reads the sheet by `cloudRollShift` (`nmair.h`): two long waves and three short ones, 1500 world units at most, whole waves to a sheet tile and whole turns to the 240 s period, so neither the scroll's wrap nor the phase's shows. One shift a ray, taken in `cloudDeck` before the flat read and the slab, and in `cloudShadeToward`, so the lobes and their shadow move together. The phase is the sky's clock over the period (`Rtx::cloudRollPhase`, in double), written only outdoors and only while the roll is over nought. The waves lie on the sheet itself, on its bearing and with its scroll, so they travel with the lobes; the shift is turned back to world axes and follows the sign of `mPerTile`. The waves turn in one frame when a storm's bearing goes back to north, so the script has the roll at nought before a weather ends. A roll of nought calls nothing and reads nothing more.
- `VisibilityConstants` grew from 1784 to 1848 bytes, with `mTables` at 1608. `NmAir` is 64 of them.

Existing files with a hook, for the next merge:

- `apps/openmw/mwbase/world.hpp`
- `apps/openmw/mwlua/weatherbindings.cpp`
- `apps/openmw/mwrender/rtx/skyreader.cpp`
- `apps/openmw/mwrender/skystate.hpp`
- `apps/openmw/mwworld/weather.cpp`, `weather.hpp`, `worldimp.cpp`, `worldimp.hpp`
- `components/CMakeLists.txt`, `components/rtx/CMakeLists.txt`
- `components/rtx/environment/skybuilder.cpp`
- `components/rtx/shaders/visibility.h`
- `components/rtx/world/frameworld.cpp`, `frameworld.hpp`, `skycontent.hpp`
- `components/rtxvulkan/CMakeLists.txt`
- `components/rtxvulkan/shaders/lib/fog.glsl`, `gather.glsl`, `lights.glsl`, `peel.glsl`, `sky.glsl`, `underwater.glsl`
- `components/rtxvulkan/shaders/trace/panes.comp`
- `components/rtxvulkan/trace/tracemedia.cpp`, `tracemedia.hpp`
- `components/rtxvulkan/vulkanrenderer.cpp`, `vulkanrenderer.hpp`
- `files/lua_api/openmw/core.lua`
- `apps/components_tests/rtx/tests.cmake`, `rtx/world/frameworld.cpp`, `rtx/environment/skybuilder.cpp`

New files: `components/sky/airstate.hpp/.cpp`, `components/rtx/shaders/nmair.h`, `components/rtx/world/airstate.hpp/.cpp`, `components/rtx/world/seapacer.hpp/.cpp`, `components/rtxvulkan/shaders/lib/nmair.glsl`, `components/rtxvulkan/shaders/lib/nmslab.glsl`, `apps/components_tests/rtx/world/airstate.cpp`, `seapacer.cpp`.

## Leg IK and bone overrides (port of nm-locomotion 0a95dd2ac2)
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

### Hair and cloaks on the ray tracer (branch nm-rtx-cloth)
- The ray tracer skins on the GPU. `Rtx::MeshResolver::pose` hands over the rows of each bone every frame, read from
  `Bone::mMatrixInSkeletonSpace` as the update traversal left them. It runs no cull on a skeleton.
- On 0.51 the controllers marked the bone matrices dirty and the cull of the rasterizer worked them out again. Here nothing
  would, and hair and cloaks would be drawn with the bones of the frame before. `Skeleton::refreshBoneMatrices` works them
  out at once. Test: `RtxSceneExtractorTest.aBoneMovedBehindThePoseIsMirroredInTheSameFrame`.
- `SceneUtil::TemplateRef::get` gives the skeleton file, from which the rest pose is read. The work queue and its items are
  `std::shared_ptr` here.
