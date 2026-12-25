-- Escape means "no": what the cross or the cancel button in sight does, no more and no less. On a phone Back has
-- these same faults, but there it is little used; on a PC it is the first thing people press.

-- The message box of the rooms, the island and the pass closed without telling whoever opened it: in the rooms'
-- games, Escape (leave?) and Escape again (no) left them paused, with no button that answered.
local close, back = pg.NewStyleMsgboxMgr.Hide, OnApplicationExit
local by_escape

function pg.NewStyleMsgboxMgr:Hide(...)
	if by_escape and not self.previewer then
		by_escape = false

		-- a weapon's preview is closed by touching it: that is where it lets go of its battle
		if self._tf and self.showList[1][1] == pg.NewStyleMsgboxMgr.TYPE_SHIP_PREVIEW then
			return triggerButton(self._tf)
		end

		existCall(self.hideCall)

		self.modSinAvisar = true -- the client pack's own version tells it on closing: not twice
	end

	close(self, ...)
end

function OnApplicationExit()
	-- auto mode's help comes up over the battle without stopping it: Back paused instead of closing it
	local battle, boxes = ys.Battle.BattleState.GetInstance(), pg.MsgboxMgr.GetInstance()
	local on_top = boxes and boxes:getMsgBoxOb()

	if battle and battle:GetState() == battle.BATTLE_STATE_FIGHT and not battle:IsPause() and on_top and on_top.activeSelf then
		return triggerButton(boxes._closeBtn)
	end

	by_escape = true

	local ok, why = xpcall(back, tolua.traceback)

	by_escape = false

	if not ok then
		error(why, 0)
	end
end

-- A box with another window on top (a reward on its list was touched) isn't the topmost thing: it closed underneath,
-- and it looked as if Escape had done nothing.
local current_box = pg.MsgboxMgr.getMsgBoxOb

function pg.MsgboxMgr:getMsgBoxOb()
	local layers, at = pg.LayerWeightMgr.GetInstance(), self._tf and self._tf.parent -- not there yet while starting

	-- where the game leaves whatever got covered
	return at ~= layers.uiOrigin and at ~= layers.lvOrigin and current_box(self) or nil
end

-- The common yes-or-no box, when it has no cross ("keep learning?", at the end of a tactics class): Escape did yes,
-- and then no.
local build = pg.MsgboxMgr.commonSetting

function pg.MsgboxMgr:commonSetting(data)
	build(self, data)

	if data.hideClose and not data.hideNo and not data.onClose then
		onButton(self, self._closeBtn, function()
			self:hide()
			existCall(data.onNo)
		end, SFX_CANCEL)
	end
end

-- From here on, screens where Escape did nothing.

-- The cover of five minigames, with its windows, and their result (its button is the one that gives the reward).
-- While playing, Escape pauses as always.
for _, owner in ipairs({ PipeGameView, GameRoomPipeView, WatermelonGameView, MusicBeatGameView, ToLoveGameView }) do
	local in_game = owner.onBackPressed

	function owner:onBackPressed()
		if self.readyStartFlag or self.gameStartFlag or self.settlementFlag then
			return in_game(self)
		end

		local windows = self.settlementUI and self or self.popUI

		for _, x in ipairs({ { "settlementUI", "ad/btnOver" }, { "rankUI", "ad/btnClose" }, { "taskUI", "ad/btnClose" }, { "buffUI", "ad/btnClose" } }) do
			if windows[x[1]] and isActive(windows[x[1]]) then
				return triggerButton(findTF(windows[x[1]], x[2]))
			end
		end

		self:closeView()
	end
end

-- Fu Shun, in the game room: its list of levels.
local jumping = GameRoomFushun2View.onBackPressed

function GameRoomFushun2View:onBackPressed()
	local round = self.game and self.game.gameUI -- not there yet the first time

	if self.game and not (round and isActive(round)) then
		triggerButton(findTF(self._go, "back"))
	else
		jumping(self)
	end
end

-- The game room's mole game didn't handle Back at any moment.
function GameRoomPokeView:onBackPressed()
	if isActive(self.menuUI) then
		triggerButton(findTF(self.menuUI, "btnBack"))
	elseif isActive(self.settlementUI) then
		triggerButton(findTF(self.settlementUI, "ad/btnOver"))
	elseif isActive(self.leaveUI) then
		triggerButton(findTF(self.leaveUI, "ad/btnCancel"))
	elseif isActive(self.pauseUI) then
		triggerButton(findTF(self.pauseUI, "ad/btnOk"))
	elseif self.gameStartFlag and not self.settlementFlag then
		triggerButton(findTF(self.gameUI, "btnLeave"))
	end
end

-- "The last building was not shown": it has a cross.
function BuildShipRemindLayer:onBackPressed()
	triggerButton(self.btnBack)
end

-- Child Development, from the event panel: it only handled the window inside.
local inner = CultivatingPlantScene.onBackPressed

function CultivatingPlantScene:onBackPressed()
	if not inner(self) then
		triggerButton(self.uiCloseBtn)
	end
end

-- The result of the rooms' volleyball.
local in_game = Dorm3dVolleyballScene.onBackPressed

function Dorm3dVolleyballScene:onBackPressed()
	if isActive(self.resultUI) then
		triggerButton(self.resultUI:Find("CloseBtn"))
	else
		in_game(self)
	end
end

-- The skin shop tells the shop to close it. Opened by itself (the lucky bag, an event's skin button) there is no shop
-- listening, and Escape did nothing.
local notify = LatestSkinShopLayer.onBackPressed

function LatestSkinShopLayer:onBackPressed()
	if pg.m02:hasMediator(NewShopMainMediator.__cname) then
		notify(self)
	else
		self:closeView()
	end
end

-- The game room: the coin selector stays above the minigame and kept Escape. It passes it to the minigame, which
-- leaves from its cover and pauses while playing, the same as when it is opened from its event.
function GameRoomCoinLayer:onBackPressed()
	self:emit(BaseUI.ON_BACK_PRESSED, true)
end

-- And screens where everything went away at once: Escape first closes what is on top. The game only thought of the
-- window's cross, which on a phone covers the back arrow; the screen went away, and sometimes the window stayed there
-- alone.

-- From top to bottom. "field": its Hide, which is what its cross does; "field.button": that button; "field:Method". A
-- function answers true if it closed something.
local first = {
	[GuildEventLayer] = { "shipEquipmentsPage", "missBossForamtionPage.closeBtn", "missionFormationPage.closeBtn", "showAssultShipPage", "formationPage.closeBtn", "missionInfoPage.closeBtn", "eventInfoPage" },
	[GuildMainScene] = { "logPage:Close" },
	[GuildMemberLayer] = { "rankPage" },
	[BossRushBaseScene] = { "chapterAutoDetailPanel" },
	[BossRushAlvitScene] = { "chapterAutoDetailPanel" },
	[BossRushAlvitReScene] = { "chapterAutoDetailPanel" },
	[BossRushFleetSelectView] = { "autoPanel" },
	[CourtYardScene] = { "emptyFoodPage" },
	[StoreHouseScene] = { "msgBox" },
	[EquipmentDesignLayer] = { "obtainWayPage" },
	[NewSelectSkinLayer] = { "msgBox" },
	[NavalAcademyScene] = { "resPage" },
	[NewNavalTacticsLayer] = { "selLessonPage.cancelBtn", "selSkillPage._tf", "unlockPage" },
	[NewMainScene] = { "skinExperienceDisplayPage" },
	[NewSettingsScene] = { "descWindow" },
	[Dorm3dSettingScene] = { "descWindow" },
	[DockyardScene] = { "guildShipEquipmentsPage" },
	[RandomDockYardScene] = { "msgbox" }
}

local function is_open(page)
	return page and page:GetLoaded() and page:isShowing()
end

-- The ones that aren't a page apart but a part of the screen.
local function part(field, close)
	return function(self)
		if self[field] and isActive(self[field]) then
			close(self)

			return true
		end
	end
end

local function fleet(self)
	if is_open(self.levelCMDFormationView) then
		self.levelCMDFormationView:Hide()
	elseif is_open(self.fleetEditPanel) then
		self:hideFleetEdit()
	else
		return false
	end

	return true
end

-- An event's pages open the list of missions, a minigame's ranking, where a reward comes from or a video. The ones
-- the game knows how to close (IsShowingPopWindow) don't get here.
local function event(self)
	local page = self.activity and self.pageDic[self.activity.id]

	if not page then
		return false
	end

	local list = page.taskWindow

	if type(list) == "table" and is_open(list) then
		list:Hide()
	elseif page.PopRankUI and page.rankUI and isActive(page.rankUI) then
		page:PopRankUI(false)
	elseif page.showBoxPanel and page.boxTF and isActive(page.boxTF) then
		page:showBoxPanel(false)
	elseif page.displayWindow and page.blurFlag then
		page:displayWindow(false)
	else
		return false
	end

	return true
end

-- An event's sticker album: an open sticker, or the list of its missions.
local function stickers(self)
	for _, window in ipairs({ self.medalDetailView or false, self.medalTaskView or false }) do
		if window and window._active then
			window:SetActive(false)

			return true
		end
	end
end

local tasks = part("rtTaskWindow", function(self)
	self:hideTaskWindow()
end)

first[LatestSkinShopLayer] = { "voucherMulOpMsgBox", "voucherMsgBox", "purchaseView", part("filterUI", function(self)
	triggerButton(self.filterUI:Find("panelMask/panel/closeBtn"))
end) }
first[ActivityMainScene] = { event }
first[MedalAlbumTemplateView] = { stickers }
first[ActivityBossSceneTemplate] = { fleet, "chapterAutoDetailPanel" }
first[BossSingleSceneTemplate] = { fleet }
first[WorldPortLayer] = { tasks, "singleWindow:Close", "multiWindow:Close" }
first[WorldDailyTaskLayer] = { tasks }
first[WorldInventoryLayer] = { part("sortPanel", function(self)
	triggerButton(self.sortPanel)
end) }
first[SnapshotSelectCharLayer] = { part("skinPanel", function(self)
	self:closeSelectSkinPanel()
end) }
first[VolleyballGameView] = { part("helpUI", function(self)
	triggerButton(self.helpUI)
end) }

local function closed(self, which)
	if type(which) == "function" then
		return which(self)
	end

	local field, what, name = string.match(which, "^(%w+)([.:]?)([%w_]*)$")
	local window = self[field] or self.contextData[field]

	if not is_open(window) then
		return false
	end

	if what == "." then
		triggerButton(window[name])
	else
		window[what == ":" and name or "Hide"](window)
	end

	return true
end

for owner, theirs in pairs(first) do
	local leave = owner.onBackPressed

	function owner:onBackPressed()
		for _, which in ipairs(theirs) do
			if closed(self, which) then
				return
			end
		end

		leave(self)
	end
end
