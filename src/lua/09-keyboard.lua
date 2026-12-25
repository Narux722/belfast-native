-- What each key does in each place. NativeKeys knows the keys and the gamepad, by actions
-- (src/managed/Native/Keys.cs, user/keys.txt); here it is said who gets each one:
--   moving: the battle's stick, by its value; where there is no stick, walking or scrolling the map;
--   action1 to 4, pause, auto, speed: the real button, if it is visible and nothing covers it;
--   the minigames: the keyboard their authors left for their editor.

-- Battle: the buttons, by what they are. In each place there is only one in sight.
local battle

local SkillView = ys.Battle.BattleSkillView
local create, dispose = SkillView.Ctor, SkillView.Dispose

function SkillView:Ctor(...)
	create(self, ...)

	battle = self
end

function SkillView:Dispose(...)
	battle = nil

	dispose(self, ...)
end

-- From left to right on the screen: 4, 1, 2, 3.
local weapons = {
	action1 = { "_airStrikeBtn", "_boostBtn", "_shiftBtn" },
	action2 = { "_torpedoBtn" },
	action3 = { "_chargeBtn", "_diveBtn", "_floatBtn" },
	action4 = { "_subStriveBtn", "_specialBtn" }
}
local around = {
	pause = "PauseBtn",
	auto = "AutoBtn",
	speed = "LocalSpeedBtn"
}

local function in_battle(action)
	for _, which in ipairs(weapons[action] or {}) do
		local button = battle[which]

		if button and NativeKeys.Press(action, go(button:GetSkin())) then
			return
		end
	end

	local other = around[action] and battle._ui._tf:Find(around[action])

	if other and not NativeKeys.Press(action, go(other)) and action == "pause" then
		NativeKeys.Back() -- it was already paused
	end
end

-- Minigames with buttons and no keyboard of their own: by the button's name.
local loose = {
	action1 = { "ActCtl", "btn_carry", "btn_bomb", "btnCapture", "btnSpecial", "btn_boost", "btnAtk", "A_btn", "Skill_0", "Light" },
	action2 = { "B_btn", "Skill_1", "Heavy" },
	action3 = { "C_btn", "Skill_2", "Dodge" },
	action4 = { "Skill_3" },
	jump = { "btn_boost", "btnJump" }
}

local function open_minigame()
	local context = getProxy(ContextProxy) and getProxy(ContextProxy):getCurrentContext()
	local mediator = context and context.mediator and pg.m02:retrieveMediator(context.mediator.__cname)
	local view = mediator and mediator.viewComponent

	return view and view.GetMGData and view._tf
end

local function in_minigame(root, action)
	local all = root:GetComponentsInChildren(typeof(RectTransform))

	for _, name in ipairs(loose[action] or {}) do
		for i = 0, all.Length - 1 do
			if all[i].name == name and NativeKeys.Press(action, go(all[i])) then
				return
			end
		end
	end
end

-- The keyboard their authors use in their editor (turned off on a phone by IsUnityEditor): those functions, and only
-- those, are told that they are in the editor. What they ask about a Unity key is answered with the action it stands
-- for, so changed keys and the gamepad count too.
local names = {
	W = { "up" },
	A = { "left" },
	S = { "down" },
	D = { "right" },
	J = { "action1" },
	K = { "action2" },
	Space = { "jump" }
}
local asked = {}

local function editor(changes)
	local function ask(what)
		return function(key)
			for _, action in ipairs(changes and changes[tostring(key)] or names[tostring(key)] or {}) do
				asked[action] = Time.frameCount

				if NativeKeys[what](action) then
					return true
				end
			end

			return false
		end
	end

	return setmetatable({
		IsUnityEditor = true,
		Application = setmetatable({ isEditor = true }, { __index = Application }),
		Input = setmetatable({
			GetKey = ask("Held"),
			GetKeyDown = ask("Pressed"),
			GetKeyUp = ask(changes and changes.onRelease or "Released")
		}, { __index = Input })
	}, { __index = _G, __newindex = _G })
end

local common = editor()
local two_keys = editor({ F = { "left" }, J = { "right", "action1" } }) -- left and right
local ab = editor({ A = { "action1" }, S = { "action2" } }) -- buttons A and B
local at_once = editor({ onRelease = "Pressed" }) -- it looks at down and right when they are released: let it be when they are pressed

for owner, how in pairs({
	BoatAdGameView = { common, "initEvent", "Update" },
	GameRoomBoatAdView = { common, "initEvent", "Update" },
	CastleGameView = { common, "initEvent", "Update" },
	SailBoatGameView = { common, "initEvent", "Update" },
	PacGameView = { common, "gameStep" },
	CutFruitGameView = { common, "gameStep" },
	MusicBeatGameView = { common, "gameStep" },
	WatermelonGameView = { common, "gameStep" },
	GameRoomWatermelonView = { common, "gameStep" },
	LaunchBallGameView = { common, "initEvent", "Update" },
	GameRoomLaunchView = { common, "initEvent", "Update" },
	HalloweenGameView = { common, "AddDebugInput" },
	GameRoomHalloweenView = { common, "AddDebugInput" },
	SnowballGameView = { common, "AddDebugInput" },
	GameRoomSnowballView = { common, "AddDebugInput" },
	CrossRoadGamingUI = { common, "AddDebugInput" },
	TouchCakeGameView = { common, "initEvent", "UpdateBeat" },
	RacingMiniGameController = { common, "InitTimer" },
	NenjuuGameController = { common, "AddDebugInput" },
	DOAPPMiniGameController = { common, "InitTimer", "AddDebugInput" },
	TowerClimbingView = { common, "AddDebugInput" },
	ToLoveGameView = { at_once, "initEvent", "Update" },
	FushunAdventureGame = { ab, "AddDebugInput" },
	IslandQTEMiniGameLayer = { two_keys, "didEnter" }
}) do
	for i = 2, #how do
		setfenv(_G[owner][how[i]], how[1])
	end
end

-- The island: whatever is next to the player (talking, entering, harvesting, felling) and, when fishing, the rod.
local function on_the_island(action)
	local view = _IslandCore and _IslandCore:GetView()

	if action ~= "action1" or not view then
		return
	end

	local fishing, choices, work = view:GetSubView(IslandFishingOPView), view:GetSubView(IslandInteractionView), view:GetSubView(IslandOpView)
	local buttons = {}

	if fishing and fishing.qteTr and not IsNil(fishing.qteTr) then
		buttons[1] = fishing.qteTr.transform:Find("fishing_btn")
	end

	for i = 0, choices and choices.interactionPanel and choices.interactionPanel.childCount - 1 or -1 do
		buttons[#buttons + 1] = choices.interactionPanel:GetChild(i)
	end

	buttons[#buttons + 1] = work and work.opBtn or nil

	for _, button in ipairs(buttons) do
		if NativeKeys.Press(action, go(button)) then
			return
		end
	end
end

-- The client pack's area for the emulator's touch: there is no such touch here.
function MiniGameJoyStick.BindKeys()
	return
end

-- Music: in its editor touch doesn't work; here both do.
for _, owner in ipairs({ MusicGameView, GameRoomMusicView }) do
	local game_step = owner.gameStepNew

	function owner:gameStepNew()
		local i, d = self.mousedowningleft_flag, self.mousedowningright_flag

		self.mousedowningleft_flag = i or two_keys.Input.GetKey(KeyCode.F)
		self.mousedowningright_flag = d or two_keys.Input.GetKey(KeyCode.J)

		game_step(self)

		self.mousedowningleft_flag, self.mousedowningright_flag = i, d
	end
end

-- Confirm: the message box's accept button; without a box, "tap to continue".
local function confirm()
	local box = pg.MsgboxMgr.GetInstance()

	if box._go and isActive(box._go) then
		local which = tostring(box.settings.yesBtnType or pg.MsgboxMgr.BUTTON_BLUE)

		for i = 0, box._btnContainer.childCount - 1 do
			local button = box._btnContainer:GetChild(i)

			if button.name:match("custom_button_(%d+)") == which then
				return NativeKeys.Press("confirm", go(button))
			end
		end

		return
	end

	local styled = pg.NewStyleMsgboxMgr.GetInstance()

	if styled._tf and isActive(styled._tf) then
		local yes = styled._tf:Find("window/bottom/button_container/btn_confirm")

		return yes and NativeKeys.Press("confirm", go(yes))
	end

	local context = getProxy(ContextProxy) and getProxy(ContextProxy):getCurrentContext()

	-- on the main screen the background is the ship: touching her isn't going on
	if context and context.mediator ~= NewMainMediator or pg.NewStoryMgr.GetInstance():IsRunning() then
		NativeKeys.TapBackground("confirm")
	end
end

-- The chat: Enter sends what was written, and one can go on writing.
local function send()
	local mediator = pg.m02:retrieveMediator("NotificationMediator")
	local chat = mediator and mediator.viewComponent

	if chat and chat.input and chat.input.text ~= "" and NativeKeys.Press("confirm", go(chat.send)) then
		activateInputField(chat.input)
	end
end

local ui = pg.UIMgr.GetInstance()
local moving

local function look()
	local x, y, pressed = NativeKeys.EachFrame()
	-- a minigame that closes halfway leaves its own noted down, already destroyed
	local there = ui._stick and not IsNil(ui._stick)
	-- the game turns it off when it is the one steering: in auto mode, in exercises
	local stick = there and ui._stickActive and ui._stickCom.enabled

	if stick and (x ~= 0 or y ~= 0) then
		ui:UpdateStick(Vector3(x * 1000, y * 1000, 0) * (x * x + y * y < 0.98 and 0.05 or 1), 0)

		moving = true
	elseif moving then
		moving = nil

		if there then
			ui:UpdateStick(Vector3.zero, -1)
		end
	end

	NativeKeys.Walk(not stick)

	if NativeKeys.Submitted() then
		send()
	end

	if not pressed then
		return
	end

	-- a battle that was cut halfway doesn't say that it ended
	if battle and (not battle._ui or IsNil(battle._ui._tf)) then
		battle = nil
	end

	local minigame_view = not battle and open_minigame()

	for action in pressed:gmatch("%S+") do
		if asked[action] and Time.frameCount - asked[action] < 3 or action == "jump" and NativeKeys.Walking() then
			NativeKeys.Use(action)
		elseif battle then
			in_battle(action)
		elseif minigame_view then
			in_minigame(minigame_view, action)
		else
			on_the_island(action)
		end
	end

	if NativeKeys.Pressed("confirm") and not NativeKeys.Used("confirm") then
		confirm()
	elseif NativeKeys.Pressed("back") and not NativeKeys.Used("back") then
		-- in battle, Back did nothing until there was a pause to close
		if not battle or not NativeKeys.Press("back", go(battle._ui._tf:Find(around.pause))) then
			NativeKeys.Back()
		end
	end
end

-- Guarded (01-settings.lua): one single error, from a screen that closes halfway, left no keys at all, not even
-- Escape, until the game was reopened.
UpdateBeat:AddListener(UpdateBeat:CreateListener(NativeGuard("keys", look)))
