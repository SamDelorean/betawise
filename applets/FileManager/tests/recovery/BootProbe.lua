local bootSeen = false
local engineWrites = 0
local fixtureLaunched = false
local fixtureFault = nil
local matchingCuts = 0
local initMessages = { 0, 0 }
local function FixtureLoad(path, address)
    local f = assert(io.open(path, "rb"))
    local data = f:read("*a")
    f:close()
    for i = 1, #data do
        mem:write_u8(address + i - 1, data:byte(i))
    end
end
local function Hex(address, count)
    local bytes = {}
    for i = 0, count - 1 do
        bytes[#bytes + 1] = string.format("%02x", mem:read_u8(address + i))
    end
    return table.concat(bytes)
end
taps[#taps + 1] = mem:install_write_tap(
    mail + 0x314,
    mail + 0x31b,
    "native-INIT-clear",
    function(a, data)
        for i = 1, 2 do
            local address = firstApplet + (i - 1) * (verify and 256 or 512)
            if
                a == mail + 0x312 + i * 4
                and cpu.state.PC.value >= address + 0x94
                and cpu.state.PC.value < address + 256
            then
                if data ~= 0 or mem:read_u16(a - 2) ~= 0 then
                    fixtureFault = "A5 not cleared before INIT"
                end
                initMessages[i] = initMessages[i] + 1
            end
        end
    end
)
taps[#taps + 1] = mem:install_write_tap(0x1f290, 0x1f293, "real-smallrom-shim", function(a, data)
    if cpu.state.PC.value >= stub and cpu.state.PC.value < hook and a == 0x1f292 then
        bootSeen = true
    end
end)
taps[#taps + 1] = mem:install_write_tap(0x400000, flashEnd - 1, "capsule-policy", function(a, data)
    local pc = cpu.state.PC.value
    if pc < ramEntry or pc >= ramEntry + 0x2000 then
        return
    end
    engineWrites = engineWrites + 1
    if cpu.state.SR.value & 0x700 ~= 0x700 then
        fixtureFault = "unmasked flash command"
    end
    if
        not (a >= ownedBegin and a < ownedEnd)
        and a ~= 0x400000
        and a ~= 0x400aaa
        and a ~= 0x400554
    then
        fixtureFault = "unauthorized flash command"
    end
    if cutAddress ~= 0 and a == cutAddress and data & 255 == cutValue then
        matchingCuts = matchingCuts + 1
        if matchingCuts > cutSkip then
            Save("cut", "native NOR boundary")
            mem:write_u16(0x1f100, 0x60fe)
            cpu.state.PC.value = 0x1f100
            machine:exit()
        end
    end
end)
taps[#taps + 1] = mem:install_write_tap(0x1f284, 0x1f287, "native-file-check", function(a, data)
    if not fixtureLaunched or a ~= 0x1f286 or data ~= 4 then
        return
    end
    local ok, err = pcall(function()
        local result = mem:read_u32(0x1f280)
        if result ~= 0 or fixtureFault then
            Save(
                "failure",
                "file="
                    .. string.format("%08x", result)
                    .. " folder="
                    .. string.format("%08x", mem:read_u32(0x1e024))
                    .. " "
                    .. tostring(fixtureFault)
            )
            machine:exit()
            return
        end
        assert(mem:read_u16(initMarker - 2) == 0x0d89, "file RAM initialized unexpectedly")
        do
            assert(mem:read_u8(fileFolders + 12) == 1, "native fixture file count")
            local record = mem:read_u32(fileFolders + 8)
            local data = mem:read_u32(record)
            local capacity = mem:read_u32(record + 12)
            assert(mem:read_u16(record + 0x44) == mem:read_u32(0x1e020), "native fixture file ID")
            assert(
                capacity == mem:read_u32(0x1e040) and capacity >= 131072 and data + capacity <= mail,
                "native fixture capacity " .. capacity
            )
            Save(
                (not verify or lostRAM) and "FileState.json" or "CurrentFileState.json",
                string.format(
                    '{"fileRecordAddress":%d,"fileDataAddress":%d,"fileRecordHex":"%s","fileDataHex":"%s","initialA5_1":%d,"initialA5_2":%d}',
                    record,
                    data,
                    Hex(record, 72),
                    Hex(data, 131072),
                    mem:read_u32(a5Table + 4),
                    mem:read_u32(a5Table + 8)
                )
            )
        end
        if verify and not refuse and not lostRAM then
            for i = 1, 2 do
                assert(
                    initMessages[i] == expectedInit,
                    "INIT delivery count " .. initMessages[i] .. " expected " .. expectedInit
                )
            end
            assert(mem:read_u32(0x1f320) == 2, "prior startup applet not restored")
            assert(mem:read_u16(startup) == 0xf102, "startup preference changed")
            for i = 1, 2 do
                local base = mem:read_u32(a5Table + i * 4)
                assert(base == (i == 1 and initialA5_1 or initialA5_2), "A5 base changed")
                assert(
                    mem:read_u32(base) == firstApplet + (i - 1) * 256 + 0x94,
                    "ROM pointer not rebuilt"
                )
            end
        end
        Save(refuse and "refused" or "passed", "native file retained; writes=" .. engineWrites)
        machine:exit()
    end)
    if not ok then
        Save("failure", tostring(err))
        machine:exit()
    end
end)
local function FinishBoot(force)
    if
        fixtureLaunched
        or (
            not force
            and (
                mem:read_u16(initMarker) ~= 0x2675
                or cpu.state.PC.value ~= idle
                or mem:read_u8(progress) ~= 0
            )
        )
    then
        return
    end
    assert(not fixtureFault, fixtureFault)
    if not verify then
        mem:write_u16(startup, 0xf102)
    end
    fixtureLaunched = true
    FixtureLoad(fileFixture, helperAddress)
    local words = {
        0x46fc,
        refuse and 0x2700 or 0x2000,
        0x2f3c,
        0,
        (verify and not lostRAM) and 1 or 0,
        0x4eb9,
        helperAddress >> 16,
        helperAddress & 65535,
        0x23c0,
        (mail + 0x280) >> 16,
        (mail + 0x280) & 65535,
        0x23fc,
        0,
        4,
        (mail + 0x284) >> 16,
        (mail + 0x284) & 65535,
        0x60fe,
    }
    for i, w in ipairs(words) do
        mem:write_u16(0x1f100 + (i - 1) * 2, w)
    end
    cpu.state.SP.value = stack
    cpu.state.PC.value = 0x1f100
end
emu.register_frame_done(function()
    local ok, err = pcall(function()
        if lostRAM and frame == 12000 then
            error(
                string.format(
                    "cold deadline PC=%08x full=%04x init=%04x dir=%08x/%08x helper=%s step=%d screen=%s",
                    cpu.state.PC.value,
                    mem:read_u16(initMarker - 2),
                    mem:read_u16(initMarker),
                    mem:read_u32(directory + 4),
                    mem:read_u32(directory + 8),
                    tostring(fixtureLaunched),
                    bootStep,
                    Screen()
                )
            )
        end
        if
            refuse
            and (
                cpu.state.PC.value == haltAddress
                or cpu.state.PC.value == haltAddress + 2
                or cpu.state.CURPC.value == haltAddress
            )
        then
            -- SmallROM may have replaced the A-line vector. Do not invoke main-ROM
            -- syscalls before ordinary startup; compare the already-qualified file.
            assert(mem:read_u16(initMarker - 2) == 0x0d89, "full init marker changed")
            assert(
                Hex(fileRecordAddress, #fileRecordHex // 2) == fileRecordHex,
                "file metadata changed"
            )
            assert(
                Hex(fileDataAddress, #fileDataHex // 2) == fileDataHex,
                "file allocation changed"
            )
            Save("refused", "native file allocation/metadata intact; writes=" .. engineWrites)
            machine:exit()
        end
    end)
    if not ok then
        Save("failure", tostring(err))
        machine:exit()
    end
end)
