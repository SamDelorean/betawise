-- Controlled lost-focus/re-entry, NOT a model of the physical power latch.
-- Abandon the foreground at a reviewed idempotent ROM keyboard read. Keep
-- native files, omit KillFocus, then enter the real MSG_SETFOCUS handler.
return function(o)
 local memory,cpu=o.memory,o.cpu
 local names={'D0','D1','D2','D3','D4','D5','D6','D7','A0','A1','A2','A3','A4','A5','A6','SP','PC','SR'}
 local scratch,code,stack=0x3f000,0x3ff00,0x3fe00
 local original,ram,pending,nextCase=nil,nil,false,1
 local function AtLoop() return cpu.state.CURPC.value==code end
 local function Exists(name) local f=io.open(o.out..'/'..name);if f then f:close();return true end;return false end
 local function Save(name) local f=assert(io.open(o.out..'/'..name,'w'));f:write('recovered without KillFocus\n');f:close() end
 local function Restore()
  if original and not pending and AtLoop() and memory:read_u8(o.Address('g_active'))==0 then
   for i=0,4095 do memory:write_u8(scratch+i,ram[i]) end
   for _,r in ipairs(names) do cpu.state[r].value=original[r] end
   original=nil;return true
  end
  return false
 end
 local function Poll()
  if pending then
   if memory:read_u8(o.Address('g_active'))==1 and o.SafePoint() then
    assert(memory:read_u32(o.Address('g_startError'))==0,'focus recovery succeeded')
    local count=o.neo and 0xfe6 or 0xf56
    assert(memory:read_u8(count)==2,'unfinished empty upload retained, completed document preserved')
    local table=o.neo and 0xfe2 or 0xf52
    local record=memory:read_u32(table)
    assert(memory:read_u32(record+72+4)==0,'unfinished upload has zero logical length')
    if o.neo then assert(memory:read_u32(0x48b6)==o.Address('g_irqEntry'),'fresh callback ownership') end
    o.Ready();Save('reopen-ready'..nextCase);nextCase=nextCase+1;pending=false
   end
   return true
  end
  if not Exists('reopen-request'..nextCase) or not o.SafePoint() then return false end
  if not original then
   original,ram={},{}
   for _,r in ipairs(names) do original[r]=cpu.state[r].value end
   original.PC=cpu.state.CURPC.value==0x426756 and 0x426752 or cpu.state.CURPC.value
   for i=0,4095 do ram[i]=memory:read_u8(scratch+i) end
  end
  if o.neo then
   if nextCase==1 then memory:write_u8(o.Address('g_owned'),0) -- lost private ownership flag
   elseif nextCase==2 then
    memory:write_u32(0xfffff304,memory:read_u32(0xfffff304)|0x100000)
    memory:write_u32(0x48b6,0x41ff82) -- native firmware already reclaimed callback
   else
    memory:write_u32(0xfffff304,memory:read_u32(0xfffff304)|0x100000)
    memory:write_u32(o.Address('g_ownershipCookie'),0) -- no saved snapshot may be trusted
   end
  end
  memory:write_u16(code,0x60fe);memory:write_u32(stack,code)
  memory:write_u32(stack+4,0x19);memory:write_u32(stack+8,0);memory:write_u32(stack+12,scratch+1200)
  cpu.state.SR.value=0x2000;cpu.state.SP.value=stack;cpu.state.A5.value=o.Base()
  cpu.state.PC.value=o.Flash()+o.symbols.ProcessMessage
  pending=true;return true
 end
 return {Poll=Poll,Restore=Restore}
end
