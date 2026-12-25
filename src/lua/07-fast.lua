-- Lua's collector, little by little. On entering and leaving the island and the rooms, on building the equipment list
-- and on some screens the game ran it whole at once: 0.5 to 1.4 s frozen each time, because the phone needed that
-- memory right then. Here it goes by steps, a few milliseconds per frame, with the mechanism the game already uses
-- when it changes screens (GCThread).
local original = collectgarbage

-- with_unity: at the end, also let go of the textures and bundles nobody uses any more. Before the end it is useless:
-- what Lua hasn't let go of yet counts as used.
function NativeCollect(with_unity)
	local gc = GCThread.GetInstance()

	gc.needUnityGC = gc.needUnityGC or with_unity
	gc.modDespues = nil -- even if little has piled up since the last time (the client pack's own version keeps count there)

	gc:LuaGC(false)
end

function collectgarbage(what, how_much)
	if what == nil or what == "collect" then
		NativeCollect(false)

		return 0
	end

	return original(what, how_much)
end

local collect = GCThread.LuaGC

function GCThread:LuaGC(now)
	if now then
		self.modDespues = nil
	end

	return collect(self, false)
end
