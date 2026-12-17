-- Disposable battery fixture. Exercise the real ROM timing loop and conversion.
-- Supply an ADC transition only while running its sampling instructions.
local samples, ticks = 0, 0
local adc = neo and 0xfffff448 or 0xfffff430
local poll = neo and 0x42729c or 0x4d1e86
local bit = neo and 0x20 or 0x10
taps[#taps + 1] = mem:install_read_tap(adc, adc + 1, "battery-transition", function(_, v)
    local pc = cpu.state.PC.value
    if pc >= poll and pc <= poll + 6 then
        ticks = ticks + 1
        local low = lowFrom and samples >= lowFrom
        local target = neo and (low and 3100 or 2500) or (low and 900 or 700)
        if ticks > target then
            ticks = 0
            samples = samples + 1
            return v | bit
        end
        return v & ~bit
    end
end)
local function SupplyBattery()
    local base = neo and 0x7dd4 or 0x43e4
    mem:write_u8(base - 1, neo and 16 or 5)
    mem:write_u32(base, 1)
    mem:write_u32(base + 4, neo and 2096 or 600)
    samples = 0
end
