-- Example for animation.setLegIK and animation.setBoneOverride (engine branch nm-locomotion).
-- Not part of the game: to try it, copy it into a mod and list it as a PLAYER script in an .omwscripts file.
--
-- Standing: both feet are nailed to the ground. Moving: each foot follows its animation, raised or lowered with the
-- ground under it. The pelvis goes down to the lower foot, the feet tilt to the ground, the trunk leans in curves.
-- The thresholds are first guesses, never tuned in game.

local animation = require('openmw.animation')
local camera = require('openmw.camera')
local nearby = require('openmw.nearby')
local self = require('openmw.self')
local types = require('openmw.types')
local util = require('openmw.util')

if not animation.legIK or not animation.boneOverride then
    print('leg_ik_example: this engine has no leg IK')
    return {}
end

local Actor = types.Actor
local UP = util.vector3(0, 0, 1)
local MAX_STEP = 34 -- highest ground difference to follow, about the step height of the engine
local MAX_DROP = 22
local FOOT_SLIP = 14 -- a planted foot this far from its animation is released
local FOOT_TWIST = math.rad(40)
local GROUND = nearby.COLLISION_TYPE.World + nearby.COLLISION_TYPE.HeightMap

local feet = { left = { lift = 0, plant = 0, normal = UP }, right = { lift = 0, plant = 0, normal = UP } }
local master, drop, lean = 0, 0, 0
local lastYaw
local active = false

local function approach(value, goal, rate, dt)
    return value + (goal - value) * (1 - math.exp(-rate * dt))
end

local function groundUnder(position, baseZ)
    local from = util.vector3(position.x, position.y, baseZ + MAX_STEP)
    local hit = nearby.castRay(from, from - UP * (2 * MAX_STEP), { ignore = self, collisionType = GROUND })
    if hit.hit and hit.hitNormal.z > 0.6 then
        return hit.hitPos, hit.hitNormal
    end
end

local function footGoal(foot, state, standing, dt)
    local base = self.position.z
    local animated = state.animatedPosition
    local ground, normal = groundUnder(animated, base)
    foot.lift = approach(foot.lift, ground and ground.z - base or 0, 18, dt)
    local tilt = approach(1, 0, 12, dt)
    foot.normal = (foot.normal * tilt + (normal or UP) * (1 - tilt)):normalize()

    if standing and not foot.lock and not foot.leaving and ground then
        foot.lock = state.position
        foot.yaw = state.yaw
        foot.bodyYaw = self.rotation:getYaw()
    elseif foot.lock then
        local slip = (util.vector2(foot.lock.x, foot.lock.y) - util.vector2(animated.x, animated.y)):length()
        local twist = math.abs(util.normalizeAngle(self.rotation:getYaw() - foot.bodyYaw))
        if not standing or slip > FOOT_SLIP or twist > FOOT_TWIST then
            foot.leaving = true
        end
    end

    foot.plant = approach(foot.plant, foot.lock and not foot.leaving and 1 or 0, 14, dt)
    if foot.leaving and foot.plant < 0.03 then
        foot.lock, foot.leaving, foot.plant = nil, nil, 0
    end

    local goal = { lift = foot.lift, normal = foot.normal, weight = master }
    if foot.lock then
        -- Only the horizontal position is nailed: the height still comes from the animation and the ground
        local free = util.vector3(animated.x, animated.y, 0)
        local held = util.vector3(foot.lock.x, foot.lock.y, 0)
        goal.position = free * (1 - foot.plant) + held * foot.plant + UP * animated.z
        goal.yaw = foot.plant > 0.5 and foot.yaw or nil
    end
    return goal
end

local function onFrame(dt)
    if dt <= 0 then return end

    local thirdPerson = camera.getMode() ~= camera.MODE.FirstPerson
    local grounded = Actor.isOnGround(self) and not Actor.isSwimming(self) and not Actor.isDead(self)
    master = approach(master, thirdPerson and grounded and 1 or 0, 12, dt)
    if master < 0.01 and not (thirdPerson and grounded) then
        if active then
            animation.setLegIK(self, nil)
            animation.setBoneOverride(self, 'Bip01 Spine1', nil)
            active = false
        end
        for _, foot in pairs(feet) do
            foot.lock, foot.leaving, foot.lift, foot.plant = nil, nil, 0, 0
        end
        lastYaw, drop, lean = nil, 0, 0
        return
    end

    local state = animation.getLegIK(self)
    if not state or not state.left or not state.right then
        animation.setLegIK(self, {})
        active = true
        return
    end

    local speed = Actor.getCurrentSpeed(self)
    local standing = speed < 5
    local left = footGoal(feet.left, state.left, standing, dt)
    local right = footGoal(feet.right, state.right, standing, dt)

    local lowest = math.min(feet.left.lift, feet.right.lift, 0)
    drop = approach(drop, math.min(-lowest, MAX_DROP), 10, dt)
    animation.setLegIK(self, { pelvisDrop = drop * master, left = left, right = right })

    local yaw = self.rotation:getYaw()
    local turn = util.normalizeAngle(yaw - (lastYaw or yaw)) / dt
    lastYaw = yaw
    lean = approach(lean, util.clamp(turn * speed * 0.0004, -0.2, 0.2), 6, dt)
    -- A right turn has a growing yaw; rotateY leans to the left
    animation.setBoneOverride(self, 'Bip01 Spine1', { rotation = util.transform.rotateY(-lean * master) })
end

return { engineHandlers = { onFrame = onFrame } }
