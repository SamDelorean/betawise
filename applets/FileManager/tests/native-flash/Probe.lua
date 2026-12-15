-- Added after the bootstrap's CPU-only boot driver. No UI assertions.
local mail = 0x1f200
local saved, csa, nativeWrites, dropDone, eraseIssued = nil, nil, 0, false, false
local faultReads = 0
local programIssued = false
local function U32(i)
    return mem:read_u32(mail + 4 * i)
end
function NativeLaunch()
    nativeLaunched = true
    saved = {}
    for _, r in ipairs({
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
        "PC",
        "SR",
    }) do
        saved[r] = cpu.state[r].value
    end
    csa = mem:read_u16(0xfffff110)
    for i = 0, 111 do
        mem:write_u8(mail + i, 0)
    end
    mem:write_u32(mail, 0x4e465031)
    mem:write_u32(mail + 4, operation)
    mem:write_u32(
        mail + 44,
        nativeCase == "outside" and target - 2
            or nativeCase == "cross-boundary" and target + length - 2
            or nativeCase == "odd-destination" and target + 1
            or target
    )
    local source = neo and 0x40000 or 0x4000
    mem:write_u32(
        mail + 48,
        nativeCase == "odd" and source + 1
            or nativeCase == "flash-source" and (neo and 0x7f0000 or 0x4a0000)
            or source
    )
    mem:write_u32(
        mail + 52,
        nativeCase == "cross-boundary" and 4 or nativeCase == "odd-length" and 1 or 2
    )
    mem:write_u16(source, 0xffff)
    for _, address in ipairs({ 0x21ff0, 0x22400 }) do
        for i = 0, 15 do
            mem:write_u8(address + i, 0xa5)
        end
    end
    -- The recovery capsule was independently CRC-checked by the Python fixture.
    local f = assert(io.open(out .. "/capsule.bin", "rb"))
    local blob = f:read("*a")
    f:close()
    for i = 1, #blob do
        mem:write_u8(0x20000 + i - 1, blob:byte(i))
    end
    -- Native A244 supplies FileManager's real A5 context and callback lifecycle.
    local code, stack = 0x1f300, 0x1e800
    mem:write_u16(code, 0xa244)
    mem:write_u16(code + 2, 0x60fe)
    mem:write_u32(stack, code + 2)
    mem:write_u32(stack + 4, 1)
    mem:write_u32(stack + 8, 0xf0)
    mem:write_u32(stack + 12, mail)
    mem:write_u32(stack + 16, mail + 60)
    cpu.state.SP.value = stack
    cpu.state.SR.value = saved.SR & 0xf8ff
    cpu.state.PC.value = code
    Event("native-FileManager-dispatch")
end
local function IsNative(pc)
    return pc >= 0x22000 and pc < 0x22400
end
local function IsDriver(pc)
    return pc >= 0x24000 and pc < 0x26000
end
taps[#taps + 1] = mem:install_write_tap(
    0x400000,
    flashEnd - 1,
    "native-wrapper-flash",
    function(offset, data, mask)
        local pc = cpu.state.PC.value
        if nativeLaunched and IsNative(pc) then
            local ok, err = pcall(function()
                assert(cpu.state.SR.value & 0x700 == 0x700, "native worker did not mask interrupts")
                assert(
                    offset < 0x400000 + 0x10000
                        or (offset >= target and offset < target + length)
                        or (offset >= journal and offset < journal + 130),
                    "native write outside fixture ownership"
                )
                nativeWrites = nativeWrites + 1
                if U32(3) == 3 and offset == target then
                    programIssued = true
                end
                local value = mask == 0xff00 and ((data >> 8) & 255) or (data & 255)
                if U32(3) == 2 and offset == target and value == (neo and 0x30 or 0xd0) then
                    eraseIssued = true
                    if nativeCase == "cut-erase" then
                        Cut("native erase issued")
                    end
                end
                if
                    nativeCase == "cut-program"
                    and U32(3) == 3
                    and offset >= target + 4096
                    and offset < target + length
                then
                    Cut("native program prefix")
                end
            end)
            if not ok then
                Fail(err)
            end
            if
                nativeCase == "program-drop"
                and U32(3) == 3
                and offset == target
                and not dropDone
                and (neo and mask == 0xffff or not neo)
            then
                dropDone = true
                return 0xffff -- inject a lost program datum, never a success reply
            end
        end
    end
)
taps[#taps + 1] = mem:install_read_tap(
    0x400000,
    flashEnd - 1,
    "native-wrapper-fault-read",
    function(offset, data, mask)
        if not nativeLaunched then
            return
        end
        local pc = cpu.state.PC.value
        if nativeCase == "stuck-busy-return" and programIssued and U32(3) == 3 then
            if offset == (neo and 0x412d5e or 0x4c2b42) then
                Save("native-unsafe", "wrapper attempted ROM return while injected NOR busy")
                Cut("unsafe busy ROM return")
            end
            faultReads = faultReads + 1
            return 0 -- persistent whole-chip busy, including code fetches
        end
        if nativeCase == "body-mismatch" and offset == (neo and 0x412d1a or 0x4c2b06) then
            faultReads = faultReads + 1
            return data ~ 0x0101
        end
        if nativeCase == "geometry-boundary" and IsDriver(pc) then
            local values = { [0x40005e] = 0x40, [0x400062] = 0x1e, [0x400068] = 2 }
            if values[offset] then
                faultReads = faultReads + 1
                return values[offset]
            end
        end
        if nativeCase == "bad-cfi" and offset == 0x400058 and IsDriver(pc) then
            faultReads = faultReads + 1
            return 0xffff
        end
        if programIssued and U32(3) == 3 and IsNative(pc) then
            if
                not neo
                and offset == 0x400000
                and nativeCase == "program-status"
                and data & 0x8000 ~= 0
            then
                faultReads = faultReads + 1
                return data | 0x1800
            end
            if nativeCase == "program-timeout" and offset == (neo and target or 0x400000) then
                faultReads = faultReads + 1
                return neo and 0 or 0
            end
        end
        if
            nativeCase == "raw-unsupported"
            and offset == (neo and 0x412d5e or 0x4c2b42)
            and data ~= 0x2e00
            and nativeWrites > 0
        then
            Save(
                "native-passed",
                string.format("UNSAFE raw wrapper ROM return: expected=2e00 read=%04x", data)
            )
            mem:write_u16(0x1f100, 0x60fe)
            cpu.state.PC.value = 0x1f100
            machine:exit()
        end
        if
            (
                nativeCase == "raw-unsupported" and IsNative(pc)
                or nativeCase == "unsupported" and IsDriver(pc)
            ) and offset < 0x400100
        then
            faultReads = faultReads + 1
            return 0
        end
        if
            nativeCase == "erase-stuck"
            and eraseIssued
            and U32(3) == 2
            and offset == target
            and (IsNative(pc) or IsDriver(pc))
        then
            faultReads = faultReads + 1
            return 0 -- observed unerased bits through timeout and readback
        end
    end
)
taps[#taps + 1] = mem:install_write_tap(
    mail + 12,
    mail + 15,
    "native-completion-cut",
    function(offset, data, mask)
        if nativeCase == "cut-commit" and offset == mail + 14 and data == 4 then
            Cut("native verified before commit")
        end
    end
)
emu.register_frame_done(function()
    if not nativeLaunched or cutRequested then
        return
    end
    local ok, err = pcall(function()
        if U32(3) ~= 5 or (cpu.state.PC.value ~= 0x1f302 and cpu.state.PC.value ~= 0x1f304) then
            return
        end
        local result, raw = U32(5), U32(4)
        assert(mem:read_u16(0xfffff110) == csa, "CSA not restored")
        assert(cpu.state.A5.value == saved.A5, "caller A5 not restored")
        assert(
            cpu.state.SR.value & 0x2700 == saved.SR & 0x2000,
            "SR interrupt/supervisor state not restored"
        )
        for _, address in ipairs({ 0x21ff0, 0x22400 }) do
            for i = 0, 15 do
                assert(mem:read_u8(address + i) == 0xa5, "native worker exceeded scratch capacity")
            end
        end
        if nativeCase == "query" then
            if neo then
                assert(U32(7) == 0x400000, "native CFI capacity")
            else
                assert(result == 2, "native Micron classification")
            end
            assert(U32(18) == (neo and 0x400000 or 0x100000), "decoded capacity")
            assert(U32(17) == (neo and 2 or 4), "decoded region count")
            if neo then
                assert(
                    U32(20) == 8 and U32(21) == 0x2000 and U32(22) == 63 and U32(23) == 0x10000,
                    "CFI regions"
                )
            else
                assert(
                    U32(24) == 1 and U32(25) == 0x18000 and U32(26) == 7 and U32(27) == 0x20000,
                    "ID sector map"
                )
            end
        elseif nativeCase == "geometry-boundary" then
            assert(result == 0xe005 and nativeWrites == 0 and faultReads > 0)
        elseif nativeCase == "bad-cfi" then
            assert(result == 0xe009 and faultReads > 0)
        elseif nativeCase == "rewrite" then
            assert(result == 0 and nativeWrites > 0, "native rewrite failed")
        elseif nativeCase == "body-mismatch" then
            assert(result == 0xe101 and nativeWrites == 0 and faultReads > 0)
        elseif operation == 2 then
            assert(result == 0xe001 and nativeWrites == 0)
        elseif operation == 3 then
            assert(result == 0xe002 and nativeWrites == 0)
        elseif nativeCase == "needs-erase" then
            assert(result == 0xe003 and nativeWrites == 0)
        elseif nativeCase == "no-cookie" then
            assert(result == 0xffffffff and nativeWrites == 0)
        elseif nativeCase == "unsupported" then
            assert(result == 0xe009 and nativeWrites == 0 and faultReads > 0)
        elseif nativeCase == "raw-unsupported" then
            error("raw unsupported unexpectedly returned safely")
        elseif nativeCase == "program-drop" then
            assert(result ~= 0 and dropDone and U32(6) == 1, "lost program not recovered")
        elseif nativeCase == "program-status" or nativeCase == "program-timeout" then
            assert(
                result ~= 0 and U32(6) == 1 and faultReads > 0,
                "native polling failure not recovered"
            )
        elseif nativeCase == "erase-stuck" then
            assert(
                result == 0xe006 and U32(6) == 1 and faultReads > 0,
                "false erase success not recovered"
            )
        else
            error("cut not reached")
        end
        Save(
            "native-passed",
            string.format(
                "result=%08x raw=%08x error_raw=%08x commands=%d faults=%d",
                result,
                raw,
                U32(14),
                nativeWrites,
                faultReads
            )
        )
        machine:exit()
    end)
    if not ok then
        Fail(err)
    end
end)
