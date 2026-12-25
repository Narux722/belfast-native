-- Dead ends of the original game: places there is no way out of. On a phone they are the same, but on a PC they come
-- up more easily: with Escape at hand, people leave a screen while it is still loading. Each fix says the cause and
-- acts only in that case.

-- On leaving, 54 screens stop listening for the finger on something that, if they are left too early, they haven't
-- created yet: the error cut the exit short and left "loading" forever.
local clear = ClearEventTrigger

function ClearEventTrigger(who)
	if who then
		clear(who)
	end
end

-- The Valentine's minigame: it is one of those, and during the countdown its timers don't exist either.
local destroy = ValentineQteGamePage.Destroy

function ValentineQteGamePage:Destroy()
	self.timers = self.timers or {}

	destroy(self)
end

-- Karaoke turns "loading" off once per singer without having turned it on, and the count goes below zero. Back only
-- works with the count exactly at zero: after a song, Escape did nothing on any screen until the game was closed, and
-- real loads no longer covered the buttons.
local turn_off = LoadingPanel.off

function LoadingPanel:off()
	if self:getRetainCount() > 0 then
		turn_off(self)
	end
end

-- And in case there is another one: windows are put above everything (LayerWeightMgr) and each screen takes its own
-- out when it leaves. One that nobody took out stayed on top, with no buttons that answered; the screen that leaves
-- takes it along.
local windows = pg.LayerWeightMgr
local add, sort = windows.Add2Overlay, windows.Refresh
local register = BaseUI.setLayerMgrRegister

function windows:Add2Overlay(window, settings)
	local from = window.parent

	for _, placed in ipairs(self.storeUIs) do
		if placed.ui == window then
			from = placed.native_from
		end
	end

	add(self, window, settings)

	settings.native_from = from
end

local function release(list, screen)
	for _, placed in ipairs(list.storeUIs) do
		local ui, from = placed.ui, placed.native_from

		if not IsNil(ui) and not IsNil(from) and from:IsChildOf(screen) then
			-- one that already went back to the pool stays there
			list:DelFromOverlay(ui, ui.parent ~= pg.PoolMgr.GetInstance().root and from or nil)

			return release(list, screen) -- all over again: the one that went back can be where another came from
		end
	end
end

function BaseUI:setLayerMgrRegister(entering)
	if not entering and not IsNil(self._tf) then
		release(windows.GetInstance(), self._tf)
	end

	register(self, entering)
end

-- And if one no longer exists, sorting them gave an error that kept anything from being sorted ever again: whatever
-- was opened later stayed under the screen, until the game was reopened.
function windows:Refresh()
	for i = #self.storeUIs, 1, -1 do
		if IsNil(self.storeUIs[i].ui) then
			table.remove(self.storeUIs, i)
		end
	end

	self:ClearRefreshHandler()
	sort(self)
end
