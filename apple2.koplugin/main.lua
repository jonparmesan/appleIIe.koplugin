--[[--
This plugin lets you play Apple IIe games on your Kindle.

Adds "Apple IIe" to KOReader's Tools menu. Scans the disks/ folder
for disk images, shows a game list, and launches the emulator.

@module koplugin.apple2
--]]--

local Device = require("device")
local InfoMessage = require("ui/widget/infomessage")
local Menu = require("ui/widget/menu")
local Screen = Device.screen
local UIManager = require("ui/uimanager")
local WidgetContainer = require("ui/widget/container/widgetcontainer")
local lfs = require("libs/libkoreader-lfs")
local _ = require("gettext")

local BINARY = "/mnt/us/extensions/Apple2/apple2"
local DISKS_DIR = "/mnt/us/extensions/Apple2/disks"
local DISK_EXTENSIONS = { dsk = true, ["do"] = true, po = true, nib = true, woz = true }

local Apple2 = WidgetContainer:extend{
    name = "apple2",
    is_doc_only = false,
}

function Apple2:init()
    self.ui.menu:registerToMainMenu(self)
end

function Apple2:addToMainMenu(menu_items)
    menu_items.apple2 = {
        text = _("Apple IIe"),
        sorting_hint = "more_tools",
        callback = function()
            self:showGameList()
        end,
    }
end

function Apple2:scanDisks()
    local games = {}
    local ok, iter, dir_obj = pcall(lfs.dir, DISKS_DIR)
    if not ok then return games end

    for f in iter, dir_obj do
        if f == "." or f == ".." or f:sub(1, 2) == "._" then goto continue end
        local ext = f:match("%.(%w+)$")
        if ext and DISK_EXTENSIONS[ext:lower()] then
            local name = f:match("^(.+)%.[^.]+$") or f
            name = name:gsub("_", " ")
            table.insert(games, {
                text = name,
                path = DISKS_DIR .. "/" .. f,
            })
        end
        ::continue::
    end

    table.sort(games, function(a, b) return a.text < b.text end)
    return games
end

function Apple2:showGameList()
    local games = self:scanDisks()
    if #games == 0 then
        UIManager:show(InfoMessage:new{
            text = _("No disk images found.\n\nPlace .dsk or .do files in:\n" .. DISKS_DIR),
        })
        return
    end

    local menu
    menu = Menu:new{
        title = _("Apple IIe Games"),
        item_table = games,
        onMenuChoice = function(_, item)
            UIManager:close(menu)
            -- Small delay so the menu closes before we take over the screen
            UIManager:scheduleIn(0.1, function()
                self:launch(item.path)
            end)
        end,
        close_callback = function()
            UIManager:close(menu)
        end,
    }
    UIManager:show(menu)
end

function Apple2:launch(disk_path)
    -- Check that the binary exists
    local f = io.open(BINARY, "r")
    if not f then
        UIManager:show(InfoMessage:new{
            text = _("Apple IIe emulator not found.\nExpected: ") .. BINARY,
        })
        return
    end
    f:close()

    -- Suspend Kindle screensaver (KOReader already manages cvm)
    os.execute("lipc-set-prop com.lab126.powerd preventScreenSaver 1 2>/dev/null")
    os.execute("lipc-set-prop com.lab126.pillow disableEnablePillow disable 2>/dev/null")

    -- Release input devices so the emulator can read touch events.
    -- KOReader holds /dev/input/event* open and consumes all events.
    Device.input:close("/dev/input/event0")
    Device.input:close("/dev/input/event1")

    -- Launch the emulator (blocks until it exits).
    -- The emulator takes over /dev/fb0 and /dev/input/* directly.
    os.execute(BINARY .. " " .. ("%q"):format(disk_path))

    -- Reclaim input devices for KOReader
    Device.input:open("/dev/input/event0")
    Device.input:open("/dev/input/event1")

    -- Restore Kindle framework
    os.execute("lipc-set-prop com.lab126.pillow disableEnablePillow enable 2>/dev/null")
    os.execute("lipc-set-prop com.lab126.powerd preventScreenSaver 0 2>/dev/null")

    -- Restore KOReader display
    os.execute("eips -f -c 2>/dev/null")
    UIManager:forceRePaint()
end

return Apple2
