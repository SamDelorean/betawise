-- Observe the executed native startup scanner; no screen assertions.
local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local mem = cpu.spaces.program
local taps = {}
local frame = 0
local forbiddenReads = 0
if forbidden ~= 0 then
    taps[#taps + 1] = mem:install_read_tap(
        forbidden,
        forbidden + 0x87,
        "closed-gate-tail",
        function()
            if
                mem:read_u32(gateEnd - 4) ~= 0xcafefeed
                and mem:read_u32(gateEnd - 6) ~= 0xcafefeed
            then
                forbiddenReads = forbiddenReads + 1
            end
        end
    )
end
local function Save(name, s)
    local f = assert(io.open(out .. "/" .. name, "w"))
    f:write(s)
    f:close()
end
local scanStart, scanEnd
if timing then
    local address = neo and 0x4130fc or 0x4c3038
    taps[#taps + 1] = mem:install_read_tap(address, address + 1, "scanner-time-start", function()
        if not scanStart then
            scanStart = machine.time:as_double()
        end
    end)
    local ending = neo and 0x41330a or 0x4c3246
    taps[#taps + 1] = mem:install_read_tap(ending, ending + 1, "scanner-time-end", function()
        if scanStart and not scanEnd then
            scanEnd = machine.time:as_double()
        end
    end)
end
local writes, cutDone, tapError = 0, false, nil
if repair then
    taps[#taps + 1] = mem:install_write_tap(
        0x400000,
        neo and 0x7fffff or 0x4fffff,
        "gate-repair-flash",
        function(address, data, mask)
            local pc = cpu.state.PC.value
            if pc >= 0x400000 or pc < 0x10000 then
                return
            end
            if cpu.state.SR.value & 0x700 ~= 0x700 then
                tapError = "unmasked flash operation"
            end
            if
                not (
                    address == 0x400000
                    or address == 0x400aaa
                    or address == 0x400554
                    or address == sector
                    or (address >= gateEnd - 4 and address < gateEnd)
                )
            then
                tapError = "out-of-range flash command"
            end
            writes = writes + 1
            local stop = (
                cut == "erase"
                and address == sector
                and data & 255 == (neo and 0x30 or 0xd0)
            )
                or (cut == "program" and address >= gateEnd - 4 and neo and data == 0xcafe)
            -- The x8 command data is replicated across both bus lanes by MAME.
            if cut == "program" and not neo and address == gateEnd - 4 and data & 255 == 0xca then
                stop = true
            end
            if stop and not cutDone then
                cutDone = true
                Save("cut", "executed NOR command")
                mem:write_u16(0x1f100, 0x60fe)
                cpu.state.PC.value = 0x1f100
                machine:exit()
            end
        end
    )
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
            A = { 12, 4 },
            Enter = { 9, 0x40 },
            Escape = { 4, 0x80 },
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
-- Individual probes override these callbacks after defining their local state.
local function OnRegistered(found)
    Save(
        "passed",
        "registered="
            .. #found
            .. " tail-reads="
            .. forbiddenReads
            .. " writes="
            .. writes
            .. (timing and string.format(" scan_seconds=%.9f", scanEnd - scanStart) or "")
    )
    machine:exit()
end

local function RegistrationReady()
    return mem:read_u32(0x1f000) == 0x41524348
end

local function DriveKeyboard()
    return true
end

local frameLimit = 3600
local checkCanary = true

local BeforeFrame, AfterFrame

-- INSERT NATIVE PROBE
emu.register_frame_done(function()
    frame = frame + 1
    local ok, err = pcall(function()
        if BeforeFrame and BeforeFrame() then
            return
        end
        assert(taps)
        assert(not tapError, tapError)
        if checkCanary and resume and frame == 1 then
            assert(mem:read_u32(0x1e000) == 0x52414d21, "SRAM canary lost across interruption")
        end
        if keyRelease and frame >= keyRelease[2] then
            Key(keyRelease[1], false)
            keyRelease = nil
        end
        local signature = Screen()
        stable = signature == previous and stable + 1 or 1
        previous = signature
        if DriveKeyboard() and not neo and stable >= 3 and machine.natkeyboard.empty then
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
                or signature:find("Archive example", 1, true)
            then
                if bootStep < 3 and (bootStep >= 1 or resume) then
                    machine.natkeyboard:post("\r")
                    bootStep = 2
                end
            end
        elseif
            DriveKeyboard()
            and neo
            and not keyRelease
            and bootStep < 2
            and stable >= 3
            and (
                cpu.state.PC.value == idle
                or (cpu.state.PC.value >= 0x423000 and cpu.state.PC.value < 0x424000)
            )
        then
            if resume then
                Key("Enter", true)
                keyRelease = { "Enter", frame + 3 }
                bootStep = 2
            elseif bootStep == 0 then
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
        if
            RegistrationReady()
            or (
                repair
                and mem:read_u32(0x1f000) == 0x47410003
                and mem:read_u16(initMarker) == 0x2675
            )
        then
            local found = {}
            for i = 1, 31 do
                local a = mem:read_u32(directory + i * 4)
                if a ~= 0 then
                    found[#found + 1] = a
                end
            end
            assert(#found == #expected, "directory count " .. #found .. " expected " .. #expected)
            for i, a in ipairs(expected) do
                assert(found[i] == a, "directory address mismatch")
            end
            assert(forbiddenReads == 0, "scanner crossed closed gate")
            if repair then
                assert(writes > 0, "RAM worker issued no NOR commands")
                assert(mem:read_u32(0x1e000) == 0x52414d21, "RAM canary changed during recovery")
                assert(mem:read_u16(initMarker - 2) == 0x0d89, "full initialization marker changed")
            end
            if timing then
                assert(scanStart and scanEnd, "missing scanner timing")
                print(string.format("SCAN seconds=%.9f", scanEnd - scanStart))
            end
            OnRegistered(found)
        end
        if frame > frameLimit then
            error(
                string.format(
                    "deadline PC=%08X marker=%08X init=%04X dir=%08X screen=%s",
                    cpu.state.PC.value,
                    mem:read_u32(0x1f000),
                    mem:read_u16(initMarker),
                    mem:read_u32(directory + 4),
                    signature
                )
            )
        end
    end)
    if AfterFrame then
        AfterFrame()
    end
    if not ok then
        print("FAIL " .. tostring(err))
        Save("failure", tostring(err))
        machine:exit()
    end
end)
