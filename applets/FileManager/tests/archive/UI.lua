-- Production archive modals, driven through the native keyboard matrices.
-- AS3000 exact DDRAM; Neo independent bitmaps and preserved cursor calls.
local uiStep, uiStable, uiPrevious = 1, 0, nil
local uiHeld, uiUntil = nil, 0
local capture = nil
local function Pixels()
    local bits = {}
    for y = 0, 63 do
        for x = 0, 263 do
            bits[#bits + 1] = lcd.black(x, y) and "1" or "0"
        end
    end
    return table.concat(bits)
end
local powerWarning = "Battery 99% left. Keep power on"
local recipes = {
    full = { { "Out of space! Delete archived files.", "Escape" } },
    cancel = { { "Install recovery?", "Escape", powerWarning } },
    compact = {
        { "Install recovery?", "Enter", powerWarning },
        { "recovery workspace", "Enter" },
        { "Compact applets and archive?", "Escape", powerWarning },
    },
    backup = {
        { "Back up selected file?", "Enter" },
    },
    browse = {
        { "Version 1", "Enter" },
        { "Replace RAM file?", "Escape" },
        { "Version 1", "Enter" },
        { "Replace RAM file?", "Enter" },
        { "Version 1", "D" },
        { "Delete archive copy?", "Escape" },
        { "Version 1", "D" },
        { "Delete archive copy?", "Enter" },
        { "No archived files", "Escape" },
    },
}
local function UIKey(name, value)
    if neo then
        Key(name, value)
        return
    end
    local k = ({ Escape = { 4, 0x80 }, Enter = { 9, 0x40 }, D = { 10, 4 } })[name]
    assert(k, "unknown UI key")
    for _, f in pairs(machine.ioport.ports[":COL." .. k[1]].fields) do
        if f.mask == k[2] then
            if value then
                f:set_value(1)
            else
                f:clear_value()
            end
            return
        end
    end
    error("missing UI key " .. name)
end
emu.register_frame_done(function()
    local ok, err = pcall(function()
        if not fixtureStarted then
            return
        end
        if uiHeld then
            if frame >= uiUntil then
                UIKey(uiHeld, false)
                uiHeld = nil
            end
            return
        end
        local screen = neo and Pixels() or Screen()
        uiStable = screen == uiPrevious and uiStable + 1 or 1
        uiPrevious = screen
        local step = recipes[uiRecipe][uiStep]
        if neo and capture then
            local code, stack = reserve + 1024, reserve + 2048
            if capture.phase == "hide" and cpu.state.CURPC.value == code + 2 then
                assert(mem:read_u8(0x48be) == 12, "cursor hidden after firmware return")
                capture.phase = "sample"
                capture.samples = {}
                capture.signature = nil
            elseif capture.phase == "sample" then
                local sig = lcd.refresh()
                assert(not capture.signature or capture.signature == sig, "unstable archive screen")
                capture.signature = sig
                capture.samples[#capture.samples + 1] = lcd.frame()
                if #capture.samples == 3 then
                    lcd.save(out .. "/ui-" .. uiStep .. ".lcd.json", capture.samples)
                    mem:write_u32(stack, code + 2)
                    mem:write_u32(stack + 4, capture.mode)
                    cpu.state.SP.value = stack
                    cpu.state.PC.value = code
                    capture.phase = "restore"
                end
            elseif capture.phase == "restore" and cpu.state.CURPC.value == code + 2 then
                assert(mem:read_u8(0x48be) == capture.mode, "cursor restored")
                for i, v in ipairs(capture.ram) do
                    mem:write_u8(code + i - 1, v)
                end
                for _, name in ipairs(registerNames) do
                    cpu.state[name].value = capture.reg[name]
                end
                capture = nil
                uiHeld = step[2]
                UIKey(uiHeld, true)
                uiUntil = frame + 3
                uiStep = uiStep + 1
            end
            return
        end
        local matches = step
            and (neo and screen == uiExpected[uiStep] or not neo and screen:find(step[1], 1, true))
        if matches and uiStable >= 3 then
            if neo then
                if cpu.state.PC.value ~= idle or cpu.state.SR.value & 0x700 ~= 0 then
                    return
                end
                assert(
                    mem:read_u16(0x5c72) < 264 and mem:read_u16(0x5c74) < 66,
                    "cursor geometry before hide"
                )
                local code, stack = reserve + 1024, reserve + 2048
                assert(cpu.state.SP.value > reserve + 3072, "capture overlaps foreground stack")
                capture = { reg = {}, ram = {}, mode = mem:read_u8(0x48be), phase = "hide" }
                for _, name in ipairs(registerNames) do
                    capture.reg[name] = cpu.state[name].value
                end
                if cpu.state.CURPC.value == 0x426756 then
                    capture.reg.PC = 0x426752
                end
                for a = code, reserve + 3071 do
                    capture.ram[#capture.ram + 1] = mem:read_u8(a)
                end
                mem:write_u16(code, 0xa018)
                mem:write_u16(code + 2, 0x60fe)
                mem:write_u32(stack, code + 2)
                mem:write_u32(stack + 4, 12)
                cpu.state.SR.value = 0x2700
                cpu.state.SP.value = stack
                cpu.state.PC.value = code
            else
                if step[3] then
                    assert(screen:find(step[3], 1, true), "missing flash power warning")
                end
                uiHeld = step[2]
                UIKey(uiHeld, true)
                uiUntil = frame + 3
                uiStep = uiStep + 1
            end
        end
        if fixtureFinished then
            assert(uiStep > #recipes[uiRecipe], "incomplete archive UI recipe")
        end
    end)
    if not ok then
        Save("failure", tostring(err))
        machine:exit()
    end
end)
