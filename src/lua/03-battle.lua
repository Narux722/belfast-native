-- The battle's speed button, readable with every combat interface. The client pack's button takes the size of the
-- pause button, which is a small square in the equippable interfaces, and lets the text wrap: "SPEED x1" was cut to
-- "SPEE" and the speed couldn't be told.
local build = BattleScene.InitLocalSpeedBtn
local Width, Height = 200, 64

if build then
	function BattleScene:InitLocalSpeedBtn()
		build(self)

		local pause = self._tf:Find("PauseBtn")
		local button = pause and pause.parent:Find("LocalSpeedBtn")

		if not button then
			return
		end

		local missing = Width - button.sizeDelta.x

		if missing > 0 then
			local p = button.anchoredPosition

			button.sizeDelta = Vector2(Width, Height)
			button.anchoredPosition = Vector2(p.x - missing * (1 - button.pivot.x), p.y)
		end

		local label = button:Find("Text")

		if label then
			label = label:GetComponent(typeof(Text))
			label.horizontalOverflow = ReflectionHelp.RefGetField(typeof("UnityEngine.HorizontalWrapMode"), "Overflow", nil)
		end
	end
end

