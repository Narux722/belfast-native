-- Errors of the official client that show when playing here.

-- Launch Ball (minigames 57 and 1015): it asks a PolygonCollider2D for its points without naming "points", and there
-- it stops: no enemy comes out. The same happens on a phone.
rawset(getmetatable(UnityEngine.PolygonCollider2D), "ToTable", function(self)
	return self.points:ToTable()
end)

-- The fighters that help the enemy come in at a point of the screen that the game works out only once, when it
-- starts. Here the window changes size later.
local enter = ys.Battle.BattleAirFighterUnit.changeToFlyState

function ys.Battle.BattleAirFighterUnit:changeToFlyState()
	ys.Battle.BattleAirFighterUnit.AIRFIGHTER_ENTER_POINT = Vector3(Screen.width * -0.5, Screen.height * 0.5, 15)

	enter(self)
end

-- The Senran Kagura medals: each girl has a white rectangle without a picture behind her, and the one at the bottom
-- left shows it. It stays there to be touched.
local open = SenrankaguraMedalScene.init

function SenrankaguraMedalScene:init()
	open(self)

	for _, girl in ipairs(self.btnPlayers) do
		setImageAlpha(girl, 0)
	end
end

-- Noshiro, in her room: for fourteen of the lines she says when touched, the script names another sound sheet
-- (Sirius's, or the general one when the line has its own), and on a phone they are read without a voice.
local split = pg.CriMgr.CheckFModeEvent

function pg.CriMgr:CheckFModeEvent(event, voice, effect)
	event = event and event:gsub("Tianlangxing_dorm3d_tone1/(drom3d_Noshiro_)", "drom3d_noshiro_other/%1"):gsub("drom3d_noshiro_other/(drom3d_Noshiro_ik_tone%d+)$", "%1/%1")

	return split(self, event, voice, effect)
end

-- Music misspelled in the tables and in two stories (one space too many, "stoy" for "story"...): the island's bar,
-- the Invitation to Jade Seas skin, three chapters of Memories. On a phone the previous one goes on.
local right = {
	["stoy-6"] = "story-6",
	["storys-commander-up"] = "story-commander-up",
	["tl-story-richang-6"] = "story-richang-6",
	["bgm-story-musicanniversary-gorgeous"] = "story-musicanniversary-gorgeous"
}
local play = pg.CriMgr.PlayBGM

function pg.CriMgr:PlayBGM(name, kind)
	name = name:gsub("%s+$", "")

	return play(self, right[name] or name, kind)
end

-- Operation Siren: the window of a mission without a character (42 of the 196), in a port and on the daily list,
-- looks for its silhouette in a bundle that doesn't have it and leaves a white rectangle. It is in another one.
for _, window in ipairs({WorldPortLayer, WorldDailyTaskLayer}) do
	local show = window.showTaskWindow

	function window:showTaskWindow(task)
		show(self, task)

		if #task.config.rare_task_icon == 0 then
			GetImageSpriteFromAtlasAsync("ui/worldinformationui_atlas", "nobody", self.rtTaskWindow:Find("main_window/left_panel/card"), true)
		end
	end
end

-- An event's story map: its home button gave an error and didn't lead to the main screen, because the map is built
-- without anyone listening to its events. They are its page's.
local set_page = CoreScenarioTemplatePage.SetCoreStoryPage

function CoreScenarioTemplatePage:SetCoreStoryPage(page)
	set_page(self, page)

	self.event = self.event or page.event
end

-- The island of the 2023 anniversary: touching the resource at the top left the game loading forever. The island
-- passes the window the kind and the number apart, and the window expects a Drop. Drop.Change is what the game uses
-- for that.
local show_resource = SixthAnniversaryIslandItemWindowLayer.didEnter

function SixthAnniversaryIslandItemWindowLayer:didEnter()
	Drop.Change(self.contextData.drop)

	return show_resource(self)
end

-- The same at that island's spots: no option with a cost (10 materials, 50 coins) could be chosen.
function IslandEvent:CheckTrigger(option)
	if self:getConfig("type") ~= 2 then
		return true
	end

	local chosen = underscore.detect(self:getConfig("params"), function(p)
		return p[1] == option
	end)
	local cost = chosen and chosen[2] and Drop.Create(chosen[2])

	if cost and cost:getOwnedCount() < cost.count then
		return false, i18n("common_no_item_1")
	end

	return true
end
