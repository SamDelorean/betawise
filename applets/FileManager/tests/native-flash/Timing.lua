-- Optional observer appended by measure-timeouts.py. Scheduler emulated time,
-- never host elapsed time. It does not replace loop counters or flash results.
local programStart, eraseStart, eraseSecond, programEnd, eraseEnd
local function Time()
    return machine.time:as_double()
end
local function Timing()
    local hz = 16000000
    if neo then
        local cr = mem:read_u16(0xfffff200)
        local fs = mem:read_u16(0xfffff202)
        hz = 2 * (14 * ((fs & 255) + 1) + ((fs >> 8) & 15) + 1) * 32768
        if cr & 0x80 ~= 0 then
            hz = hz / 2
        end
        if cr & 0x20 ~= 0 then
            hz = hz / 2
        end
        local n = (cr >> 8) & 7
        if n < 4 then
            hz = hz / (2 << n)
        end
    end
    local lines = { string.format("model_cpu_hz=%.0f", hz) }
    if programEnd then
        lines[#lines + 1] = string.format("program_poll_seconds=%.9f", programEnd - programStart)
    end
    if eraseEnd then
        lines[#lines + 1] = string.format("erase_poll_seconds=%.9f", eraseEnd - eraseStart)
    end
    if eraseSecond then
        local interval = eraseSecond - eraseStart
        lines[#lines + 1] = string.format("erase_poll_interval_seconds=%.9f", interval)
        lines[#lines + 1] =
            string.format("erase_limit_extrapolated_seconds=%.6f", interval * 999999)
    end
    Save("timing", table.concat(lines, " "))
end
taps[#taps + 1] = mem:install_write_tap(
    0x400000,
    flashEnd - 1,
    "native-program-clock",
    function(offset, data, mask)
        if not nativeLaunched or not IsNative(cpu.state.PC.value) or U32(3) ~= 3 then
            return
        end
        if offset == target and not programStart then
            programStart = Time()
        elseif neo and programStart and not programEnd and offset == 0x400aaa then
            local value = mask == 0xff00 and (data >> 8) & 255 or data & 255
            if value == 0xaa then
                programEnd = Time()
                Timing()
            end
        end
    end
)
taps[#taps + 1] = mem:install_read_tap(
    0x400000,
    flashEnd - 1,
    "native-poll-clock",
    function(offset, data, mask)
        if not nativeLaunched then
            return
        end
        local pc = cpu.state.PC.value
        if
            not neo
            and programStart
            and not programEnd
            and U32(3) == 3
            and offset == (neo and 0x412d5e or 0x4c2b42)
        then
            programEnd = Time()
            Timing()
        end
        if U32(3) == 2 and eraseIssued then
            if IsNative(pc) and offset == (neo and target or 0x400000) then
                if not eraseStart then
                    eraseStart = Time()
                elseif not neo and not eraseSecond then
                    eraseSecond = Time()
                    Timing()
                end
            elseif neo and eraseStart and not eraseEnd and offset == 0x412db4 then
                eraseEnd = Time()
                Timing()
            end
        end
    end
)
