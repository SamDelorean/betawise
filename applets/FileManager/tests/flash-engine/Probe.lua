local launched = false
local function Load(path, address)
    local f = assert(io.open(path, "rb"))
    local bytes = f:read("*a")
    f:close()
    for i = 1, #bytes do
        mem:write_u8(address + i - 1, bytes:byte(i))
    end
end
local function Launch()
    if launched then
        return
    end
    launched = true
    Load(driver, 0x24000)
    -- A real normal SR is captured/restored by each copied worker. Kernel IRQs
    -- outside the worker are allowed; source/target use only disposable storage.
    mem:write_u16(0x1f100, 0x46fc)
    mem:write_u16(0x1f102, 0x2000)
    mem:write_u16(0x1f104, 0x4ef9)
    mem:write_u32(0x1f106, 0x24000)
    cpu.state.PC.value = 0x1f100
end
local fault = nil
taps[#taps + 1] = mem:install_write_tap(
    0x400000,
    flashEnd - 1,
    "private-flash-worker",
    function(address, data, mask)
        if not launched then
            return
        end
        local pc = cpu.state.PC.value
        if pc >= 0x400000 then
            fault = "ROM flash-writing instruction"
            return
        end
        if cpu.state.SR.value & 0x700 ~= 0x700 then
            fault = "unmasked command"
        end
        local inside = address >= target and address < target + length
        local allowed = false
        for _, command in ipairs({
            0x400000,
            0x400aaa,
            0x400554,
            0x400555,
            0x4002aa,
            0x400055,
            0x4000aa,
            0x400154,
        }) do
            -- The 68k address-space tap reports the containing bus word even for
            -- byte-wide command cycles; both byte lanes belong to that command slot.
            if address == (command & 0xfffffe) then
                allowed = true
            end
        end
        if not inside and not allowed then
            fault = string.format("unauthorized flash address %08x", address)
        end
    end
)
taps[#taps + 1] = mem:install_write_tap(
    0x1f280,
    0x1f283,
    "private-driver-result",
    function(address, data)
        if not launched or address ~= 0x1f282 or data ~= 4 then
            return
        end
        local error = mem:read_u32(0x1f284)
        if fault or error ~= 0 then
            print("FAIL " .. tostring(fault) .. " check=" .. error)
        else
            Save("engine-passed", "verified geometry, ID, odd writes, preflight, erase, SR/CSA")
        end
        machine:exit()
    end
)
