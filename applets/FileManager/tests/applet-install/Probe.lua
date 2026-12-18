local started = false
local phase = "boot"
local helper = reserve + 256
local words = {
    0x4879,
    (reserve + 80) >> 16,
    (reserve + 80) & 65535,
    0x4878,
    0,
    0x4878,
    0,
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
local data = nil
if phaseName == "upload" then
    local f = assert(io.open(payload, "rb"))
    data = f:read("*a")
    f:close()
    assert(#data == newSize)
end
local offset = 0
local function Request(message, param, index)
    words[6] = param & 65535
    words[8] = message
    -- Param is a long for file sizes larger than 16 bits. Use MOVE.L immediate
    -- on the argument stack rather than the PUSH.W sign-extension helper.
    local code = {
        0x4879,
        (reserve + 80) >> 16,
        (reserve + 80) & 65535,
        0x2f3c,
        param >> 16,
        param & 65535,
        0x4878,
        message,
        0x4878,
        index or 1,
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
    for i, w in ipairs(code) do
        mem:write_u16(helper + (i - 1) * 2, w)
    end
    mem:write_u32(reserve + 64, 0)
    cpu.state.SP.value = ramEnd - 256
    cpu.state.PC.value = helper
end
local function Returned()
    if mem:read_u32(reserve + 64) ~= 0x54455354 then
        return false
    end
    local status = mem:read_u32(reserve + 4)
    assert(status == 0, "native install status " .. string.format("%08x", status))
    return true
end
local function Pass()
    Save("passed", phaseName)
    machine:exit()
end
local tap = mem:install_write_tap(0x400000, flashEnd - 1, "install-cuts", function(a, data, mask)
    if cutName == "" then
        return
    end
    local image = poolBegin + 256
    local address, value = nil, nil
    if cutName == "upload-header" then
        address = destination + 12
        value = 0
    end
    if cutName == "upload-data" then
        address = destination + 4096
        value = nil
    end
    if cutName == "upload-footer" then
        address = destination + newSize - 4
        value = neo and 0xfe or 0xca
    end
    if cutName == "descriptor" then
        address = image + 32
    end
    if cutName == "recycle" then
        address = image + 74
    end
    if cutName == "commit" then
        address = image + 78
        value = neo and 0 or nil
    end
    if cutName == "activate" then
        address = destination
    end
    if cutName == "scratch-data" then
        address = scratch + 252
    end
    if cutName == "target-erase" then
        address = poolBegin
        value = neo and 0x30 or 0xd0
    end
    if cutName == "target-data" then
        address = poolBegin + 252
    end
    if a == address and (value == nil or data & 255 == value) then
        Save("cut", cutName)
        mem:write_u16(helper, 0x60fe)
        cpu.state.PC.value = helper
        machine:exit()
    end
end)
emu.register_frame_done(function()
    local ok, err = pcall(function()
        assert(tap)
        if frame % 600 == 0 then
            local detail = string.format(
                " SP=%x A5=%x A0=%x A1=%x D0=%x count=%x fault=%x at=%x",
                cpu.state.SP.value,
                cpu.state.A5.value,
                cpu.state.A0.value,
                cpu.state.A1.value,
                cpu.state.D0.value,
                mem:read_u8(neo and 0xfde or 0xf4e),
                mem:read_u32(neo and 0x3dfe or 0x3d6e),
                mem:read_u32(neo and 0x3e02 or 0x3d72)
            )
            for i = 0, 30, 2 do
                detail = detail .. string.format(" %04x", mem:read_u16(cpu.state.PC.value + i))
            end
            Save("detail", detail)
            Save(
                "phase",
                string.format(
                    "%s PC=%x init=%x done=%x handoff=%x",
                    phase,
                    cpu.state.PC.value,
                    mem:read_u16(initMarker),
                    mem:read_u32(poolBegin + 256 + 24),
                    mem:read_u32(poolBegin + 256 + 28)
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
            SupplyBattery()
            started = true
            if phaseName == "setup" then
                Request(0xfa, 0)
                phase = "setup"
            elseif phaseName == "upload" then
                Request(0xfb, newSize)
                phase = "begin"
            elseif phaseName == "recycle" or phaseName == "compact" then
                Request(0xf4, 2)
                phase = "reclaim"
            elseif phaseName == "abandoned" then
                Request(0xf8, normalized and 1 or 0)
                phase = "abandoned"
            else
                assert(mem:read_u32(poolBegin + 256) == 0xffffffff, "descriptor not retired")
                Request(0xfe, 0)
                phase = "verify"
            end
        elseif phase == "reclaim" then
            assert(not Returned(), "reclamation did not restart")
            if mem:read_u32(poolBegin + 256) == 0xffffffff
                and mem:read_u16(initMarker) == 0x2675
                and cpu.state.PC.value == idle
                and cpu.state.SR.value & 0x700 == 0 then
                Pass()
            end
        elseif phase == "setup" and Returned() then
            Pass()
        elseif phase == "abandoned" and Returned() then
            Pass()
        elseif phase == "begin" and Returned() then
            phase = "chunk"
        elseif phase == "chunk" then
            local n = math.min(256, #data - offset)
            if n == 0 then
                Request(0xfd, 0)
                phase = "finish"
            else
                for i = 1, n do
                    mem:write_u8(reserve + 0x400 + i - 1, data:byte(offset + i))
                end
                offset = offset + n
                Request(0xfc, n)
                phase = "write"
            end
        elseif phase == "write" and Returned() then
            phase = "chunk"
        elseif phase == "finish" and Returned() then
            assert(
                mem:read_u32(poolBegin + 256) == 0x44776e34
                    and mem:read_u16(poolBegin + 334) == (neo and 0 or 255),
                "activation was not published"
            )
            Pass()
        elseif phase == "restart" then
            if
                mem:read_u32(poolBegin + 256) == 0xffffffff
                and mem:read_u16(initMarker) == 0x2675
                and cpu.state.PC.value == idle
                and cpu.state.SR.value & 0x700 == 0
            then
                Request(0xfe, 0)
                phase = "verify"
            end
        elseif phase == "verify" and Returned() then
            Request(0xf6, 0xa1f1)
            phase = "cookie"
        elseif phase == "cookie" and Returned() then
            if append then
                Request(0xf6, 0xb123, 2)
                phase = "child-cookie"
            else
                Pass()
            end
        elseif phase == "child-cookie" and Returned() then
            Request(0xfe, 1)
            phase = "child-files"
        elseif phase == "child-files" and Returned() then
            Pass()
        end
    end)
    if not ok then
        Save("failure", tostring(err))
        machine:exit()
    end
end)
