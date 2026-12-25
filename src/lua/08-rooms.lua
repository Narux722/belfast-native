-- What the original game has broken in the rooms and on the island.

-- Four talks (New Jersey: 11040, 11052 and 11054; Taihou: 12018) have the girl's number where her picture's goes. The
-- talk failed when it started, and the room was left without buttons or a way out. With tbActor the number is from
-- another table (TB and her friends, in 511 lines of the stories): there it is right.
local construct = DialogueStep.Ctor

function DialogueStep:Ctor(data)
	if data.actor and data.actor > 0 and not data.tbActor and not pg.ship_skin_template[data.actor] then
		data.actor, data.actorName = nil, data.actorName or data.actor
	end

	construct(self, data)
end

-- The card of a limited-time item in the island's shop starts another timer each time one is bought and stops only
-- the last: the one left goes on counting for a window that no longer exists.
local start_timer = IslandShopItemLayer.StartTimer

function IslandShopItemLayer:StartTimer(each)
	self:RemoveTimer()
	start_timer(self, each)
end

-- The island's mail doesn't handle Back, and on a PC people expect to leave with Escape: like the usual mail.
IslandMailScene.onBackPressed = MailScene.onBackPressed

-- On passing next to a piece of furniture on the island, the game asks it whether it is a gift, and furniture doesn't
-- know how to answer.
function AgoraPlaceableItem:IsGift()
	return false
end
