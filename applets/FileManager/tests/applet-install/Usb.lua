-- Real FileManager, foreground keys and controller packets; no replaced calls.
local started = false
local reconnect
local phase = "boot"
local held, untilFrame, after
local function Press(name, nextPhase)
    Key(name, true)
    held = name
    untilFrame = frame + 3
    after = nextPhase
    phase = "release"
end
local function Exists(n)
    local f = io.open(out .. "/" .. n)
    if f then
        f:close()
        return true
    end
    return false
end
local function Base()
    for i = 1, 31 do
        local h = mem:read_u32(directory + i * 4)
        if h >= 0x408000 and h < flashEnd and mem:read_u16(h + 20) == 0xa1f1 then
            local b = mem:read_u32((neo and 0x355e or 0x34ce) + i * 4)
            if b > 0x400 and b < ramEnd - 0x2800 then
                return b, h
            end
        end
    end
end
local function Active()
    local b, h = Base()
    return b and mem:read_u8(b + (activeOffset & 0x7fffffff)) == 1, b, h
end
local resetSequence, resetBaseline = 0, 0
local noticeNames =
    { "Enable applet installation?", "Install recovery?", "recovery workspace" }
local function MatchNotice(n)
    if neo then
        local bits = {}
        for y = 0, 63 do
            for x = 0, 263 do
                bits[#bits + 1] = lcd.black(x, y) and "1" or "0"
            end
        end
        local matched = table.concat(bits) == noticeExpected[n]
        if matched then
            assert(mem:read_u8(0x48be) == 12, "native dialog cursor hidden")
            assert(
                mem:read_u16(0x5c72) < 264 and mem:read_u16(0x5c74) < 66,
                "native dialog cursor geometry"
            )
        end
        return matched
    end
    return Screen():find(noticeNames[n], 1, true) ~= nil
end
emu.register_frame_done(function()
    local ok, err = pcall(function()
        if frame % 600 == 0 then
            local a, b, h = Active()
            if not neo then
                Save("menu", Screen())
            end
            Save(
                "debug",
                string.format(
                    "%s PC=%x init=%x base=%x header=%x active=%s",
                    phase,
                    cpu.state.PC.value,
                    mem:read_u16(initMarker),
                    b or 0,
                    h or 0,
                    tostring(a)
                )
            )
        end
        assert(frame < 72000, "USB installation deadline " .. phase)
        local active, b, h = Active()
        if active and b and mem:read_u32(b + (errorOffset & 0x7fffffff)) ~= 0 then
            Save(
                "install-error",
                string.format("%08x", mem:read_u32(b + (errorOffset & 0x7fffffff)))
            )
        end
        if phase == "release" then
            if frame >= untilFrame then
                Key(held, false)
                held = nil
                phase = after
            end
            return
        end
        if phase == "boot" and active and stable >= 3 then
            SupplyBattery()
            started = true
            Save("ready", "native USB foreground")
            phase = "running"
        elseif
            phase == "boot"
            and neo
            and bootStep >= 2
            and stable >= 3
            and cpu.state.PC.value == idle
        then
            Press("Applets", "launch-home")
        elseif phase == "launch-home" and stable >= 3 and cpu.state.PC.value == idle then
            Press("Home", "launch-enter")
        elseif phase == "launch-enter" and stable >= 3 and cpu.state.PC.value == idle then
            Press("Enter", "boot")
        elseif phase == "running" then
            if Exists("cancel") and not Exists("cancelled") then
                Press("A", "cancel-notice")
            elseif Exists("enable") and not Exists("enabled") then
                Press("A", "enable-notice")
            elseif Exists("finish") then
                assert(active, "USB not restored after activation")
                Save(
                    "passed",
                    "native opt-in, direct USB applet installation, restart and reconnect"
                )
                machine:exit()
            end
        elseif phase == "cancel-notice" and stable >= 3 and MatchNotice(1) then
            Press("Escape", "cancelled")
        elseif phase == "cancelled" and active and stable >= 3 then
            local file = assert(io.open(out .. "/cancelled-flash.bin", "wb"))
            for a = 0x400000, flashEnd - 1, 256 do
                local bytes = {}
                for i = 0, 255 do
                    bytes[#bytes + 1] = mem:read_u8(a + i)
                end
                file:write(string.char(table.unpack(bytes)))
            end
            file:close()
            Save("cancelled", "no write consent")
            phase = "running"
        elseif phase == "reenable" and stable >= 3 and MatchNotice(1) then
            Press("Enter", "reconnected")
        elseif phase == "reconnected" and active and stable >= 3 then
            Save("activated-" .. reconnect, "native INIT complete, new USB opt-in")
            phase = "running"
        elseif phase == "enable-notice" and stable >= 3 and MatchNotice(1) then
            Press("Enter", Exists("setup-done") and "enabled" or "setup")
        elseif phase == "setup" and stable >= 3 and MatchNotice(2) then
            Press("Enter", "workspace")
        elseif phase == "workspace" and stable >= 3 and MatchNotice(3) then
            Press("Enter", "enabled")
        elseif phase == "enabled" and active and stable >= 3 then
            Save("setup-done", "recovery installed")
            Save("enabled", "app mode")
            phase = "running"
        end
        if active and Exists("reset-sequence") then
            local f = assert(io.open(out .. "/reset-sequence"))
            local sequence = tonumber(f:read("*a"))
            f:close()
            if sequence ~= resetSequence then
                resetSequence = sequence
                resetBaseline = mem:read_u32(b + (statsOffset & 0x7fffffff) + 8)
                Save("reset-armed-" .. sequence, "guest baseline armed")
            end
            if mem:read_u32(b + (statsOffset & 0x7fffffff) + 8) > resetBaseline then
                Save("reset-observed-" .. sequence, "guest processed bus reset")
            end
        end
        -- A verified upload must leave foreground, perform native INIT and return to
        -- USB only after the host consumed its successful response. Observe the real
        -- descriptor retirement and changed directory rather than a fixed delay.
        if phase == "running" and Exists("activation-expected") then
            local f = assert(io.open(out .. "/activation-expected"))
            local text = f:read("*a")
            f:close()
            local wanted, expected = text:match("^(%d+) (%d+)$")
            wanted, expected = tonumber(wanted), tonumber(expected)
            if
                not active
                and h ~= initialHeader
                and mem:read_u16(initMarker) == 0x2675
                and stable >= 3
                and not Exists("activated-" .. wanted)
            then
                -- The normal startup preference survives activation. Reopen
                -- File Manager through the native menu if it isn't selected.
                if not neo and Screen():find("File Manager", 1, true) then
                    Press("Enter", "running")
                elseif neo and cpu.state.PC.value == idle then
                    Press("Applets", "launch-home")
                end
            elseif active and h ~= initialHeader and not Exists("activated-" .. wanted) then
                if mem:read_u32((initialHeader + 383) & ~127) == 0xffffffff then
                    local found = false
                    for i = 1, 31 do
                        local a = mem:read_u32(directory + i * 4)
                        if a == expected and mem:read_u16(a + 20) == wanted then
                            found = true
                        end
                    end
                    if found then
                        SupplyBattery()
                        reconnect = wanted
                        Press("A", "reenable")
                    end
                end
            end
        end
    end)
    if not ok then
        Save("failure", tostring(err))
        machine:exit()
    end
end)
