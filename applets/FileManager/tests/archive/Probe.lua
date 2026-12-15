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
local timings = {}
taps[#taps + 1] = mem:install_read_tap(
    codecEntry,
    codecEntry + 1,
    "low-stack-codec-entry",
    function()
        if lowStack and fixtureStarted then
            fault = "low-stack backup entered compression"
        end
    end
)
taps[#taps + 1] = mem:install_write_tap(
    reserve + 32,
    reserve + 35,
    "archive-codec-time",
    function(a, data, mask)
        if a ~= reserve + 34 then
            return
        end
        local word = data & 65535
        if word == 0x5931 then
            timings.verify = machine.time:as_double()
        end
        if word == 0x5932 and timings.verify then
            timings.verify = machine.time:as_double() - timings.verify
        end
        if word == 0x4431 then
            timings.decode = machine.time:as_double()
        end
        if word == 0x4432 and timings.decode then
            timings.decode = machine.time:as_double() - timings.decode
        end
    end
)
local function RestoreFixture()
    if not fixtureStarted or fixtureFinished or mem:read_u32(reserve + 64) ~= 0x54455354 then
        return
    end
    local status = mem:read_u32(reserve + 4)
    if timings.decode and timings.verify then
        print(
            string.format(
                "CODEC kind=%d stored=%d decoded=131072 decode_seconds=%.6f verify_seconds=%.6f",
                mem:read_u32(reserve + 36),
                mem:read_u32(reserve + 40),
                timings.decode,
                timings.verify
            )
        )
        Save(
            "codec-time.json",
            string.format(
                '{"kind":%d,"stored":%d,"decoded":131072,"decodeSeconds":%.9f,"verifySeconds":%.9f}',
                mem:read_u32(reserve + 36),
                mem:read_u32(reserve + 40),
                timings.decode,
                timings.verify
            )
        )
    end
    for i = 1, #savedStack do
        mem:write_u8(reserve + i - 1, savedStack[i])
    end
    for _, name in ipairs(registerNames) do
        cpu.state[name].value = savedRegisters[name]
    end
    fixtureFinished = true
    assert(not fault, fault)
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
            and not (a >= receiptBegin and a < receiptBegin + 32)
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
