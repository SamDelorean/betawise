-- Added to the existing disposable native boot observer. Timing uses guest
-- scheduler time at executed observer writes, never host wall time.
local launched = false
local countStart, writeStart, decodeStart
local function Load(path, address)
    local f = assert(io.open(path, "rb"))
    local bytes = f:read("*a")
    f:close()
    for i = 1, #bytes do
        mem:write_u8(address + i - 1, bytes:byte(i))
    end
    return bytes
end
local function Launch()
    if launched then
        return
    end
    launched = true
    Load(blob, 0x20000)
    Load(out .. "/input.bin", 0x8000)
    mem:write_u32(0x1f200, codec)
    mem:write_u32(0x1f204, length)
    -- Mask interrupts and jump into the private worker; it never returns.
    mem:write_u16(0x1f100, 0x46fc)
    mem:write_u16(0x1f102, 0x2700)
    mem:write_u16(0x1f104, 0x4ef9)
    mem:write_u32(0x1f106, 0x20000)
    cpu.state.PC.value = 0x1f100
end
local codecFailure = nil
taps[#taps + 1] = mem:install_write_tap(0x1f008, 0x1f00b, "codec-phase", function(address, data)
    if not launched or address ~= 0x1f00a then
        return
    end
    local now = machine.time:as_double()
    if data == 1 then
        countStart = now
    elseif data == 2 then
        writeStart = now
    elseif data == 3 then
        decodeStart = now
        local ok, err = pcall(function()
            assert(countStart and writeStart)
            assert(cpu.state.SR.value & 0x700 == 0x700)
            local f = assert(io.open(out .. "/expected.bin", "rb"))
            local expected = f:read("*a")
            f:close()
            assert(
                mem:read_u32(0x1f208) == #expected and mem:read_u32(0x1f20c) == #expected,
                "size mismatch"
            )
            for i = 1, #expected do
                assert(
                    mem:read_u8(0x11000 + i - 1) == expected:byte(i),
                    "68000 encoded-byte mismatch"
                )
            end
        end)
        if not ok then
            codecFailure = tostring(err)
            Save("codec-failure", codecFailure)
            print("FAIL " .. codecFailure)
        end
    elseif data == 4 then
        local ok, err = pcall(function()
            assert(not codecFailure, codecFailure)
            assert(mem:read_u32(0x1f210) == 0, "decoder rejected valid data")
            local f = assert(io.open(out .. "/input.bin", "rb"))
            local original = f:read("*a")
            f:close()
            for i = 1, #original do
                assert(
                    mem:read_u8(0x8000 + i - 1) == original:byte(i),
                    "68000 decoded-byte mismatch"
                )
            end
            Save(
                "timing",
                string.format(
                    '{"count_seconds":%.9f,"write_seconds":%.9f,"decode_seconds":%.9f}',
                    writeStart - countStart,
                    decodeStart - writeStart,
                    now - decodeStart
                )
            )
        end)
        if not ok then
            Save("codec-failure", tostring(err))
            print("FAIL " .. tostring(err))
        end
        machine:exit()
    end
end)
