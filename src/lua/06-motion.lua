-- Smooth motion in battle. The game works out where every ship and every bullet is 30 times per second and draws them
-- there: at 60 frames, one of every two is the same as the one before, and at 144 nothing is gained. Here, while
-- drawing, each position travels along the way between the last two calculations. The fight doesn't change: the
-- calculation still sees the usual positions, also in the two places where it reads them from what is drawn (below).

local Far = 5 -- more than this in a single step isn't moving, it is appearing somewhere else
local step, alpha = 0, 1
local mode -- nil: the calculation's; "path": the one drawn; "last": the calculation's as the last frame saw it
local smoothed = false -- whether the last frame was drawn this way

local function smooth(owner, method)
	local original = owner[method]

	owner[method] = function(self)
		local p = original(self)

		if not mode or not p then
			return p
		end

		local s = self.native_smooth

		if mode == "last" then
			return s and Vector3.New(s.x, s.y, s.z) or p
		end

		if not s then
			self.native_smooth = {
				step = step,
				x = p.x, y = p.y, z = p.z,
				dx = 0, dy = 0, dz = 0,
				one = Vector3.New(p.x, p.y, p.z),
				other = Vector3.New(p.x, p.y, p.z)
			}

			return p
		end

		if s.step ~= step then
			-- at x2 and x4 there can be several calculations between two frames: what is missing is a part of the
			-- last one
			local n = step - s.step
			local dx, dy, dz = (p.x - s.x) / n, (p.y - s.y) / n, (p.z - s.z) / n

			if n > 6 or dx * dx + dy * dy + dz * dz > Far * Far then
				dx, dy, dz = 0, 0, 0
			end

			s.step, s.x, s.y, s.z, s.dx, s.dy, s.dz = step, p.x, p.y, p.z, dx, dy, dz
		end

		-- two, by turns: whoever kept the previous one compares it with this one to know whether it moved
		local r, missing = s.other, 1 - alpha

		s.one, s.other = r, s.one
		r.x, r.y, r.z = s.x - s.dx * missing, s.y - s.dy * missing, s.z - s.dz * missing

		return r
	end
end

smooth(ys.Battle.BattleUnit, "GetPosition")
smooth(ys.Battle.BattleBulletUnit, "GetPosition")
smooth(ys.Battle.BattleAircraftUnit, "GetPosition")
smooth(ys.Battle.BattleAirFighterUnit, "GetPosition")
smooth(ys.Battle.BattleFleetMotionVO, "GetPos")
smooth(ys.Battle.BattleAOEData, "GetPosition") -- the areas that go with a ship
smooth(ys.Battle.BattleUnitAimBiasComponent, "GetPosition")

-- ---- The camera ----

-- It follows the fleet on its own, outside the battle's drawing: if it went at the usual steps, the fleet would shake
-- on the screen. It moves when the drawing starts, by the same reckoning as the ships.
local Camera = ys.Battle.BattleCameraUtil
local move, release, clear_camera, to_world = Camera.Update, Camera.Deactive, Camera.Clear, Camera.GetS2WPoint
local waiting -- the one that asked to move and hasn't yet
local base = Vector3.New(0, 0, 0) -- where it ended up, without the shaking

function Camera:Update()
	if smoothed and not waiting then
		waiting = self
	else
		move(self)
	end
end

function Camera:Deactive()
	waiting = nil

	return release(self)
end

function Camera:Clear()
	smoothed = false

	return clear_camera(self)
end

-- ---- Where the calculation looks at what is drawn ----

-- Enemy planes come in at the edge of what is in sight.
function Camera:GetS2WPoint(at)
	local p = to_world(self, at)

	if smoothed and not mode then
		mode = "last"

		local c = self:GetCameraPoint()

		mode = nil
		p.x, p.y, p.z = p.x + c.x - base.x, p.y + c.y - base.y, p.z + c.z - base.z
	end

	return p
end

-- Bullets leave from the gun of the ship as drawn.
local bone_position = ys.Battle.BattleCharacter.GetBonePos

function ys.Battle.BattleCharacter:GetBonePos(which)
	local p = bone_position(self, which)
	local s = smoothed and not mode and self._unitData.native_smooth

	if not s then
		return p
	end

	return Vector3.New(p.x + s.x - s.one.x, p.y + s.y - s.one.y, p.z + s.z - s.one.z)
end

-- ---- The frames ----

local Battle = ys.Battle.BattleState
local calculate, draw = Battle.calcUpdate, Battle.Update

function Battle:calcUpdate()
	mode = nil
	step = step + 1

	calculate(self)
end

function Battle:Update()
	local timer, camera = self._calcTimer, waiting

	smoothed = timer ~= nil and timer.running == true and NativeSettings.Get("native.smooth") == 1
	waiting = nil

	if smoothed then
		mode = "path"
		-- at x2 and x4 the timer spreads the calculations out and can be one step ahead or behind: the same line goes
		-- on
		alpha = math.max(-1, math.min(2, 1 - timer.time / timer.duration))
	end

	if camera then
		move(camera)

		if smoothed then
			base:Copy(camera:GetCameraPoint())
		end
	end

	draw(self)

	mode = nil
end
