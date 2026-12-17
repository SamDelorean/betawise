local fixtureStarted = false
local fixtureFinished = false
local savedRegisters, savedStack = nil, nil
local helper = reserve + 256
local registerNames = {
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
local fault = nil

-- The preceding RTS can prefetch the first word. Require execution in the
-- codec prologue and verify this tap on a normal backup as a positive control.
local codecEntered = false
taps[#taps + 1] = mem:install_read_tap(
    codecEntry,
    codecEntry + 11,
    "low-stack-codec-entry",
    function()
        local pc = cpu.state.CURPC.value
        if fixtureStarted and pc >= codecEntry and pc < codecEntry + 12 then
            codecEntered = true
            if lowStack then
                fault = "low-stack backup entered compression"
            end
        end
    end
)
-- Count from physical RAM top, including caller, firmware and interrupt
-- frames. Leave the mailbox/helper and the active frame untouched.
local labels = {"backup", "restore", "replace", "ui-backup", "ui-browse","gzip"}
local canary = 0xa55ac33c
local bottom = reserve + 512
local limit
taps[#taps+1] = mem:install_write_tap(reserve+48, reserve+51, "archive-stack", function(a, data)
    if not fixtureStarted or fixtureFinished or a ~= reserve+50 then return end
    if data < 1 or data > 12 then return end
    if data % 2 == 1 then
        limit = (cpu.state.SP.value-16) & ~3
        for addr = bottom, limit-4, 4 do mem:write_u32(addr, canary) end
    elseif limit then
        local low = bottom
        while low < limit and mem:read_u32(low) == canary do low=low+4 end
        print(string.format("ARCHIVE-STACK %s peak=%d free=%d",labels[data//2],ramEnd-low,low-reserve))
        if low < reserve+768 then fault = "archive stack reserve exhausted" end
        limit=nil
    end
end)
local function RestoreFixture()
    if not fixtureStarted or fixtureFinished or mem:read_u32(reserve + 64) ~= 0x54455354 then
        return
    end
    local status = mem:read_u32(reserve + 4)
    for i = 1, #savedStack do
        mem:write_u8(reserve + i - 1, savedStack[i])
    end
    for _, name in ipairs(registerNames) do
        cpu.state[name].value = savedRegisters[name]
    end
    fixtureFinished = true
    assert(not fault, fault)
    if requestMessage == 0xf0 and status == 0 then
        assert(codecEntered, "ordinary backup did not enter the codec")
    end
    assert(status == 0, "archive status=" .. string.format("%08x", status))
end
taps[#taps + 1] = mem:install_write_tap(
    0x400000,
    flashEnd - 1,
    "private-archive-flash",
    function(a, data, mask)
        if not fixtureStarted then
            return
        end
        if lowStack then
            fault = "low-stack backup issued a flash command"
        end
        local pc = cpu.state.PC.value
        if pc < reserve or pc >= ramEnd then
            fault = "flash command outside RAM worker"
        end
        if cpu.state.SR.value & 0x700 ~= 0x700 then
            fault = "unmasked flash command"
        end
        local command = false
        for _, v in ipairs({ 0x400000, 0x400aaa, 0x400554, 0x4002aa, 0x400054, 0x4000aa }) do
            if a == v then
                command = true
            end
        end
        local installer = a >= bootstrap and a < smallEnd
            or a >= hookOperand and a < hookOperand + 4
        if
            not command
            and not installer
            and not (a >= recordStart and a < recordEnd)
        then
            fault = string.format("unowned flash write %x", a)
        end
        if cutAddress ~= 0 and a == (cutAddress & 0xfffffe) and data & 255 == cutValue then
            Save("cut", "native " .. cutName .. " command boundary")
            mem:write_u16(helper, 0x60fe)
            cpu.state.PC.value = helper
            machine:exit()
        end
    end
)
emu.register_frame_done(function()
    local ok, err = pcall(function()
        if verifyOnly then
            fixtureFinished = mem:read_u16(initMarker) == 0x2675 and cpu.state.PC.value == idle
            return
        end
        if
            not fixtureStarted
            and (requestMessage ~= 0xf2 or (stable >= 20 and machine.natkeyboard.empty))
            and mem:read_u16(initMarker) == 0x2675
            and cpu.state.PC.value == idle
            and cpu.state.SR.value & 0x700 == 0
        then
            SupplyBattery()
            fixtureStarted = true
            savedRegisters = {}
            savedStack = {}
            for _, name in ipairs(registerNames) do
                savedRegisters[name] = cpu.state[name].value
            end
            for a = reserve, ramEnd - 1 do
                savedStack[#savedStack + 1] = mem:read_u8(a)
            end
            local result = reserve + 80
            local words = {
                0x4879,
                result >> 16,
                result & 65535,
                0x4878,
                requestParam,
                0x4878,
                requestMessage,
                0x4878,
                1,
                0x6100,
                18,
                0x4fef,
                16,
                0x23fc,
                0x5445,
                0x5354,
                (reserve + 64) >> 16,
                (reserve + 64) & 65535,
                0x60fe,
                0xa244,
            }
            for i, word in ipairs(words) do
                mem:write_u16(helper + (i - 1) * 2, word)
            end
            mem:write_u32(reserve + 64, 0)
            cpu.state.SP.value = lowStack and reserve + 0x1700 or ramEnd - 256
            cpu.state.PC.value = helper
        end
        RestoreFixture()
    end)
    if not ok then
        Save("failure", tostring(err))
        machine:exit()
    end
end)
