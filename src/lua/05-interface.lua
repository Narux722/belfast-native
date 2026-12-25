-- The Bulin that hides in April. The picture of one of the four comes in the Default layer, which the interface's
-- camera doesn't look at: it couldn't be seen and covered the button under it.
local prepare = AprilFoolBulinSubView.OnInit

function AprilFoolBulinSubView:OnInit()
	prepare(self)

	if self._tf and not IsNil(self._tf) then
		pg.ViewUtils.SetLayer(self._tf, Layer.UI)
	end
end

-- The photo camera: choosing the outfit has its title in Chinese, because the English client only translated the same
-- window of the profile (SwitchSkinLayer). It gets its text.
local choose_skin = SnapshotSelectCharLayer.initSelectSkinPanel

function SnapshotSelectCharLayer:initSelectSkinPanel()
	choose_skin(self)
	setText(self.skinPanel:Find("select_skin/title/Text"), i18n("dorm3d_clothing_choose"))
end

-- A chat goes down to the last message once, when it opens, but each bubble grows when its frame arrives: with twenty
-- messages they finish arriving later, and it was left a thousand points above. From there it didn't follow the new
-- messages either: what one wrote couldn't be seen. What grows doesn't take it off the bottom; whoever scrolls by
-- hand does.
local timer

local function stay_at_bottom(bubbles)
	local list = bubbles.parent
	local height = bubbles.rect.height

	if timer then
		timer:Stop()
	end

	timer = Timer.New(function()
		if IsNil(bubbles) then
			return timer:Stop()
		end

		local now = bubbles.rect.height
		local missing = GetComponent(list, typeof(ScrollRect)).normalizedPosition.y * (now - list.rect.height)

		if now > height and missing < now - height + 30 then
			scrollToBottom(list)
		end

		height = now
	end, 0.1, -1)

	timer:Start()
end

for owner, x in pairs({
	[NotificationLayer] = { "updateAll", "content" },
	[ChatRoomLayer] = { "openChatPanel", "chatsContainer" }, -- with a friend
	[GuildThemePage] = { "UpdateAllChat", "chatContent" }
}) do
	local build = owner[x[1]]

	owner[x[1]] = function(self, ...)
		build(self, ...)
		stay_at_bottom(self[x[2]])
	end
end

-- The guild operation: the boss's picture came out blank. The client asks for "boss_b4_1" and has "b4_1".
local show = GuildEventPage.ShowDesc

function GuildEventPage:ShowDesc(node)
	show(self, node)

	if node.data:IsBoss() then
		setImageSprite(self.descPanel, LoadSprite("GuildMission/" .. node.data:GetIcon(), ""))
	end
end

-- The main screen's carousel moves to the next banner when it is dragged half its width, but it compares pixels with
-- an interface measure: that held for a 1080 screen, and in a smaller window it had to be dragged almost whole.
local add_drag = BannerScrollRect.AddDrag

function BannerScrollRect:AddDrag()
	local event = self.dragEvent

	local function scaled(method)
		return function(_, callback)
			event[method](event, function(who, data)
				local scale = Screen.height / pg.UIMgr.GetInstance().UIMain.rect.height

				callback(who, {position = {x = data.position.x / scale}})
			end)
		end
	end

	self.dragEvent = {AddBeginDragFunc = scaled("AddBeginDragFunc"), AddDragFunc = scaled("AddDragFunc"), AddDragEndFunc = scaled("AddDragEndFunc")}

	add_drag(self)

	self.dragEvent = event
end
