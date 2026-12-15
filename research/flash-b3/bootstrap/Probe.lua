-- CPU/RAM/NOR assertions only. No screen or decoded-text claims.
local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local mem = cpu.spaces.program
local taps, events = {}, {}
local frame, boot, engine, writes = 0, false, false, 0
local cutRequested = false
local function Cut(name)
    if cutRequested then
        return
    end
    cutRequested = true
    -- Freeze guest execution in disposable RAM and end the process. A fresh
    -- MAME process resumes from persisted NOR only; CPU/RAM state is discarded.
    mem:write_u16(0x1f100, 0x60fe)
    cpu.state.PC.value = 0x1f100
    local f = assert(io.open(out .. "/cut", "w"))
    f:write(name)
    f:close()
    machine:exit()
end
local function Save(name, text)
    local f = assert(io.open(out .. "/" .. name, "w"))
    f:write(text)
    f:close()
end
local function Event(name)
    events[#events + 1] = name
    print("EVENT " .. name)
end
local function Key(name, pressed)
    if not neo then
        local mapping = {
            ["Right Shift"] = { 14, 0x40 },
            Comma = { 0, 0x40 },
            Period = { 2, 0x40 },
            Slash = { 3, 0x80 },
            E = { 10, 8 },
            R = { 13, 8 },
            N = { 15, 0x80 },
            I = { 0, 8 },
        }
        local k = assert(mapping[name], name)
        for _, f in pairs(machine.ioport.ports[":COL." .. k[1]].fields) do
            if f.mask == k[2] then
                if pressed then
                    f:set_value(1)
                else
                    f:clear_value()
                end
                return
            end
        end
        error("AS3000 matrix key " .. name)
    end
    for _, port in pairs(machine.ioport.ports) do
        if port then
            for _, field in pairs(port.fields) do
                if field.name == name or field.name:sub(1, #name + 2) == name .. " [" then
                    if pressed then
                        field:set_value(1)
                    else
                        field:clear_value()
                    end
                    return
                end
            end
        end
    end
    error("missing key " .. name)
end
local function Fail(err)
    Save("failure", tostring(err) .. " PC=" .. string.format("%08X", cpu.state.PC.value))
    print("FAIL " .. tostring(err))
    machine:exit()
end
taps[#taps + 1] = mem:install_write_tap(0x1f010, 0x1f013, "bootstrap-executed", function()
    local pc = cpu.state.PC.value
    if pc >= stub and pc < hook and not boot then
        boot = true
        Event("bootstrap")
    end
end)
taps[#taps + 1] = mem:install_write_tap(
    0x1f000,
    0x1f003,
    "capsule-progress",
    function(offset, data, mask)
        local pc = cpu.state.PC.value
        if pc >= 0x20000 and pc < 0x22000 then
            engine = true
            if offset == 0x1f002 then
                Event(string.format("progress-%04X", data))
                if cutMode == "live-commit-cut" and data == 4 then
                    Cut("verified-before-commit")
                end
            end
        end
    end
)
taps[#taps + 1] = mem:install_write_tap(
    0x1f004,
    0x1f007,
    "program-cutpoint",
    function(offset, data, mask)
        if cutMode == "live-program-cut" and offset == 0x1f006 and data >= 4096 then
            Cut("program-prefix")
        end
    end
)
taps[#taps + 1] = mem:install_write_tap(
    0x400000,
    flashEnd - 1,
    "capsule-flash-commands",
    function(offset, data, mask)
        local pc = cpu.state.PC.value
        if pc >= 0x20000 and pc < 0x22000 then
            local ok, err = pcall(function()
                assert(
                    cpu.state.SR.value & 0x700 == 0x700,
                    "flash command with unmasked interrupts"
                )
                assert(
                    offset == 0x400000
                        or offset == 0x400aaa
                        or offset == 0x400554
                        or (offset >= target and offset < target + length)
                        or (offset >= journal + 44 and offset < journal + 48),
                    "write outside recovery ownership"
                )
                writes = writes + 1
                if
                    cutMode == "live-erase-cut"
                    and offset == target
                    and (data & 255) == (neo and 0x30 or 0xd0)
                then
                    Cut("erase-issued")
                end
            end)
            if not ok then
                Fail(err)
            end
        end
    end
)
-- This observer is written by an executed bootstrap instruction, not inferred
-- from a ROM prefetch read tap.
-- Neo's current board model leaves the SmallROM cable-probe input
-- disconnected. This explicit fixture supplies PF1 only when the USB peer
-- has actually attached VBUS, and only while PF1 is configured as an input.
-- It does not replace detection return values, branches, packets or flash.
local usbPowered, pfDirection = false, 0xff
if neo and updater then
    taps[#taps + 1] = mem:install_write_tap(
        0xfffff408,
        0xfffff409,
        "PF-direction",
        function(offset, data, mask)
            if mask & 0xff00 ~= 0 then
                pfDirection = (data >> 8) & 0xff
            end
        end
    )
    taps[#taps + 1] = mem:install_read_tap(
        0x200000c,
        0x200000d,
        "fixture-physical-VBUSSTAT",
        function(offset, data, mask)
            if usbPowered then
                return data | 0x100
            end
        end
    )
    taps[#taps + 1] = mem:install_read_tap(
        0xfffff428,
        0xfffff429,
        "fixture-PG7-computer",
        function(offset, data, mask)
            if usbPowered and mask & 0xff ~= 0 then
                return data & 0xff7f
            end
        end
    )
    taps[#taps + 1] = mem:install_read_tap(
        0xfffff448,
        0xfffff449,
        "fixture-PK1-computer",
        function(offset, data, mask)
            if usbPowered and mask & 0xff ~= 0 then
                return data & 0xfffd
            end
        end
    )
    taps[#taps + 1] = mem:install_read_tap(
        0xfffff408,
        0xfffff409,
        "fixture-PF1-cable-sense",
        function(offset, data, mask)
            if usbPowered and pfDirection & 2 == 0 and mask & 0xff ~= 0 then
                return data | 2
            end
        end
    )
end
local password, readyIndex, releaseIndex, heldPassword = false, -1, -1, nil
local chord = { "Right Shift", "Comma", "Period", "Slash" }
if manual then
    for _, name in ipairs(chord) do
        Key(name, true)
    end
    local passwordEntry = neo and 0x4013c0 or 0x400b5a
    local waitAny = neo and 0x4013fc or 0x400b96
    local waitRelease = neo and 0x4013f6 or 0x400b90
    taps[#taps + 1] = mem:install_read_tap(
        passwordEntry,
        passwordEntry + 1,
        "password-entry",
        function() end
    )
    -- Sample inside the actual key-scan call, using its return address. A
    -- read tap on the following JSR alone can be speculative 68000 prefetch.
    local scan = neo and 0x400772 or 0x400632
    taps[#taps + 1] = mem:install_read_tap(scan, scan + 1, "password-scan-call", function()
        local sp = cpu.state.SP.value
        local ret = mem:read_u32(sp + (neo and 8 or 0))
        local index = neo and mem:read_u32(sp + 4) or cpu.state.D7.value
        if ret == waitAny + 2 then
            password = true
            readyIndex = index
        end
        if ret == waitRelease + 2 then
            password = true
            releaseIndex = index
        end
    end)
end
local updaterAddress = neo and 0x401730 or 0x402120
local updaterSeen = false
taps[#taps + 1] = mem:install_write_tap(
    0xfffff900,
    0xfffff901,
    "vendor-updater-executed",
    function()
        local pc = cpu.state.PC.value
        if pc >= updaterAddress and pc < updaterAddress + 0x28 and updater and not updaterSeen then
            updaterSeen = true
            Event("vendor-updater")
            Save("updater-entry", "ready")
        end
    end
)
local function Exists(name)
    local f = io.open(out .. "/" .. name, "rb")
    if f then
        f:close()
        return true
    end
    return false
end
local bootStep, keyRelease, previous, stable, firstSignature = 0, nil, nil, 0, nil
local lcd = neo and dofile(lcdModule) or nil
local function Screen()
    if neo then
        return lcd.refresh()
    end
    local rows = {}
    for _, tag in ipairs({ ":ks0066_0", ":ks0066_1" }) do
        local ddram = emu.item(machine.devices[tag].items["0/m_ddram"])
        for _, offset in ipairs({ 0, 0x40 }) do
            rows[#rows + 1] = ddram:read_block(offset, 40):gsub(".", function(c)
                return ({ [0] = "g", [1] = "y", [2] = "p", [3] = "q" })[c:byte()] or c
            end)
        end
    end
    return table.concat(rows, "\n")
end
local NativeLaunch
emu.register_frame_done(function()
    frame = frame + 1
    if manual and not neo and frame == 1 then
        machine:soft_reset()
        return
    end
    assert(#taps >= 3) -- retain tap userdata for the entire run, including CRC loops
    local ok, err = pcall(function()
        if keyRelease and frame >= keyRelease[2] then
            Key(keyRelease[1], false)
            keyRelease = nil
        end
        local signature = Screen()
        stable = signature == previous and stable + 1 or 1
        previous = signature
        if updater then
            if not usbCase and updaterSeen then
                assert(
                    (boot or manual) and not engine and writes == 0,
                    "unsafe record was executed"
                )
                Save("passed", "invalid transaction refused before native scan")
                machine:exit()
            end
            usbPowered = Exists("usb-powered")
            if
                neo
                and Exists("bus-reset")
                and mem:read_u16(0x2000014) > 1
                and mem:read_u16(0x2000018) & 1 == 0
            then
                Save("bus-reset-serviced", "ready")
            end
            if manual and password then
                for _, name in ipairs(chord) do
                    Key(name, false)
                end
                if heldPassword and (releaseIndex > heldPassword[2] or updaterSeen) then
                    Key(heldPassword[1], false)
                    heldPassword = nil
                end
                if
                    not updaterSeen
                    and not heldPassword
                    and readyIndex >= 0
                    and readyIndex < 5
                    and readyIndex >= releaseIndex
                then
                    local letter = ({ "E", "R", "N", "I", "E" })[readyIndex + 1]
                    Key(letter, true)
                    heldPassword = { letter, readyIndex }
                end
            end
            if Exists("verify-vendor") and not Exists("vendor-verified") then
                local f = assert(io.open(out .. "/verify-vendor", "rb"))
                local payload = f:read("*a")
                f:close()
                for i = 1, #payload do
                    assert(
                        mem:read_u8(journal + i - 1) == payload:byte(i),
                        "native vendor flash readback"
                    )
                end
                Save("vendor-verified", "passed")
            end
            if Exists("vendor-complete") then
                Save("passed", "vendor updater USB dialogue passed")
                machine:exit()
            end
            if Exists("vendor-restart") then
                updater = false
                recovery = false
            end
        elseif not neo and stable >= 3 and machine.natkeyboard.empty then
            if
                signature:lower():find("data", 1, true) or signature
                    :lower()
                    :find("battery", 1, true)
            then
                if bootStep == 0 then
                    machine.natkeyboard:post("y")
                    bootStep = 1
                end
            elseif
                signature:lower():find("enter key to restart", 1, true)
                or signature:find("File Manager", 1, true)
            then
                if bootStep >= 1 and bootStep < 3 then
                    machine.natkeyboard:post("\r")
                    bootStep = 2
                end
            end
        elseif
            neo
            and not keyRelease
            and bootStep < 2
            and stable >= 3
            and (
                cpu.state.PC.value == idle
                or (cpu.state.PC.value >= 0x423000 and cpu.state.PC.value < 0x424000)
            )
        then
            if bootStep == 0 then
                firstSignature = signature
                Key("Y", true)
                keyRelease = { "Y", frame + 3 }
                bootStep = 1
            elseif signature ~= firstSignature then
                Key("Enter", true)
                keyRelease = { "Enter", frame + 3 }
                bootStep = 2
            end
        end
        if not neo and stable == 3 then
            print("LCD " .. signature:gsub("\n", " | "))
        end
        if frame % 120 == 0 then
            print(
                string.format(
                    "STATE frame=%d PC=%08X init=%04X dir=%08X/%08X step=%d",
                    frame,
                    cpu.state.PC.value,
                    mem:read_u16(initMarker),
                    mem:read_u32(directory + 4),
                    mem:read_u32(directory + 8),
                    bootStep
                )
            )
        end
        local first, second = mem:read_u32(directory + 4), mem:read_u32(directory + 8)
        if
            not updater
            and first == target
            and second == nextApplet
            and mem:read_u16(initMarker) == 0x2675
        then
            if NativeLaunch then
                if not nativeLaunched then
                    NativeLaunch()
                end
                return
            end
            assert(boot, "SmallROM bootstrap was not executed")
            assert(engine == recovery, "capsule execution expectation")
            if recovery then
                assert(writes > 0, "no native NOR commands")
            end
            Save(
                "passed",
                string.format("boot=true engine=%s writes=%d\n", tostring(engine), writes)
            )
            print("PASS native registration after bootstrap")
            machine:exit()
        end
        if frame > (updater and 36000 or 3600) then
            error("bounded boot deadline")
        end
    end)
    if not ok then
        Fail(err)
    end
end)
