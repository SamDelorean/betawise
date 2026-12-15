local armed, finished = false, false
local inHost = false
local scanCalls = 0
local coldScanCalls = 0
local warmFrame = 0
local headerReads, directoryReads, messages = {}, {}, {}
local first = neo and 0x470000 or 0x408000
local a5Table = neo and 0x355e or 0x34ce
local originalBases = {}
local scanner = neo and 0x4130fc or 0x4c3038
local cookie = neo and 0x892 or 0x86e
-- Observe an executed initialization store, not speculative opcode prefetch
-- beyond the preceding function's RTS (notably on Neo).
taps[#taps + 1] = mem:install_write_tap(cookie, cookie + 3, "warm-native-scanner", function(address)
    local pc = cpu.state.PC.value
    if
        not finished
        and not inHost
        and address == cookie
        and pc >= scanner
        and pc < scanner + 0x40
    then
        if armed then
            scanCalls = scanCalls + 1
        else
            coldScanCalls = coldScanCalls + 1
        end
    end
end)
local function Record(list, address, mask)
    local pc = cpu.state.PC.value
    local key = string.format("%08X:%08X:%04X", pc, address, mask)
    list[key] = true
end
for _, base in ipairs({ first, first + 512, first + 1024 }) do
    taps[#taps + 1] = mem:install_read_tap(
        base,
        base + 0x87,
        "warm-header-read-" .. base,
        function(address, data, mask)
            if armed and not finished and not inHost then
                Record(headerReads, address, mask)
            end
            local other = first + (selectedSlot == 1 and 512 or 0)
            if
                armed
                and not finished
                and not inHost
                and address >= other
                and address < other + 0x88
            then
                if policy == "erased" then
                    return 0xffff
                end
                if policy == "collision" and address == other + 0x14 then
                    return selectedId
                end
            end
        end
    )
end
taps[#taps + 1] = mem:install_read_tap(
    directory,
    directory + 127,
    "warm-directory-read",
    function(address, data, mask)
        if armed and not finished and not inHost then
            Record(directoryReads, address, mask)
        end
    end
)
taps[#taps + 1] = mem:install_write_tap(
    0x1f010,
    0x1f013,
    "warm-real-message",
    function(address, data)
        if armed and not finished and address == 0x1f012 then
            messages[#messages + 1] = data
            if data == 0x19 then
                finished = true
            end
        end
    end
)
local function List(set)
    local out = {}
    for key, _ in pairs(set) do
        out[#out + 1] = key
    end
    table.sort(out)
    return out
end
local function ObserveWarmStartup()
    if armed and frame > warmFrame + 600 then
        print(
            string.format(
                "WARM DEADLINE pc=%08X msg=%08X init=%04X",
                cpu.state.PC.value,
                mem:read_u32(0x1f010),
                mem:read_u16(initMarker)
            )
        )
        machine:exit()
        return
    end
    if keyRelease and frame >= keyRelease[2] then
        Key(keyRelease[1], false)
        keyRelease = nil
    end
    if not armed then
        -- Valid markers plus a quiescent native event loop, not an injected INIT.
        if
            mem:read_u16(initMarker) ~= 0x2675
            or mem:read_u16(initMarker - 2) ~= 0x0d89
            or mem:read_u8(neo and 0x3dfa or 0x3d6a) ~= 0
            or cpu.state.PC.value ~= idle
        then
            return
        end
        mem:write_u16(neo and 0x35e6 or 0x3556, selectedId)
        assert(coldScanCalls > 0, "scanner observer lacks a cold-boot positive control")
        for i = 1, 2 do
            originalBases[i] = mem:read_u32(a5Table + i * 4)
        end
        mem:write_u32(0x1e000, 0x52414d21)
        if relocate then
            -- Controlled retained-RAM catalog repair, not a flash relocation test.
            -- Keep the target's original index/A5/file context; suppress other entries.
            if policy == "prune" then
                for i = 1, 31 do
                    mem:write_u32(directory + i * 4, i == selectedSlot and first + 1024 or 0)
                end
            else
                mem:write_u32(directory + selectedSlot * 4, first + 1024)
            end
        end
        if policy == "reinit" then
            for i = 1, 2 do
                for p = originalBases[i], originalBases[i] + 255 do
                    mem:write_u8(p, 0xc3)
                end
            end
            mem:write_u16(initMarker, 0)
            mem:write_u8(neo and 0x3dfa or 0x3d6a, 0)
        end
        armed = true
        warmFrame = frame
        cpu.state.SR.value = 0x2700
        cpu.state.PC.value = neo and 0x410082 or 0x4c007a
    elseif finished then
        assert(scanCalls == 0, "intact-marker restart invoked the scanner")
        assert(
            mem:read_u16(initMarker) == 0x2675 and mem:read_u16(initMarker - 2) == 0x0d89,
            "markers changed"
        )
        assert(mem:read_u32(0x1e000) == 0x52414d21, "file-arena canary changed")
        for i = 1, 2 do
            assert(mem:read_u32(a5Table + i * 4) == originalBases[i], "A5 base changed")
            if policy == "reinit" then
                assert(mem:read_u32(0x1f020 + i * 4) == 0, "A5 was not cleared before INIT")
                local base = i == selectedSlot and first + 1024 or first + (i == 2 and 512 or 0)
                assert(mem:read_u32(originalBases[i]) == base + 0x94, "ROM reference not rebuilt")
            else
                assert(
                    mem:read_u32(originalBases[i]) == first + (i == 2 and 512 or 0) + 0x94,
                    "retained pointer unexpectedly changed without INIT"
                )
            end
        end
        local function JsonList(items, strings)
            local output = {}
            for _, v in ipairs(items) do
                output[#output + 1] = strings and ('"' .. v .. '"') or tostring(v)
            end
            return "[" .. table.concat(output, ",") .. "]"
        end
        Save(
            "trace.json",
            '{"focus":true,"focus_slot":'
                .. mem:read_u32(0x1f018)
                .. ',"scanner_calls":'
                .. scanCalls
                .. ',"messages":'
                .. JsonList(messages, false)
                .. ',"header_reads":'
                .. JsonList(List(headerReads), true)
                .. ',"directory_reads":'
                .. JsonList(List(directoryReads), true)
                .. "}"
        )
        machine:exit()
    end
end

BeforeFrame = function()
    inHost = true
    if armed then
        ObserveWarmStartup()
        return true
    end
    return false
end

AfterFrame = function()
    inHost = false
end

OnRegistered = ObserveWarmStartup
