-- What the game assumes of a phone and is different on a PC. It runs only once, with the game loaded and before the
-- login (Phone.ApplyLua).

function NativeNotice(text)
	pg.TipsMgr.GetInstance():ShowTips(text)
end

-- Replaces a method with another that receives the previous one.
local function wrap(owner, method, new)
	local original = owner[method]

	assert(type(original) == "function", method)

	owner[method] = function(...)
		return new(original, ...)
	end
end

-- The switches the game already has: augmented reality, brightness in auto battle, alarms.
LOCK_DORM3D_AR = true
LOCK_BATTERY_SAVEMODE = true
LOCK_ANDROID_EXACT_ALARM = true

-- Settings: without the pages and options that only make sense on a phone.
local function without_panel(page, panel)
	wrap(page, "GetPanels", function(original, self)
		return _.select(original(self), function(p)
			return p ~= panel
		end)
	end)
end

without_panel(SettingsOptionPage, SettingsNotificationPanel)
without_panel(SettingsOtherPage, SettingsAccountUSPanle)

wrap(SettingsConst, "GetConfigSettingsEnable", function(original, id)
	return id ~= SettingsConst.SwitchGraphicApi and original(id)
end)

pg.settings_other_template[SettingsConst.VibrateOnAutoBattle].desc = "When toggled ON, the taskbar button will flash after completing a battle in Auto mode if you are in another window."
pg.settings_other_template[SettingsConst.VibrateOnNewShip].desc = "When toggled ON, the taskbar button will flash when obtaining a ship of SR rarity or higher if you are in another window."

-- Resources: they are on this PC, neither downloaded nor deleted.
wrap(SettingsDownloadableBtn, "Ctor", function(original, self, data)
	data.isDel = false

	original(self, data)
	setActive(self.prefsBar, false)
end)

wrap(Dorm3dInsMainLayer, "FlushDownload", function(original, self, state)
	original(self, state)
	setActive(self.delete, false)
end)

-- Cryptolalia measures each video by opening it at the phone's path, to say under "delete" how much it takes. Here
-- the file can be somewhere else, and the screen was cut short by an error.
function Cryptolalia:GetResSize()
	return ""
end

wrap(CryptolaliaMainView, "FlushState", function(original, self, ...)
	original(self, ...)
	setActive(self.deleteBtn, false)
end)

function pg.RepairResMgr:Repair()
	NativeNotice("The launcher checks and prepares the game files every time it starts.")
end

-- Permissions: nobody asks for them.
function PermissionHelper.RequestCamera(ok)
	existCall(ok)
end

PermissionHelper.Request3DDorm = PermissionHelper.RequestCamera

function MainCameraBtn:OpenCamera()
	self:emit(NewMainMediator.GO_SNAPSHOT)
end

-- Photos: no camera, no augmented reality and no video recording (Windows records with Win+Alt+R). Where the camera's
-- view went, the port at this hour.
wrap(SnapshotScene, "init", function(original, self)
	original(self)
	setActive(self.takeVideoBtn, false)
	setActive(self.switchCamBtn, false)

	self.snapshot:GetComponent(typeof(RawImage)).texture = LoadSprite("commonbg/" .. MainBGView.GetBgAndBgm(), "").texture
end)

wrap(Dorm3dPhotoLayer, "init", function(original, self)
	original(self)
	setActive(self.btnAr, false)
	setActive(self._tf:Find("RightTop/Shot/Switch"), false)
end)

wrap(IslandPhotoMainPage, "OnInit", function(original, self)
	original(self)
	setActive(self._tf:Find("RightTop/Shot/Switch"), false)
end)

pg.gametip.word_save_ok.tip = "Saved in user/screenshots"

-- Sharing is saving the image. Without the SDK, the game would open a panel with two Chinese networks.
function pg.ShareMgr:ShowSharePanel()
	YSNormalTool.MediaTool.SavePhotoToAlbum(self.screenshotPath, function(ok)
		NativeNotice(ok and i18n("word_save_ok") or "The image could not be saved")
	end)
end

-- Back: the guild's message box was the only one that didn't close.
wrap(_G, "OnApplicationExit", function(original)
	local box = pg.GuildMsgBoxMgr.GetInstance()

	if box._tf and isActive(box._tf) and not isActive(pg.MsgboxMgr.GetInstance()._tf) then
		triggerButton(box.cancelBtn)
	else
		original()
	end
end)

-- The app store's measurements: every click on a pack went to Google.
function pg.TrackerMgr:Tracking()
	return
end
