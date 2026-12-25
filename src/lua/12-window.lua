-- What the game measures of the screen only once, because on a phone it doesn't change. Here the window changes size
-- with everything open.

-- Dragging on the campaign map, on Operation Siren's and when arranging a fleet: they keep how many interface units a
-- point of the screen is. With the window enlarged, the map scrolled more than the mouse and the ship slipped from
-- under the cursor.
local opened = setmetatable({}, {__mode = "k"})

local function measure_again(owner, method, measure)
	local original = owner[method]

	owner[method] = function(self, ...)
		opened[self] = measure

		return original(self, ...)
	end
end

measure_again(LevelGrid, "initDrag", function(self)
	if self.dragTrigger then
		local enabled = self.dragTrigger.enabled -- off while the map scrolls by itself

		self:initDrag()

		self.dragTrigger.enabled = enabled
	end
end)
measure_again(WSDragProxy, "UpdateDrag", function(self)
	if self.map then
		self:UpdateDrag()
	end
end)
measure_again(BaseFormation, "Ctor", function(self)
	if not self._exited and not IsNil(self._mainTf) then
		local r = rtf(self._mainTf).rect

		self._widthRate, self._heightRate = r.width / Screen.width, r.height / Screen.height
		self._halfWidth, self._halfHeight = r.width / 2, r.height / 2
	end
end)

pg.CameraFixMgr.GetInstance():bind(pg.CameraFixMgr.ASPECT_RATIO_UPDATE, function()
	onNextTick(function() -- the interface takes its new size in this frame
		local now = {}

		for who, measure in pairs(opened) do
			now[who] = measure
		end

		for who, measure in pairs(now) do
			measure(who)
		end
	end)
end)

-- The mark of whatever is being tracked on the island (the distance and its arrow): the game measures the screen only
-- once, on entering, and here the window changes size. Making it use interface units is already done by the client
-- pack.
local near, far = IslandTargetTracker.CalcNearPosition, IslandTargetTracker.CalcPosition

local function measure(self)
	self.screenSize = Vector2(Screen.width, Screen.height)
	self.screenCenter = self.screenSize * 0.5
end

function IslandTargetTracker:CalcNearPosition(who)
	measure(self)

	return near(self, who)
end

function IslandTargetTracker:CalcPosition(who)
	measure(self)

	return far(self, who)
end
