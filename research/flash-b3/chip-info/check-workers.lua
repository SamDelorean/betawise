-- Runs only against a disposable Neo 3.15 session created by check-workers.py.
-- The test takes over the CPU after the boot query and exits after the erase.
local cpu = manager.machine.devices[':maincpu']
local space = cpu.spaces.program
local code, stack, scratch, source = 0x3d000, 0x3e000, 0x3d100, 0x3d040
local target, neighbor = 0x470102, 0x480000
local expected_id = assert(tonumber(os.getenv("NEO_NOR_TEST_ID"), 16))
local expected_capacity = expected_id == 0x2249 and 0x200000 or 0x400000
local reload = os.getenv("NEO_NOR_TEST_RELOAD") == "1"
local phase = 0
assert((manager.machine.devices[':amdflash'] ~= nil) == (expected_id == 0x2249))

local function call(address, a, b, c)
    space:write_u16(code, 0x60fe)
    space:write_u32(stack, code)
    space:write_u32(stack+4, scratch)
    space:write_u32(stack+8, a)
    space:write_u32(stack+12, b)
    space:write_u32(stack+16, c)
    space:write_u32(0x892, 0xdeadf00d)
    cpu.state.SR.value = 0x2700
    cpu.state.SP.value = stack
    cpu.state.PC.value = address
end

local function step()
    assert(manager.machine.time:as_double() < 8, 'worker deadline, phase '..phase)
    if phase == 0 then
        if space:read_u16(0x9b0) ~= expected_id then return end
        print(string.format('PASS native boot populated 0x09b0 with 0x%04x', expected_id))
        if reload then
            assert(space:read_u16(target) == 0xffff, 'reloaded erased sector')
            assert(space:read_u16(neighbor) == 0xabcd, 'reloaded programmed neighbor')
            print('PASS Neo 1 reloaded legacy flashnv contents')
            manager.machine:exit()
            return
        end
        assert(space:read_u16(target) == 0xffff and space:read_u16(neighbor) == 0xffff)
        space:write_u16(source, 0xabcd)
        call(0x412d78, target, 0, source+8)
        phase = 1
    elseif cpu.state.CURPC.value == code then
        if phase == 1 then
            assert((cpu.state.D0.value & 0xffff) == expected_id, 'query device ID')
            assert(space:read_u32(source+8) == expected_capacity, 'query capacity')
            call(0x412d1a, target, source, 2)
            phase = 2
            return
        end
        assert(cpu.state.D0.value == 0, string.format('worker return %08X', cpu.state.D0.value))
        if phase == 2 then
            assert(space:read_u16(target) == 0xabcd, 'native word program')
            call(0x412d1a, neighbor, source, 2)
            phase = 3
        elseif phase == 3 then
            assert(space:read_u16(neighbor) == 0xabcd)
            call(0x412d78, target, source+4, source+8)
            phase = 4
        elseif phase == 4 then
            assert(space:read_u32(source+4) == 0x470000 and space:read_u32(source+8) == 0x480000)
            for addr = 0x470000, 0x47fffe, 2 do
                assert(space:read_u16(addr) == 0xffff, 'native sector erase')
            end
            assert(space:read_u16(neighbor) == 0xabcd, 'neighbor preserved')
            print('PASS original ROM program and erase workers, geometry and neighbor')
            manager.machine:exit()
        end
    end
end

subscription = emu.add_machine_frame_notifier(function()
    local ok, err = pcall(step)
    if not ok then
        print('FAIL '..tostring(err))
        manager.machine:exit()
    end
end)
