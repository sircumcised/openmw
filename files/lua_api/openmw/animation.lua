---
-- Defines functions that allow control of character animations.
-- Note that for some methods, such as @{openmw.animation#playBlended} you should use the associated methods on the 
-- [AnimationController](interface_animation.html) interface rather than invoking this API directly.
-- @context local
-- @module animation
-- @usage local anim = require('openmw.animation')

--- Possible @{#Priority} values
-- @field [parent=#animation] #Priority PRIORITY

--- `animation.PRIORITY`
-- @type Priority
-- @field #number Default "0"
-- @field #number WeaponLowerBody "1"
-- @field #number SneakIdleLowerBody "2"
-- @field #number SwimIdle "3"
-- @field #number Jump "4"
-- @field #number Movement "5"
-- @field #number Hit "6"
-- @field #number Weapon "7"
-- @field #number Block "8"
-- @field #number Knockdown "9"
-- @field #number Torch "10"
-- @field #number Storm "11"
-- @field #number Death "12" 
-- @field #number Scripted "13" Special priority used by scripted animations. When any animation with this priority is present, all animations without this priority are paused.

--- Possible @{#BlendMask} values
-- @field [parent=#animation] #BlendMask BLEND_MASK

--- `animation.BLEND_MASK`
-- @type BlendMask
-- @field #number LowerBody "1" All bones from 'Bip01 pelvis' and below
-- @field #number Torso "2" All bones from 'Bip01 Spine1' and up, excluding arms
-- @field #number LeftArm "4" All bones from 'Bip01 L Clavicle' and out
-- @field #number RightArm "8" All bones from 'Bip01 R Clavicle' and out
-- @field #number UpperBody "14" All bones from 'Bip01 Spine1' and up, including arms
-- @field #number All "15" All bones

--- Possible @{#BoneGroup} values
-- @field [parent=#animation] #BoneGroup BONE_GROUP

--- `animation.BONE_GROUP`
-- @type BoneGroup
-- @field #number LowerBody "1" All bones from 'Bip01 pelvis' and below
-- @field #number Torso "2" All bones from 'Bip01 Spine1' and up, excluding arms
-- @field #number LeftArm "3" All bones from 'Bip01 L Clavicle' and out
-- @field #number RightArm "4" All bones from 'Bip01 R Clavicle' and out


---
-- Check if the object has an animation object or not
-- @function [parent=#animation] hasAnimation
-- @param openmw.core#GameObject actor
-- @return #boolean

---
-- Skips animations for one frame, equivalent to mwscript's SkipAnim.
-- Can only be used on self.
-- @function [parent=#animation] skipAnimationThisFrame
-- @param openmw.core#GameObject actor

---
-- Get the absolute position within the animation track of the given text key
-- @function [parent=#animation] getTextKeyTime
-- @param openmw.core#GameObject actor
-- @param #string text key
-- @return #number

---
-- Check if the given animation group is currently playing
-- @function [parent=#animation] isPlaying
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @return #boolean

---
-- Get the current absolute time of the given animation group if it is playing, or -1 if it is not playing.
-- @function [parent=#animation] getCurrentTime
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @return #number

---
-- Check whether the animation is a looping animation or not. This is determined by a combination 
-- of groupName, some of which are hardcoded to be looping, and the presence of loop start/stop keys.
-- The groupNames that are hardcoded as looping are the following, as well as per-weapon-type suffixed variants of each.
-- "walkforward", "walkback", "walkleft", "walkright", "swimwalkforward", "swimwalkback", "swimwalkleft", "swimwalkright", 
-- "runforward", "runback", "runleft", "runright", "swimrunforward", "swimrunback", "swimrunleft", "swimrunright", 
-- "sneakforward", "sneakback", "sneakleft", "sneakright", "turnleft", "turnright", "swimturnleft", "swimturnright",
-- "spellturnleft", "spellturnright", "torch", "idle", "idle2", "idle3", "idle4", "idle5", "idle6", "idle7", "idle8", 
-- "idle9", "idlesneak", "idlestorm", "idleswim", "jump", "inventoryhandtohand", "inventoryweapononehand", 
-- "inventoryweapontwohand", "inventoryweapontwowide"
-- @function [parent=#animation] isLoopingAnimation
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @return #boolean


---
-- Cancels and removes the animation group from the list of active animations.
-- Can only be used on self.
-- @function [parent=#animation] cancel
-- @param openmw.core#GameObject actor
-- @param #string groupName

---
-- Enables or disables looping for the given animation group. Looping is enabled by default.
-- Can only be used on self.
-- @function [parent=#animation] setLoopingEnabled
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @param #boolean enabled

---
-- Returns the completion of the animation, or nil if the animation group is not active.
-- @function [parent=#animation] getCompletion
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @return #number, #nil

---
-- Returns the remaining number of loops, not counting the current loop, or nil if the animation group is not active.
-- @function [parent=#animation] getLoopCount
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @return #number, #nil

---
-- Get the current playback speed of an animation group, or nil if the animation group is not active.
-- @function [parent=#animation] getSpeed
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @return #number, #nil

---
-- Modifies the playback speed of an animation group.
-- Note that this is not sticky and only affects the speed until the currently playing sequence ends.
-- Can only be used on self.
-- @function [parent=#animation] setSpeed
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @param #number speed The new animation speed, where speed=1 is normal speed.

---
-- Clears all animations currently in the animation queue. This affects animations played by mwscript, @{openmw.animation#playQueued}, and ai packages, but does not affect animations played using @{openmw.animation#playBlended}.
-- Can only be used on self.
-- @function [parent=#animation] clearAnimationQueue
-- @param openmw.core#GameObject actor
-- @param #boolean clearScripted whether to keep animation with priority Scripted or not.

---
-- Acts as a slightly extended version of MWScript's LoopGroup. Plays this animation exclusively
-- until it ends, or the queue is cleared using #clearAnimationQueue. Use #clearAnimationQueue and the `startkey` option
-- to imitate the behavior of LoopGroup's play modes.
-- Can only be used on self.
-- @function [parent=#animation] playQueued
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @param #table options A table of play options.  Can contain:
--
--   * `loops` - a number >= 0, the number of times the animation should loop after the first play (default: infinite).
--   * `speed` - a floating point number >= 0, the speed at which the animation should play (default: 1);
--   * `startKey` - the animation key at which the animation should start (default: "start")
--   * `stopKey` - the animation key at which the animation should end (default: "stop")
--   * `forceLoop` - a boolean, to set if the animation should loop even if it's not a looping animation (default: false)
-- 
-- @usage -- Play death1 without waiting. Equivalent to playgroup, death1, 1
-- anim.clearAnimationQueue(self, false)
-- anim.playQueued(self, 'death1')
-- 
-- @usage -- Play an animation group with custom start/stop keys
-- anim.clearAnimationQueue(self, false)
-- anim.playQueued(self, 'spellcast', { startKey = 'self start', stopKey = 'self stop' })
--

---
-- Play an animation directly. You probably want to use the [AnimationController](interface_animation.html) interface, which will trigger relevant handlers, 
-- instead of calling this directly. Note that the still hardcoded character controller may at any time and for any reason alter
-- or cancel currently playing animations, so making your own calls to this function either directly or through the [AnimationController](interface_animation.html)
-- interface may be of limited utility. For now, use openmw.animation#playQueued to script your own animations.
-- Can only be used on self.
-- @function [parent=#animation] playBlended
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @param #table options A table of play options. Can contain:
--
--   * `loops` - a number >= 0, the number of times the animation should loop after the first play (default: 0).
--   * `priority` - Either a single #Priority value that will be assigned to all bone groups. Or a table mapping bone groups to its priority (default: PRIORITY.Default).
--   * `blendMask` - A mask of which bone groups to include in the animation (Default: BLEND_MASK.All).
--   * `autoDisable` - If true, the animation will be immediately  removed upon finishing, which means information will not be possible to query once completed. (Default: true)
--   * `speed` - a floating point number >= 0, the speed at which the animation should play (default: 1)
--   * `startKey` - the animation key at which the animation should start (default: "start")
--   * `stopKey` - the animation key at which the animation should end (default: "stop")
--   * `startPoint` - a floating point number 0 <= value <= 1, starting completion of the animation (default: 0)
--   * `forceLoop` - a boolean, to set if the animation should loop even if it's not a looping animation (default: false)

---
-- Check if the actor's animation has the given animation group or not.
-- @function [parent=#animation] hasGroup
-- @param openmw.core#GameObject actor
-- @param #string groupName
-- @return #boolean 

---
-- Check if the actor's skeleton has the given bone or not
-- @function [parent=#animation] hasBone
-- @param openmw.core#GameObject actor
-- @param #string boneName
-- @return #boolean 

---
-- Get the current active animation for a bone group
-- @function [parent=#animation] getActiveGroup
-- @param openmw.core#GameObject actor
-- @param #number boneGroup Bone group enum, see @{openmw.animation#BONE_GROUP}
-- @return #string 

---
-- Adds a spell-casting glow to the actor.
-- Can only be used on self.
-- @function [parent=#animation] addGlow
-- @param openmw.core#GameObject actor
-- @param #table options A table of parameters. Must contain the following required parameters:
--
--   * `color` - the @{openmw.util#Color} of the glow.
--   * `duration` - a finite duration in seconds. A negative value makes the glow permanent.
--
-- @usage
-- local util = require('openmw.util')
-- animation.addGlow(self, { color = util.color.rgb(1, 0, 0), duration = 1.5 })

---
-- NerevarMoon: is this node driven by the engine's bone physics solver (a `<model>.physics.yaml` chain).
-- Nodes of attached weapons and worn parts are found too.
-- @function [parent=#animation] hasBonePhysics
-- @param openmw.core#GameObject actor
-- @param #string boneName
-- @return #boolean

---
-- NerevarMoon: world transform of a bone of the actor's current model (the third person model unless the
-- player is in first person view). Read only. It is the pose drawn this frame, so a camera placed from it
-- lands one frame later. The matrix includes the actor's scale: a bone-local offset scales with race height.
-- Nodes of attached weapons and worn parts are not searched.
-- @function [parent=#animation] getBoneTransform
-- @param openmw.core#GameObject actor
-- @param #string boneName
-- @return openmw.util#Transform world transform, or nil when the bone or the model is missing
-- @usage local head = animation.getBoneTransform(self, 'Bip01 Head')
-- if head then print(head:apply(util.vector3(0, 0, 0))) end

---
-- NerevarMoon: turn and move one bone on top of its animation, in the actor's local space (+X right, +Y forward,
-- +Z up; the actor's scale is left out). The children of the bone follow. Kept until it is replaced or cleared,
-- across animation and equipment changes; a new player model (game load, new game, race change) starts without it.
-- Can only be used on self. No effect in first person view, on a ragdoll, or while no animation moves the bone.
--
-- Timing: a call from the player's `onFrame` handler shows in the same frame, a call from `onUpdate` or an event
-- handler in the next one.
--
-- The thighs of the Morrowind skeletons are children of `Bip01 Spine`: turn `Bip01 Spine1` to lean the trunk alone,
-- `Bip01 Spine` to lean the trunk and the hips, `Bip01` for the whole body (with @{#animation.setLegIK} the feet
-- stay where they are).
--
-- `animation.boneOverride` is true in engines that have this function.
-- @function [parent=#animation] setBoneOverride
-- @param openmw.core#GameObject actor must be self
-- @param #string boneName
-- @param #table options `rotation` (@{openmw.util#Transform}, default none) and `offset` (@{openmw.util#Vector3}, game
-- units, default none). nil removes the override.
-- @usage -- lean the trunk 5 degrees to the right
-- animation.setBoneOverride(self, 'Bip01 Spine1', { rotation = util.transform.rotateY(math.rad(-5)) })
-- animation.setBoneOverride(self, 'Bip01 Spine1', nil)

---
-- NerevarMoon: remove every override set with @{#animation.setBoneOverride}. Can only be used on self.
-- @function [parent=#animation] clearBoneOverrides
-- @param openmw.core#GameObject actor must be self

---
-- NerevarMoon: goal of one foot for @{#animation.setLegIK}.
-- @type FootGoal
-- @field openmw.util#Vector3 position World position of the foot bone (the ankle, not the sole). Default: where the
-- animation puts it, before the pelvis drop. On a slope the ankle belongs at `ground + normal * ankleHeight`.
-- @field #number yaw Heading of the toes in radians, same convention as `rotation:getYaw()`. A foot turned more than
-- 60 degrees from its animation is let go progressively. Default: the animated heading.
-- @field openmw.util#Vector3 normal Ground normal, the foot tilts to it (40 degrees at most). Default: no tilt.
-- @field #number lift Added to the height of the foot. Default: 0.
-- @field #number weight 0 (animation only) to 1. Default: 1.

---
-- NerevarMoon: leg IK and pelvis drop. The engine lowers the body, then bends hip, knee and ankle so that each foot
-- meets its goal. It does so in every frame after the animation and after the actor has moved, so a foot with a fixed
-- `position` does not slide even though the script runs earlier.
--
-- The options replace those of the previous call and stay until the next one. A foot left out has weight 0: it is
-- moved by the animation and sinks with the pelvis. nil switches everything off at once, so bring the weights and
-- the drop to 0 first.
--
-- Can only be used on self, on skeletons with the `Bip01` leg bones. No effect in first person view. The engine fades
-- it out in 0.2 s, and in again, for falls and deaths (animations with priority Knockdown or Death) and locked legs;
-- a ragdoll takes over at once. A goal more than 1.15 leg lengths away from the hip, or more than 60 degrees off the
-- animated leg, is let go progressively. Swimming, flying and jumping are left to the script.
--
-- Timing: a call from the player's `onFrame` handler counts in the same frame, a call from `onUpdate` or an event
-- handler in the next one.
--
-- `animation.legIK` is true in engines that have this function.
-- @function [parent=#animation] setLegIK
-- @param openmw.core#GameObject actor must be self
-- @param #table options `left` and `right` (@{#FootGoal}), `pelvisDrop` (#number, game units down, default 0); or nil
-- @usage -- both feet follow the animation, 6 units above it, with the body 4 units lower
-- animation.setLegIK(self, { pelvisDrop = 4, left = { lift = 6 }, right = { lift = 6 } })
-- @usage -- left foot nailed to the ground
-- local feet = animation.getLegIK(self)
-- if feet and feet.left then
--     animation.setLegIK(self, { left = { position = feet.left.position, yaw = feet.left.yaw } })
-- end

---
-- NerevarMoon: a foot as of the last drawn frame, from @{#animation.getLegIK}.
-- @type FootState
-- @field openmw.util#Vector3 animatedPosition World position the animation gave to the foot bone, before pelvis drop
-- and IK
-- @field openmw.util#Vector3 position World position as drawn
-- @field #number yaw Heading of the toes as drawn, radians

---
-- NerevarMoon: the feet as of the last drawn frame. Read only.
-- @function [parent=#animation] getLegIK
-- @param openmw.core#GameObject actor
-- @return #table `left` and `right` (@{#FootState}, nil for a leg that cannot be solved), or nil while the leg IK is
-- off. `setLegIK(self, {})` switches it on without changing the pose; the values are there from the next frame.

---
-- NerevarMoon: hide the player's head, hair and helmet parts from the main camera. Under the OpenGL renderer they
-- still cast shadows and show in water reflections; under the ray tracer (openmw-rtx) they are placed shadow-only,
-- so the eye misses them and their shadow stays. Kept when equipment changes or the model is rebuilt; cleared when the player
-- switches to first person view. A new player model (game load, new game, race, sex, head or hair change in
-- character generation) starts with the head shown, so call it again then.
-- Applied at the start of the next frame, like @{#animation.addVfx}.
-- Can only be used on self, and only on the player (error otherwise).
-- @function [parent=#animation] setHeadHidden
-- @param openmw.core#GameObject actor the player (self)
-- @param #boolean hidden

---
-- NerevarMoon engine only: true when @{#animation.getBoneTransform} and @{#animation.setHeadHidden} exist
-- (nil in stock OpenMW).
-- @field [parent=#animation] #boolean bodyview

---
-- NerevarMoon engine only: true when @{#animation.addVfx} accepts the `offset` option (nil in stock OpenMW).
-- @field [parent=#animation] #boolean vfxOffset

---
-- Plays a VFX on the actor.
-- Can only be used on self. Can also be evoked by sending an AddVfx event to the target actor.
-- @function [parent=#animation] addVfx
-- @param openmw.core#GameObject actor
-- @param #string model path (normally taken from a record such as @{openmw.types#StaticRecord.model} or similar)
-- @param #table options optional table of parameters. Can contain:
--
--   * `loop` - boolean, if true the effect will loop until removed (default: false).
--   * `boneName` - name of the bone to attach the vfx to. (default: "")
--   * `particleTextureOverride` - name of the particle texture to use. (default: "")
--   * `vfxId` - a string ID that can be used to remove the effect later, using #removeVfx, and to avoid duplicate effects. The default value of "" can have duplicates. To avoid interaction with the engine, use unique identifiers unrelated to magic effect IDs. The engine uses this identifier to add and remove magic effects based on what effects are active on the actor. If this is set equal to the @{openmw.core#MagicEffectId} identifier of the magic effect being added, for example core.magic.EFFECT_TYPE.FireDamage, then the engine will remove it once the fire damage effect on the actor reaches 0. (Default: "").
--   * `useAmbientLight` - boolean, vfx get a white ambient light attached in Morrowind. If false don't attach this. (default: true)
--   * `autoTransform` - boolean, if true, the engine will auto-calculate the transform. (default: true)
--   * `transform` - relative transform (openmw.util#Transform) applied to the vfx. If autoTransform is true this will be applied on top of it.
--   * `offset` - @{openmw.util#Transform}, NerevarMoon engine only: where the model sits in the bone's space (or the actor's, without `boneName`), e.g. a weapon held in the left hand. (default: none)
--
-- @usage local mgef = core.magic.effects.records[myEffectName]
-- anim.addVfx(self, 'VFX_Hands', {boneName = 'Bip01 L Hand', particleTextureOverride = mgef.particle, loop = mgef.continuousVfx, vfxId = mgef.id..'_myuniquenamehere'})
-- -- later:
-- anim.removeVfx(self, mgef.id..'_myuniquenamehere')
-- 
-- @usage -- Add vfx to another actor using an event
-- local mgef = core.magic.effects.records[myEffectName]
-- target:sendEvent('AddVfx', {
--   model = types.Static.record(mgef.hitStatic).model,
--   options = {
--     vfxId = mgef.id,
--     particleTextureOverride = mgef.particle,
--     loop = false,
--     transform = util.transform.move(100, 0, 0)
--   }
-- })
--


---
-- Removes a specific VFX.
-- Can only be used on self.
-- @function [parent=#animation] removeVfx
-- @param openmw.core#GameObject actor
-- @param #string vfxId a string ID that uniquely identifies the VFX to remove

---
-- Removes all vfx from the actor.
-- Can only be used on self.
-- @function [parent=#animation] removeAllVfx
-- @param openmw.core#GameObject actor




return nil
