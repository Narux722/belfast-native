-- Two more pages in the game's settings, Graphics and Keys, with what a phone doesn't have, and the 3D options
-- completed. What each option does is in src/managed/Native/Settings.cs.

local N = NativeSettings

-- The game takes whoever throws an error off its per-frame list (or off a timer) forever. Whatever of ours runs all
-- the time goes through here: the error is told once and it goes on.
function NativeGuard(what, f)
	local said

	return function()
		local ok, why = xpcall(f, tolua.traceback)

		if not ok and why ~= said then
			said = why

			Debugger.LogError("[native] " .. what .. ": " .. why)
		end
	end
end

local function wrap(owner, method, new)
	local original = owner[method]

	assert(type(original) == "function", method)

	owner[method] = function(...)
		return new(original, ...)
	end
end

local function say(key, text)
	rawset(pg.gametip, key, {tip = text})

	return key
end

-- ---- frames per second

-- Minigames count frames: they ask how fast the game runs and assume it is 30 or 60. They are always answered that
-- (FrameRate, in C#), and while one is open the game runs at 60. One of them is whatever runs every frame from their
-- folders, and the minigame screens.
local PerFrame = {"^@view/activity/", "^@view/minigame/", "^@view/gamehall/", "^@view/dorm3d/game/", "^@mod/island/view/page/"}
local alive = {}

local function check()
	local any = false

	for who, since in pairs(alive) do
		-- one that is added from another beat (a countdown) joins the list only when that beat ends
		if who.removed and since ~= Time.frameCount then
			alive[who] = nil
		else
			any = true
		end
	end

	if any ~= NATIVE_SIXTY then
		NATIVE_SIXTY = any

		N.Sixty(any)
	end
end

local counts_frames = setmetatable({}, {__mode = "k"})

local function note(node)
	local f = node.value.func

	if counts_frames[f] == nil then
		local source = string.lower(debug.getinfo(f, "S").source)

		counts_frames[f] = _.any(PerFrame, function(p)
			return string.find(source, p) ~= nil
		end)
	end

	if counts_frames[f] then
		alive[node] = Time.frameCount

		check()
	end
end

for _, beat in ipairs({UpdateBeat, LateUpdateBeat, FixedUpdateBeat}) do
	local add, add_listener = beat.Add, beat.AddListener

	rawset(beat, "Add", function(self, ...)
		local node = add(self, ...)

		note(node)

		return node
	end)
	rawset(beat, "AddListener", function(self, node)
		add_listener(self, node)
		note(node)
	end)
end

wrap(BaseMiniGameView, "enter", function(original, self, ...)
	self.native_alive = {}
	alive[self.native_alive] = Time.frameCount

	check()

	return original(self, ...)
end)
wrap(BaseMiniGameView, "exit", function(original, self, ...)
	if self.native_alive then
		self.native_alive.removed = true
	end

	return original(self, ...)
end)
check()

-- The render scale belongs to the 3D: outside the room and the island the pipeline would apply it to the menus. The
-- islands of the events (AnniversaryIsland2023, DOALinkIsland...) are drawings: not there either.
local In3d = {
	[Dorm3dRoomMediator] = "",
	[Dorm3dGameMediatorTemplate] = "",
	[CarWashMediator] = "",
	[IslandMediator] = "island",
	[SharedIslandMediator] = "island"
}
local in_3d = false

local function scale_here()
	local c = getProxy(ContextProxy):getCurrentContext()
	local kind = c and In3d[c.mediator] or false

	if kind ~= in_3d then
		in_3d = kind

		if kind then
			GraphicSettingConst.SettingQuality(kind == "island")
		else
			N.Scale(100)
		end
	end
end

Timer.New(NativeGuard("settings", function()
	check() -- the ones taken off by themselves don't tell
	scale_here()
end), 0.5, -1):Start()

-- ---- the 3D options: the game's, completed

local C = GraphicSettingConst
local Ultra = 5
local settings = {}

for _, a in ipairs(C.settings) do
	settings[a.playerPrefsname] = a
	a.defaultValues[Ultra] = a.defaultValues[3]
end

-- "Max resolution" limited the width to 720p, 1080p or 2K. In a window what matters is the proportion, and a desktop
-- graphics card can draw more and shrink it: the best antialiasing there is
-- (src/managed/Yongshi.BLRP.Editor/Supersampling.cs).
local scale = settings.resolution

scale.playerPrefsname = "native_scale"
scale.settingName = say("native_scale", "3D render scale")
scale.options, scale.optionNames = {50, 75, 100, 125, 150, 200}, {}

for i, v in ipairs(scale.options) do
	scale.optionNames[i] = say("native_scale_" .. v, v .. "%")
end

scale.defaultValues = {75, 100, 100, 100, 100}

settings.shadowUpdateMode.defaultValues[Ultra] = 3
settings.gameOptions.defaultValues[Ultra] = 3
settings.renderingQuality.defaultValues[Ultra] = 1
settings.enablePostAntialiasing.defaultValues[Ultra] = 1

-- Three that the game obeys and didn't show.
settings.bloomIntensity.isShow = 1
settings.enableAO.isShow = 1
settings.enableAO.settingName = say("native_ao", "Ambient occlusion")
settings.enableFog.isShow = 1
settings.enableFog.settingName = say("native_fog", "Fog")

-- "Shader quality" picks a variant (_LOW_QUALITY) that none of the game's shaders has: it does nothing.
settings.shaderQuality.isShow = 0

-- The ones that only show where the scene uses them say so in their name.
settings.enableReflection.settingName = say("native_reflections", "Reflections (water, ground)")
settings.enableAdditionalLights.settingName = say("native_lights", "Extra lights (where there are lamps)")
settings.enableDOF.settingName = say("native_depth", "Depth of field (some scenes)")
settings.enableDistort.settingName = say("native_distortion", "Distortion (some effects)")
settings.shadowUpdateMode.settingName = say("native_refresh", "Shadow refresh (while moving)")

-- The island's grass, flowers and some particles, culled by the graphics card instead of the processor: it draws
-- more. No level turns it on: the game itself warns that some computers can close with it. It is kept under another
-- name so as not to inherit what was left from when High turned it on.
local vegetation = settings.enableGPUDriver

vegetation.playerPrefsname, vegetation.defaultValues = "native_vegetation", {0, 0, 0, 0, 0}
vegetation.settingName = say("native_vegetation", "More vegetation (GPGPU)")
vegetation.tips = say("native_vegetation_warning", "The graphics card draws the island's grass, and more of it. The game itself warns that some computers may close with this on: if that happens to you, turn it off.\nTurn it on?")

-- When going from a preset to Custom the game copied the switches wrong: in its Lua 0 counts as true, and they all
-- ended up On.
local function copy(suffix)
	return function(self, touched)
		if self.graphicLevel == C.SettingLevel.Custom then
			return
		end

		for _, a in ipairs(C.settings) do
			if a ~= touched then
				PlayerPrefs.SetInt(a.playerPrefsname .. suffix, a.defaultValues[self.graphicLevel])
			end
		end
	end
end

SettingsOtherGraphicsPanle.SetPlayerPrefSetting = copy("")
IslandSettingsOtherGraphicsPanle.SetPlayerPrefSetting = copy("island")

local function value(a, island)
	local level = PlayerPrefs.GetInt(island and C.PlayerGraphicLevelIsland or C.PlayerGraphicLevelDorm, C.SettingLevel.Custom)
	local v = level == C.SettingLevel.Custom and PlayerPrefs.GetInt(a.playerPrefsname .. (island and "island" or ""), -1) or -1

	return v ~= -1 and v or a.defaultValues[level]
end

function C.SettingQuality(island)
	local game = GraphicsInterface.Instance

	for _, a in ipairs(C.settings) do
		local v = value(a, island)

		if a == scale then
			N.Scale(in_3d and v or 100) -- the game's settings also come through here, from a menu
		else
			game:SetQualitySettings(a.parameterId, v)
		end
	end
end

-- The first time, the best a desktop graphics card gives. The game started the island at Low.
if not PlayerPrefs.HasKey("native_quality") then
	PlayerPrefs.SetInt("native_quality", 1)
	PlayerPrefs.SetInt(C.PlayerGraphicLevelDorm, Ultra)
	PlayerPrefs.SetInt(C.PlayerGraphicLevelIsland, Ultra)
end

-- The presets: Low, Medium, High, Ultra and Custom.
local Order = {1, 2, 3, Ultra, C.SettingLevel.Custom}

say("native_level_1", i18n("grapihcs3d_setting_quality_option_low"))
say("native_level_2", i18n("grapihcs3d_setting_quality_option_medium"))
say("native_level_3", i18n("grapihcs3d_setting_quality_option_high"))
say("native_level_4", i18n("grapihcs3d_setting_quality_option_custom"))
say("native_level_5", "Ultra")

local function presets(owner, key, notice, labels)
	function owner:OnInit()
		self.buttons = {}

		for i, button in ipairs(CustomIndexLayer.Clone2Full(self._tf:Find("speeds"), #Order)) do
			local level = Order[i]

			self.buttons[level] = button

			for _, t in ipairs(labels) do
				setText(button:Find(t), i18n("native_level_" .. level))
			end

			onToggle(self, button, function(on)
				if on then
					PlayerPrefs.SetInt(key, level)
					pg.m02:sendNotification(notice)
				end
			end, SFX_UI_TAG, SFX_UI_TAG)
		end
	end

	function owner:OnUpdate()
		triggerToggle(self.buttons[PlayerPrefs.GetInt(key, 2)], true)
	end
end

presets(SettingsGraphicsPanle, C.PlayerGraphicLevelDorm, NewSettingsMediator.SelectGraphicSettingLevel, {"Text"})
presets(IslandSettingsGraphicsPanle, C.PlayerGraphicLevelIsland, IslandSettingsPage.SELECTGRAPHICSETTINGLEVEL, {"off/Text", "on/Text"})

-- On the island the five fit in the template, three to a row; here, in one row.
wrap(SettingsGraphicsPanle, "OnInit", function(original, self)
	local grid = self._tf:Find("speeds"):GetComponent(typeof(GridLayoutGroup))
	local width = grid.cellSize.x * 2 + grid.spacing.x

	grid.spacing = Vector2(16, grid.spacing.y)
	grid.cellSize = Vector2((width - 16 * (#Order - 1)) / #Order, grid.cellSize.y)

	N.Columns(grid, #Order)

	self._tf.sizeDelta = Vector2(self._tf.sizeDelta.x, 250)

	original(self)

	for _, button in pairs(self.buttons) do
		button:Find("Text").anchoredPosition = Vector2(24, 0)
	end
end)

-- Their second title was another page's ("STANDBY MODE SETTINGS") and sat on top of the first.
for _, owner in ipairs({SettingsGraphicsPanle, SettingsOtherGraphicsPanle}) do
	function owner:GetTitleEn()
		return ""
	end
end

function SettingsGraphicsPanle:GetTitle()
	return "3D quality: Private Quarters and Island"
end

function SettingsOtherGraphicsPanle:GetTitle()
	return "3D settings"
end

-- ---- a panel of rows, on the template of the game's 3D panel

local Panel = class("NativePanel", SettingsBasePanel)

function Panel:GetUIName()
	return "GraphicSettingsOther"
end

function Panel:GetTitle()
	return self.title
end

function Panel:GetTitleEn()
	return ""
end

function Panel:OnInit()
	self.list = UIItemList.New(self._tf:Find("options"), self._tf:Find("options/notify_tpl"))

	self.list:make(function(what, i, tf)
		if what == UIItemList.EventUpdate then
			self:Row(self.rows[i + 1], tf)
		end
	end)
end

function Panel:OnUpdate()
	self.rows = self:Rows()

	self.list:align(#self.rows)
end

-- A row: text, help (shown on touching its name) and one of two things:
--   options = {{value, "name"}...} with get() and set(value): two make a switch; more, arrows;
--   show = "text" with press(set_text): a field that is clicked.
function Panel:Row(r, tf)
	local label, toggle, arrows = tf:Find("mask/Text"), tf:Find("toggle"), tf:Find("select")
	local on_off = r.options and #r.options == 2

	setText(label, r.text)
	setActive(toggle, on_off)
	setActive(arrows, not on_off)

	if r.help then
		onButton(self, label, function()
			pg.m02:sendNotification(NewSettingsMediator.SHOW_DESC, {alignment = 0, desc = r.help})
		end, SFX_PANEL)
	else
		removeOnButton(label)
	end

	if on_off then
		local off, on = toggle:Find("off"), toggle:Find("on")

		local function paint()
			local is_on = r.get() == r.options[2][1]

			setActive(off:Find("show"), not is_on)
			setActive(on:Find("show"), is_on)
		end

		paint()

		for i, button in ipairs({off, on}) do
			onButton(self, button, function()
				r.set(r.options[i][1])
				paint()
			end, SFX_CANCEL)
		end

		return
	end

	local less, more, field, shown = arrows:Find("leftbu"), arrows:Find("rightbu"), arrows:Find("mask"), arrows:Find("Text")

	removeOnButton(field)

	if not r.options then
		setActive(less, false)
		setActive(more, false)
		setText(shown, r.show)
		-- the letters are on top of the field and kept the click
		shown:GetComponent(typeof(Text)).raycastTarget = false
		onButton(self, field, function()
			r.press(function(t)
				if not self.exited then
					setText(shown, t)
				end
			end)
		end, SFX_PANEL)

		return
	end

	local at

	local function paint()
		at = 1

		for i, o in ipairs(r.options) do
			if o[1] == r.get() then
				at = i
			end
		end

		setActive(less, at > 1)
		setActive(more, at < #r.options)
		setText(shown, r.options[at][2])
	end

	paint()

	for button, step in pairs({[less] = -1, [more] = 1}) do
		onButton(self, button, function()
			r.set(r.options[at + step][1])
			paint()
		end, SFX_PANEL)
	end
end

local function stored(which)
	return function()
		return N.Get(which)
	end, function(v)
		N.Set(which, v)
	end
end

local function option(which, text, help, options)
	local get, set = stored(which)

	return {text = text, help = help, options = options, get = get, set = set}
end

local OffOn = {{0, "Off"}, {1, "On"}}

-- ---- Graphics: the window

local WindowPanel = class("NativeWindowPanel", Panel)

WindowPanel.title = "Display"

function WindowPanel:Rows()
	local full, width, height, hz, monitor_width, monitor_height, monitor, monitors = N.Display()
	local r = {}

	-- The window changes on the next frame: it is asked again a moment later.
	local function later()
		onDelayTick(function()
			if not self.exited then
				self:OnUpdate()
			end
		end, 0.3)
	end

	table.insert(r, {
		text = "Full screen",
		help = "Borderless full screen at the resolution of your monitor. F11 and Alt+Enter do the same at any time.",
		options = {{false, "Off"}, {true, "On"}},
		get = function()
			return full
		end,
		set = function(on)
			N.FullScreen(on)

			full = on

			later()
		end
	})

	if not full then
		local sizes, listed = {}, false

		for _, t in ipairs({{1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3200, 1800}, {3840, 2160}}) do
			if t[1] < monitor_width and t[2] < monitor_height then
				table.insert(sizes, {t[1] * 10000 + t[2], t[1] .. " x " .. t[2]})

				listed = listed or t[1] == width and t[2] == height
			end
		end

		if not listed then
			table.insert(sizes, {width * 10000 + height, width .. " x " .. height})
			table.sort(sizes, function(a, b)
				return a[1] < b[1]
			end)
		end

		table.insert(r, {
			text = "Window size",
			help = "You can also drag the edges of the window. The size is remembered.",
			options = sizes,
			get = function()
				return width * 10000 + height
			end,
			set = function(v)
				width, height = math.floor(v / 10000), v % 10000

				N.Resize(width, height)
				later()
			end
		})
	end

	local names = string.split(monitors, "|")

	if #names > 1 then
		local options = {}

		for i, n in ipairs(names) do
			options[i] = {i, i .. ": " .. n}
		end

		table.insert(r, {
			text = "Monitor",
			options = options,
			get = function()
				return monitor
			end,
			set = function(i)
				N.MoveTo(i)

				monitor = i

				later()
			end
		})
	end

	local rates, current = {}, N.Get("fps_limit")

	if current > hz and current > 60 then
		N.Set("fps_limit", hz)

		current = hz
	end

	-- the current one too, even if it is half of another monitor's
	for _, n in ipairs({30, 60, hz / 2, 120, hz, current}) do
		local listed = false

		for _, c in ipairs(rates) do
			listed = listed or c[1] == n
		end

		if not listed and n == math.floor(n) and (n <= 60 or n <= hz) then
			table.insert(rates, {n, n .. (n == hz and " (display)" or "")})
		end
	end

	table.sort(rates, function(a, b)
		return a[1] < b[1]
	end)

	table.insert(r, option("fps_limit", "Frame rate limit", "The game was made for 30 and 60. Menus, combat, the island and Private Quarters run correctly at any of these. Minigames count frames, so they always stay at 60.", rates))
	table.insert(r, option("native.vsync", "VSync", "Frames are shown exactly when the monitor refreshes: steadier motion and no tearing. It works when the limit is the refresh rate of your monitor or an exact fraction of it.", OffOn))
	table.insert(r, option("native.background", "Limit in the background", "Lowers the frame rate while you are in another window, to leave the computer free. The game keeps playing.", {{0, "Off"}, {30, "30"}, {15, "15"}}))
	table.insert(r, option("native.counter", "Show frame rate", "Frames per second, and the longest frame of the last half second.", OffOn))

	return r
end

-- ---- Graphics: the image

local ImagePanel = class("NativeImagePanel", Panel)

ImagePanel.title = "Image"

function ImagePanel:Rows()
	return {
		option("native.filtering", "Texture filtering", "Keeps the ground, the sea and the walls sharp when seen at an angle. Practically free on a desktop graphics card.", {{0, "Mobile"}, {4, "4x"}, {8, "8x"}, {16, "16x"}}),
		option("native.smooth", "Smooth combat motion", "Ships, planes, bullets and the camera move at the full frame rate. The original game moves them 30 times a second at any frame rate. The fight itself does not change.", OffOn),
		{
			text = "Default settings",
			show = "Restore",
			press = function()
				pg.MsgboxMgr.GetInstance():ShowMsgBox({
					content = "Restore every option of this page to its default?",
					onYes = function()
						local mute = N.Get("native.mute") -- it belongs to the sound page

						N.Restore()
						N.Set("native.mute", mute)
						PlayerPrefs.SetInt(C.PlayerGraphicLevelDorm, Ultra)
						self.page:RefreshPanels()
					end
				})
			end
		}
	}
end

-- ---- the page: the two above and the game's two 3D panels

local function chosen()
	local r = {PlayerPrefs.GetInt(C.PlayerGraphicLevelDorm, 0)}

	for i, a in ipairs(C.settings) do
		r[i + 1] = PlayerPrefs.GetInt(a.playerPrefsname, -1)
	end

	return table.concat(r, " ")
end

local GraphicsPage = class("NativeGraphicsPage", Settings3DPage)

function GraphicsPage:GetPanels()
	return {WindowPanel, ImagePanel, SettingsGraphicsPanle, SettingsOtherGraphicsPanle}
end

wrap(GraphicsPage, "OnLoaded", function(original, self)
	original(self)

	self.contextData.native_before = self.contextData.native_before or chosen()

	for _, p in ipairs(self.panels) do
		p.page = self
	end
end)

function GraphicsPage:RefreshPanels()
	for _, p in ipairs(self.panels) do
		p:OnUpdate()
	end

	self:RebuildLayout(function()
		return
	end)
end

-- From here the 3D is chosen for both places at once; in the room and on the island, each one's own. If nothing was
-- touched, the island keeps what it had.
local function copy_to_island(before)
	if chosen() == before then
		return
	end

	PlayerPrefs.SetInt(C.PlayerGraphicLevelIsland, PlayerPrefs.GetInt(C.PlayerGraphicLevelDorm, Ultra))

	for _, a in ipairs(C.settings) do
		if PlayerPrefs.HasKey(a.playerPrefsname) then
			PlayerPrefs.SetInt(a.playerPrefsname .. "island", PlayerPrefs.GetInt(a.playerPrefsname))
		end
	end
end

-- ---- Keys

local Names = {
	BackQuote = "`", Return = "Enter", KeypadEnter = "Keypad Enter", UpArrow = "Up", DownArrow = "Down", LeftArrow = "Left", RightArrow = "Right",
	Mouse1 = "Right click", Mouse2 = "Middle click", Minus = "-", Equals = "=", LeftBracket = "[", RightBracket = "]", Semicolon = ";", Quote = "'",
	Comma = ",", Period = ".", Slash = "/", Backslash = "\\", LeftControl = "Left Ctrl", RightControl = "Right Ctrl",
	PadDpadUp = "D-pad Up", PadDpadDown = "D-pad Down", PadDpadLeft = "D-pad Left", PadDpadRight = "D-pad Right",
	PadLeftShoulder = "LB", PadRightShoulder = "RB", PadLeftTrigger = "LT", PadRightTrigger = "RT", PadLeftStick = "LS", PadRightStick = "RS"
}

local function readable(keys)
	local r = {}

	for _, t in ipairs(string.split(keys, ",")) do
		if t ~= "" then
			local n = Names[t] or string.gsub(string.gsub(string.gsub(t, "^Alpha", ""), "^Pad", "Pad "), "(%l)(%u)", "%1 %2")

			table.insert(r, n)
		end
	end

	return #r > 0 and table.concat(r, " / ") or "-"
end

local Groups = {{"move", "Movement"}, {"battle", "Combat and minigames"}, {"walk", "Island and minigames"}, {"general", "Everywhere"}}

-- The actions of Keys.cs, in their order.
local function actions()
	return _.map(_.reject(string.split(NativeKeys.List(), "\n"), function(line)
		return line == ""
	end), function(line)
		local a = string.split(line, "|")

		return {name = a[1], group = a[2], text = a[3], keys = a[4]}
	end)
end

local function keys_panel(group, title)
	local P = class("NativeKeysPanel_" .. group, Panel)

	P.title = title

	function P:Rows()
		local r = {}

		for _, a in ipairs(actions()) do
			if a.group == group then
				table.insert(r, {
					text = a.text,
					show = readable(a.keys),
					press = function(tell)
						self.page:WaitForKey(a, tell)
					end
				})
			end
		end

		return r
	end

	return P
end

local KeysPage = class("NativeKeysPage", Settings3DPage)
local Defaults = class("NativeDefaultsPanel", Panel)

Defaults.title = "Keys and controller"

function Defaults:Rows()
	return {
		{
			text = "Click a box, then press a key. Esc cancels.",
			show = "Restore defaults",
			press = function()
				pg.MsgboxMgr.GetInstance():ShowMsgBox({
					content = "Restore every key to its default?",
					onYes = function()
						NativeKeys.Restore()
						self.page:RefreshPanels()
					end
				})
			end
		}
	}
end

function KeysPage:GetPanels()
	local r = {Defaults}

	for _, g in ipairs(Groups) do
		table.insert(r, keys_panel(g[1], g[2]))
	end

	return r
end

KeysPage.OnLoaded = GraphicsPage.OnLoaded
KeysPage.RefreshPanels = GraphicsPage.RefreshPanels

-- A key replaces the keyboard's and a button the gamepad's: the other stays.
function KeysPage:WaitForKey(action, tell)
	tell("Press a key...")
	NativeKeys.Listen(function(key)
		if key ~= "" then
			local is_pad = string.find(key, "^Pad") ~= nil
			local left = {key}

			for _, t in ipairs(string.split(action.keys, ",")) do
				if t ~= "" and (string.find(t, "^Pad") ~= nil) ~= is_pad then
					table.insert(left, is_pad and 1 or #left + 1, t)
				end
			end

			local lost = NativeKeys.Assign(action.name, table.concat(left, ","))

			for _, a in ipairs(actions()) do
				if a.name == lost then
					pg.TipsMgr.GetInstance():ShowTips("That key was in use. It no longer does: " .. a.text)
				end
			end
		end

		if self.panels then
			self:RefreshPanels()
		end
	end)
end

wrap(KeysPage, "Hide", function(original, self)
	NativeKeys.StopListening()
	original(self)
end)
wrap(KeysPage, "OnDestroy", function(original, self)
	NativeKeys.StopListening()
	original(self)
end)

-- ---- both pages, in the column on the left

wrap(NewSettingsScene, "init", function(original, self)
	original(self)

	local column, pages = self._tf:Find("blur_panel/adapt/left_length"), self._tf:Find("pages")
	local template = column:Find("threeD")

	local function page(owner, name, place)
		local button = tf(cloneTplTo(template, column, name))

		setImageSprite(button:Find("Image"), N.Icon(name))
		setImageSprite(button:Find("selected/Image"), N.Icon(name .. "_on"))
		setActive(button, true)
		button:SetSiblingIndex(place)
		table.insert(self.pages, owner.New(pages, self.event, self.contextData))
		table.insert(self.toggles, button)
	end

	page(GraphicsPage, "graphics", 2)

	if NativeKeys then
		page(KeysPage, "keys", 4)
	end

	-- seven fit in the height where the game put five
	local grid = column:GetComponent(typeof(UnityEngine.UI.GridLayoutGroup))
	local height = column.rect.height / 7

	if height < grid.cellSize.y then
		grid.cellSize = Vector2(grid.cellSize.x, height)
	end
end)

wrap(NewSettingsScene, "willExit", function(original, self)
	if self.contextData.native_before then
		copy_to_island(self.contextData.native_before)

		self.contextData.native_before = nil
	end

	original(self)
	PlayerPrefs.Save()
end)

local InBackground = class("NativeBackgroundPanel", Panel)

InBackground.title = "In the background"

function InBackground:Rows()
	return {option("native.mute", "Mute", "Silences the game while you are in another window. It keeps playing.", OffOn)}
end

wrap(SettingsResPage, "GetPanels", function(original, self)
	local r = original(self)

	table.insert(r, 2, InBackground)

	return r
end)

-- The frame rate is in Graphics, with more to choose from.
wrap(SettingsOptionPage, "GetPanels", function(original, self)
	return _.select(original(self), function(p)
		return p ~= SettingsFpsPanle
	end)
end)
