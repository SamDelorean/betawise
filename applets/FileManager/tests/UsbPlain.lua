-- Test-only native editor calls on a disposable uploaded plain document.
-- Preserve registers/scratch and resume only at the caller's reviewed point.
return function(o)
 local m,cpu=o.memory,o.cpu
 local names={'D0','D1','D2','D3','D4','D5','D6','D7','A0','A1','A2','A3','A4','A5','A6','SP','PC','SR'}
 local scratch,code,stack=0x3f000,0x3ff00,0x3fe00
 local regs,ram,stage,record
 local function Exists(n) local f=io.open(o.out..'/'..n);if f then f:close();return true end;return false end
 local function Call(pc,args)
  m:write_u16(code,0x60fe);m:write_u32(stack,code)
  for i,v in ipairs(args) do m:write_u32(stack+4*i,v) end
  cpu.state.SP.value=stack;cpu.state.SR.value=0x2000;cpu.state.PC.value=pc
 end
 return function()
  if stage then
   if cpu.state.CURPC.value~=code then return true end
   if stage<3 then assert(cpu.state.D0.value==0,'native plain editor operation succeeded') end
   if stage==1 then
    assert(m:read_u32(record+32)&4~=0,'editable initialization sets native flag')
    stage=2;Call(o.neo and 0x42830e or 0x4d4972,{scratch});return true
   end
   if stage==2 then
    stage=3;Call(o.neo and 0x43a81c or 0x4e1abe,{m:read_u16(record+68),0,0,0,0});return true
   end
   assert(cpu.state.D0.value~=0,'native editor bindings cleared')
   -- Explicitly unbind the editor's temporary mirrors before scratch restore.
   for i=0,4095 do m:write_u8(scratch+i,ram[i]) end
   for _,r in ipairs(names) do cpu.state[r].value=regs[r] end
   local d=assert(io.open(o.out..'/plain-native.bin','wb'));for i=0,m:read_u32(record+4)-1 do d:write(string.char(m:read_u8(m:read_u32(record)+i))) end;d:close()
   local f=assert(io.open(o.out..'/plain-init-ready','w'));f:write('native editor initialized and saved plain upload\n');f:close()
   stage=nil;return true
  end
  if not Exists('plain-init-request') or Exists('plain-init-ready') or not o.SafePoint() then return false end
  record=m:read_u32(o.neo and 0xfe2 or 0xf52)
  assert(m:read_u32(record+32)&4==0,'upload is plain before native editor initialization')
  regs,ram={},{}
  for _,r in ipairs(names) do regs[r]=cpu.state[r].value end
  regs.PC=cpu.state.CURPC.value==0x426756 and 0x426752 or cpu.state.CURPC.value
  for i=0,4095 do ram[i]=m:read_u8(scratch+i) end
  stage=1;Call(o.neo and 0x427e04 or 0x4d4548,{scratch,m:read_u16(record+68),0,0,0,0,40,4})
  return true
 end
end
