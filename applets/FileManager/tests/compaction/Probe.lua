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

-- Ignore the ROM's own LCD initialization on either side of the worker.
local displayed = false
local lcd = neo and 0x1008000 or 0xfffff410
local displayTap = mem:install_write_tap(lcd, lcd + 1, "recovery-display", function()
    local pc = cpu.state.PC.value
    if pc >= ramEnd - 0x2000 and pc < ramEnd - 0x400 then
        displayed = true
    end
end)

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
        local image = poolBegin + (stationary and 0 or 512) + 256
        local address, value = nil, nil
        if cutName == "descriptor" then
            address = image + 32
        end
        if cutName == "retry" then
            address = image + 64
        end
        if cutName == "commit" then
            address = image + 78
            value = neo and 0 or nil
        end
        if cutName == "scratch-data" then
            address = scratch + (recycle and 8 or 252)
        end
        if cutName == "cleanup" then
            address = scratch
            value = neo and 0x30 or 0xd0
        end
        if cutName == "target-erase" then
            address = poolBegin
            value = neo and 0x30 or 0xd0
        end
        if cutName == "target-data" then
            address = poolBegin + 252
        end
        if address == a and (value == nil or data & 255 == value) then
            if recycle and cutName == "target-erase" then
                -- Damage only the volatile continuation in disposable RAM.
                local nextPlan = ramEnd - 0x2000 - 80
                assert(mem:read_u32(nextPlan) == 0x44776e34)
                mem:write_u32(nextPlan + 16, mem:read_u32(nextPlan + 16) ~ 1)
            end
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
        local pool = a >= poolBegin and a < scratch
        local work = a >= scratch and a < scratch + unit
        if not vendor and not command and not small and not pool and not work then
            fault = fault or string.format("unowned flash %x data=%x mask=%x", a, data, mask)
        end
    end
)
emu.register_frame_done(function()
    local ok, err = pcall(function()
        assert(tap and displayTap)
        assert(not fault, fault)
        if cpu.state.PC.value == bootstrap + (neo and 58 or 34) + 38 then
            error(
                string.format("worker failure d0=%x sp=%x", cpu.state.D0.value, cpu.state.SP.value)
            )
        end
        if frame % 600 == 0 then
            Save(
                "phase",
                string.format(
                    "%s pc=%x sr=%x init=%x done=%x handoff=%x current=%x",
                    phase,
                    cpu.state.PC.value,
                    cpu.state.SR.value,
                    mem:read_u16(initMarker),
                    mem:read_u32(poolBegin + 256 + 24),
                    mem:read_u32(poolBegin + 256 + 28),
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
            if neo then
                assert(mem:read_u32(0xe8e) == nativeEnd, "unexpected native applet limit")
            end
            SupplyBattery()
            started = true
            -- A committed move must finish during boot. Starting a new
            -- compaction here would hide a failed SmallROM recovery.
            if recycle and committed then
                assert(displayed, "scratch retirement did not run at boot")
                finished = true
                Save("passed", "retired stale descriptor")
                machine:exit()
                return
            end
            if committed then
                assert(displayed, "committed transaction did not run at boot")
                assert(mem:read_u32(directory + 4) == poolBegin, "boot did not complete recovery")
            end
            if resuming and mem:read_u32(directory + 4) == poolBegin
                and (not stationary or displayed) then
                Request(0xf5, stationary and 1 or 0)
                phase = "verify"
            else
                Request(limit and 0xf9 or 0xf4, stage and 0 or (stationary and 2 or 1))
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
            if
                mem:read_u32(directory + 4) == poolBegin
                and mem:read_u32(poolBegin + 256) == 0xffffffff
                and mem:read_u16(initMarker) == 0x2675
                and cpu.state.PC.value == idle
                and cpu.state.SR.value & 0x700 == 0
            then
                assert(mem:read_u32(directory + 4) == poolBegin, "moved code catalog not repaired")
                Request(0xf5, stationary and 1 or 0)
                phase = "verify"
            end
        elseif phase == "verify" and Return() then
            if not resuming or committed then
                assert(displayed, "no recovery LCD writes from RAM")
            end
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
