-- Actual normal-app publisher -> RAM trampoline -> installed SmallROM hook.
local started, finished = false, false
local phase = "boot"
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
local regs, stackCopy
local function Request(message, param)
    regs = {}
    stackCopy = {}
    for _, name in ipairs(registerNames) do
        regs[name] = cpu.state[name].value
    end
    for a = reserve, ramEnd - 1 do
        stackCopy[#stackCopy + 1] = mem:read_u8(a)
    end
    local words = {
        0x4879,
        (reserve + 80) >> 16,
        (reserve + 80) & 65535,
        0x4878,
        param,
        0x4878,
        message,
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
    for i, w in ipairs(words) do
        mem:write_u16(helper + (i - 1) * 2, w)
    end
    mem:write_u32(reserve + 64, 0)
    cpu.state.SP.value = ramEnd - 256
    cpu.state.PC.value = helper
end
local function Return()
    if mem:read_u32(reserve + 64) ~= 0x54455354 then
        return false
    end
    local status = mem:read_u32(reserve + 4)
    local detail = ""
    for _, i in ipairs({ 11, 12, 13, 14, 15, 21, 22 }) do
        detail = detail .. string.format(" m%d=%x", i, mem:read_u32(reserve + i * 4))
    end
    for i, v in ipairs(stackCopy) do
        mem:write_u8(reserve + i - 1, v)
    end
    for _, name in ipairs(registerNames) do
        cpu.state[name].value = regs[name]
    end
    assert(status == 0, "compaction applet status=" .. string.format("%08x", status) .. detail)
    return true
end
local fault = nil
local writes = 0
local receiptBegin = bank0 + unit - 8192
local capsuleEnd = nil
local tap = mem:install_write_tap(
    0x400000,
    flashEnd - 1,
    "compaction-ownership",
    function(a, data, mask)
        if not started then
            return
        end
        writes = writes + 1
        local pc = cpu.state.PC.value
        local vendor = pc >= 0x400
            and pc < 0x800
            and cpu.state.SR.value & 0x700 == 0x700
            and (
                data == 0xaaaa
                or data == 0x5555
                or data == 0x9898
                or data == 0xf0f0
                or data == 0xffff
                or data == 0x9090
            )
        if not vendor and (pc < reserve or pc >= ramEnd or cpu.state.SR.value & 0x700 ~= 0x700) then
            fault = fault
                or string.format(
                    "NOR command outside masked RAM pc=%x a=%x data=%x mask=%x sr=%x",
                    pc,
                    a,
                    data,
                    mask,
                    cpu.state.SR.value
                )
        end
        local image = bank1 + 0x88
        local address, value = nil, nil
        if cutName == "plan-body" then
            address = image + 32
            value = neo and 0x40 or 0
        end
        if cutName == "capsule" then
            address = image + mem:read_u32(image + 160)
            value = nil
        end
        if cutName == "commit" then
            address = image + 20
            value = neo and 0x4f or 0x43
        end
        if cutName == "scratch-erase" then
            address = scratch
            value = neo and 0x30 or 0xd0
        end
        if cutName == "scratch-data" then
            address = scratch + 140
            value = nil
        end
        if cutName == "prepared" then
            address = image + 216 + 20
            value = 0
        end
        if cutName == "target-erase" then
            address = poolBegin
            value = neo and 0x30 or 0xd0
        end
        if cutName == "target-data" then
            address = poolBegin + 140
            value = nil
        end
        if cutName == "applied" then
            address = image + 216 + 24
            value = 0
        end
        if cutName == "done" then
            address = image + 24
            value = 0
        end
        if cutName == "handoff" then
            address = image + 28
            value = neo and 0xff or 0x7f
        end
        if address == a and (value == nil or data & 255 == value) then
            Save("cut", cutName)
            mem:write_u16(helper, 0x60fe)
            cpu.state.PC.value = helper
            machine:exit()
        end
        local command = a == 0x400000
            or a == 0x400aaa
            or a == 0x400554
            or a == 0x4002aa
            or a == 0x400054
            or a == 0x4000aa
        local small = a >= bootstrap and a < smallEnd or a >= hookOperand and a < hookOperand + 4
        local pool = a >= poolBegin and a < bank0
        local work = a >= bank0 and a < scratch + unit
        if not vendor and not command and not small and not pool and not work then
            fault = fault or string.format("unowned flash %x data=%x mask=%x", a, data, mask)
        end
    end
)
emu.register_frame_done(function()
    local ok, err = pcall(function()
        assert(tap)
        assert(not fault, fault)
        if frame % 600 == 0 then
            Save(
                "phase",
                string.format(
                    "%s pc=%x sr=%x init=%x done=%x handoff=%x current=%x",
                    phase,
                    cpu.state.PC.value,
                    cpu.state.SR.value,
                    mem:read_u16(initMarker),
                    mem:read_u32(bank1 + 0x88 + 24),
                    mem:read_u32(bank1 + 0x88 + 28),
                    mem:read_u16(neo and 0x35e6 or 0x3556)
                )
            )
        end
        if
            phase == "boot"
            and stable >= 20
            and machine.natkeyboard.empty
            and mem:read_u16(initMarker) == 0x2675
            and cpu.state.PC.value == idle
            and cpu.state.SR.value & 0x700 == 0
        then
            started = true
            if resuming and mem:read_u32(directory + 4) == poolBegin then
                Request(0xf5, 0)
                phase = "verify"
            else
                Request(limit and 0xf9 or journal and 0xf7 or 0xf4, stage and 0 or action + 1)
                phase = stage and "stage" or "move"
            end
        elseif phase == "stage" and Return() then
            finished = true
            Save("passed", "staged native RAM and two archive versions")
            machine:exit()
        elseif phase == "move" then
            if mem:read_u32(reserve + 64) == 0x54455354 then
                Return()
                error("compaction returned instead of RAM handoff")
            end
            local image = bank1 + 0x88
            if
                mem:read_u32(image) == 0x46524a32
                and mem:read_u32(image + 24) == 0
                and mem:read_u32(image + 28) == 0x7fffffff
                and mem:read_u16(initMarker) == 0x2675
                and cpu.state.PC.value == idle
                and cpu.state.SR.value & 0x700 == 0
            then
                assert(mem:read_u32(directory + 4) == poolBegin, "moved code catalog not repaired")
                Request(0xf5, 0)
                phase = "verify"
            end
        elseif phase == "verify" and Return() then
            assert(resuming or writes > 0, "no real NOR commands")
            finished = true
            Save(
                "passed",
                "native publisher, moved running applet, file metadata, mirror cleanup, archive packing and handoff"
            )
            machine:exit()
        end
    end)
    if not ok then
        Save("failure", tostring(err) .. " PC=" .. string.format("%x", cpu.state.PC.value))
        machine:exit()
    end
end)
