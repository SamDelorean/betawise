local displayStarted = false
local phase = "boot"
local code, stack = ramEnd - 0x2800, ramEnd - 0x100
local regs, ram, mode, done, samples, signature
local names = {
    "D0",
    "D1",
    "D2",
    "D3",
    "D4",
    "D5",
    "D6",
    "D7",
    "A0",
    "A1",
    "A2",
    "A3",
    "A4",
    "A5",
    "A6",
    "SP",
    "SR",
    "PC",
}
local function Call(address, args)
    mem:write_u32(stack, code + 2)
    for i, v in ipairs(args) do
        mem:write_u32(stack + i * 4, v)
    end
    cpu.state.SR.value = 0x2700
    cpu.state.SP.value = stack
    cpu.state.PC.value = address
end
local norWrites = 0
taps[#taps + 1] = mem:install_write_tap(
    0x400000,
    neo and 0x7fffff or 0x4fffff,
    "display-no-nor",
    function()
        if displayStarted then
            norWrites = norWrites + 1
        end
    end
)
emu.register_frame_done(function()
    local ok, err = pcall(function()
        if phase == "boot" then
            if
                stable < 20
                or not machine.natkeyboard.empty
                or cpu.state.PC.value ~= idle
                or mem:read_u16(initMarker) ~= 0x2675
            then
                return
            end
            displayStarted = true
            regs = {}
            ram = {}
            for _, name in ipairs(names) do
                regs[name] = cpu.state[name].value
            end
            for a = code, ramEnd - 1 do
                ram[#ram + 1] = mem:read_u8(a)
            end
            local f = assert(io.open(displayBinary, "rb"))
            local bytes = f:read("*a")
            f:close()
            assert(displayAddress + #bytes + 256 <= stack, "display code overlaps stack")
            for i = 1, #bytes do
                mem:write_u8(displayAddress + i - 1, bytes:byte(i))
            end
            mem:write_u16(code, 0xa018)
            mem:write_u16(code + 2, 0x60fe)
            if neo then
                assert(
                    mem:read_u16(0x5c72) < 264 and mem:read_u16(0x5c74) < 66,
                    "cursor geometry before hide"
                )
                mode = mem:read_u8(0x48be)
                Call(code, { 12 })
                phase = "hide"
            else
                done = 0
                Call(entry, { ramEnd, done, 2, 1 })
                phase = "display"
            end
        elseif phase == "hide" and cpu.state.CURPC.value == code + 2 then
            assert(mem:read_u8(0x48be) == 12, "firmware cursor hide returned")
            done = 0
            Call(entry, { ramEnd, done, 2, 1 })
            phase = "display"
        elseif phase == "display" and cpu.state.CURPC.value == code + 2 then
            assert(cpu.state.SR.value & 0x700 == 0x700, "display did not retain interrupt mask")
            samples = {}
            signature = nil
            phase = "sample"
        elseif phase == "sample" then
            local sig = Screen()
            assert(not signature or signature == sig, "display changed while stopped")
            signature = sig
            if neo then
                assert(mem:read_u8(0x48be) == 12, "cursor mode changed by RAM display")
                samples[#samples + 1] = lcd.frame()
            else
                samples[#samples + 1] = sig
            end
            if #samples < 3 then
                return
            end
            if neo then
                lcd.save(out .. "/display-" .. done .. ".lcd.json", samples)
            else
                local bar = "["
                    .. string.rep("#", done * 19)
                    .. string.rep(" ", 38 - done * 19)
                    .. "]"
                local lines = {
                    "Recovering files",
                    "Do not turn off or remove batteries",
                    "Apps restart; files are kept",
                    bar,
                }
                for i, text in ipairs(lines) do
                    lines[i] = text .. string.rep(" ", 40 - #text)
                end
                assert(sig == table.concat(lines, "\n"), "AS display DDRAM differs")
            end
            if done < 2 then
                done = done + 1
                Call(entry, { ramEnd, done, 2, 0 })
                phase = "display"
            elseif neo then
                Call(code, { mode })
                phase = "restore"
            else
                phase = "finish"
            end
        elseif phase == "restore" and cpu.state.CURPC.value == code + 2 then
            assert(mem:read_u8(0x48be) == mode, "original cursor mode restored")
            phase = "finish"
        elseif phase == "finish" then
            assert(norWrites == 0, "display issued NOR command")
            for i, v in ipairs(ram) do
                mem:write_u8(code + i - 1, v)
            end
            for _, name in ipairs(names) do
                cpu.state[name].value = regs[name]
            end
            Save("passed", "all display checks")
            machine:exit()
        end
    end)
    if not ok then
        Save("failure", tostring(err))
        machine:exit()
    end
end)
