local machine = manager.machine
local cpu = machine.devices[":maincpu"]
local mem = cpu.spaces.program
local taps = {}
local frame = 0
local launched = false
local failure = nil
local writes = 0
local operation = 0
local nextOperation = false
local StartOperation
local function Save(name, s)
    local f = assert(io.open(out .. "/" .. name, "w"))
    f:write(s)
    f:close()
end
local function Cut()
    Save("cut", tostring(writes))
    mem:write_u16(0x1f100, 0x60fe)
    cpu.state.PC.value = 0x1f100
    machine:exit()
end
taps[1] = mem:install_write_tap(0x400000, flashEnd - 1, "recovery-flash", function(a, data, mask)
    if not launched then
        return
    end
    writes = writes + 1
    if cpu.state.PC.value >= 0x400000 then
        failure = "ROM flash command"
    end
    if cpu.state.SR.value & 0x700 ~= 0x700 then
        failure = "interrupts enabled while busy"
    end
    if cutAt > 0 and writes == cutAt then
        Cut()
    end
end)
taps[2] = mem:install_write_tap(0x1f284, 0x1f287, "recovery-return", function(a, data)
    if a ~= 0x1f286 or data ~= 4 then
        return
    end
    local result = mem:read_u32(0x1f280)
    if not failure and result == 0 and expectedResult == 0 and operation < 2 then
        operation = operation + 1
        nextOperation = true
        return
    end
    if failure or result ~= expectedResult then
        Save("failure", tostring(failure) .. " result=" .. string.format("%08x", result))
    else
        Save("passed", "result=" .. result .. " writes=" .. writes)
    end
    machine:exit()
end)
StartOperation = function()
    local words = {
        0x46fc,
        0x2700,
        0x2f3c,
        0,
        operation,
        0x2f3c,
        journal >> 16,
        journal & 65535,
        0x2f3c,
        journal >> 16,
        journal & 65535,
        0x4eb9,
        0x0002,
        0x0000,
        0x23c0,
        0x0001,
        0xf280,
        0x23fc,
        0,
        4,
        0x0001,
        0xf284,
        0x60fe,
    }
    for i, w in ipairs(words) do
        mem:write_u16(0x1f100 + (i - 1) * 2, w)
    end
    cpu.state.SP.value = stack
    cpu.state.PC.value = 0x1f100
end
local function Launch()
    if not launched then
        launched = true
        local f = assert(io.open(capsule, "rb"))
        local data = f:read("*a")
        f:close()
        for i = 1, #data do
            mem:write_u8(0x20000 + i - 1, data:byte(i))
        end
        -- Actual capsule entry and C ABI; no OS return-value substitution.
        StartOperation()
    end
end
emu.register_frame_done(function()
    if nextOperation then
        nextOperation = false
        StartOperation()
    end
end)
