-- Installed Neo 3.15 FileManager; native boot, keys and IRQ5 dispatch.
local machine=manager.machine
local cpu=machine.devices[':maincpu']; local memory=cpu.spaces.program
local lcd=dofile(lcd_module)
local frame,phase,since,bootStep=0,'boot',0,0
local previous,stable,signature,base,flash=nil,0
local saved={}
local names={'D0','D1','D2','D3','D4','D5','D6','D7','A0','A1','A2','A3','A4','A5','A6','SP','PC','SR'}
local scratch,code,stack=0x3f000,0x3ff00,0x3fe00
local registers,ram,mode,samples,sampleSignature,captureName,captureAfter
local held,after,launched
local function Exists(name) local f=io.open(out..'/'..name);if f then f:close();return true end;return false end
local function Save(name,s) local f=assert(io.open(out..'/'..name,'w'));f:write(s);f:close() end
local function Address(name) return base+(assert(symbols[name],name)&0x7fffffff) end
local function Next(name) phase,since=name,frame end
local function Key(name)
 for row=0,15 do for _,f in pairs(machine.ioport.ports[':ROW'..row].fields) do
  if f.name:sub(1,#name+2)==name..' [' then return f end
 end end
 error('missing key '..name)
end
local function Press(name,nextPhase) held=Key(name);held:set_value(1);after=nextPhase;Next('release') end
local function Cursor(n)
 memory:write_u16(code,0xa018);memory:write_u16(code+2,0x60fe)
 memory:write_u32(stack,code+2);memory:write_u32(stack+4,n)
 cpu.state.SR.value=0x2700;cpu.state.SP.value=stack;cpu.state.PC.value=code
end
-- MAME's PC is a prefetch pointer and can point into an extension word.
-- Resume only reviewed idempotent instructions, using their actual CURPC.
-- 423512 reads keyboard GPIO (no destructive FIFO/status side effect).
local function SafePoint()
 local pc=cpu.state.CURPC.value
 local stopped=pc==0x426756 and cpu.state.PC.value==0x426758 and memory:read_u32(cpu.state.SP.value)==0x426aec
 return cpu.state.SR.value&0x700==0 and (pc==0x4233d6 or pc==0x423512 or pc==0x426758 or stopped)
end
local function AtLoop(offset) return cpu.state.CURPC.value==code+offset end
local function Returned() return AtLoop(2) end
local function SpaceState(name)
    if name ~= "space-info" then
        return
    end
    local last, clip = memory:read_u32(0x34d6), memory:read_u32(0x34da)
    local free = memory:read_u32(0x35de) - memory:read_u32(last) - memory:read_u32(last + 12)
    for r = 0x10d2, last, 72 do
        local kept = memory:read_u32(r + 8)
        if r ~= clip then
            kept = math.max(kept, memory:read_u32(r + 16))
        end
        local slack = memory:read_u32(r + 12) - kept
        slack = slack - slack % 512
        if slack > 512 then
            free = free + slack
        end
    end
    local begin, finish = memory:read_u32(0xe8a), memory:read_u32(0xe8e)
    local tail, removed, archives = begin, 0, 0
    for i = 1, 128 do
        if tail >= finish - 0x88 or memory:read_u32(tail) ~= 0xc0ffeead then
            break
        end
        local size = memory:read_u32(tail + 4)
        assert(size >= 0x8c and size % 2 == 0 and size <= finish - tail, "fixture applet chain")
        if memory:read_u16(tail + 20) == 0xf100 then
            assert(
                memory:read_u8(tail + 16) == 0xfe and memory:read_u32(tail + size - 4) == 0xcafefeed,
                "archive native envelope"
            )
            archives = archives + 1
        elseif memory:read_u8(tail + 16) ~= 0xff then
            assert(memory:read_u32(tail + size - 6) == 0xcafefeed, "removed alternate footer")
            removed = removed + 1
        end
        tail = tail + size
    end
    assert(removed == 1 and archives == (access == "w" and 6 or 5), "removed image and archive envelopes remain in chain")
    -- Both test chips end the applet pool with a blank 64 KiB main
    -- sector. The archive service reserves it for Dwn4 scratch.
    assert(begin == 0x470000 and finish == (early and 0x5f0000 or 0x800000))
    finish = finish - 0x10000
    -- On the 4 MiB board the third System segment interrupts erased
    -- space. Keep four bytes erased before it for the next header.
    local appendEnd = early and finish or 0x5ffc00 - 4
    assert(memory:read_u32(0x5ffc00) == 0 and tail < appendEnd)
    local flashFree = appendEnd - tail
    local ramTotal = 0x7d800 - 0x1509c
    local a = Address("g_space")
    assert(memory:read_u8(a + 16) == 1 and memory:read_u8(a + 17) == 1, "both metrics qualified")
    assert(
        memory:read_u32(a) == ramTotal and memory:read_u32(a + 4) == free,
        "independent native RAM accounting"
    )
    assert(
        memory:read_u32(a + 8) == finish - begin and memory:read_u32(a + 12) == flashFree,
        "independent applet-tail accounting"
    )
    Save(
        name .. ".space.json",
        string.format(
            '{"ramTotal":%d,"ramFree":%d,"romTotal":%d,"romFree":%d}',
            ramTotal,
            free,
            finish - begin,
            flashFree
        )
    )
end
local function Capture(name,nextPhase)
    SpaceState(name)
 assert(memory:read_u16(0x5c72)<264 and memory:read_u16(0x5c74)<66,'cursor geometry before hide')
 registers,ram={},{}
 for _,r in ipairs(names) do registers[r]=cpu.state[r].value end
 registers.PC=cpu.state.CURPC.value==0x426756 and 0x426752 or cpu.state.CURPC.value
 for i=0,4095 do ram[i]=memory:read_u8(scratch+i) end
 mode=memory:read_u8(0x48be);captureName,captureAfter=name,nextPhase
 Cursor(12);Next('hide')
end
local plain=dofile(plain_module){memory=memory,cpu=cpu,out=out,neo=true,SafePoint=SafePoint}
local recovery=dofile(recovery_module){memory=memory,cpu=cpu,out=out,neo=true,symbols=symbols,
 Address=Address,Base=function() return base end,Flash=function() return flash end,SafePoint=SafePoint,
 Ready=function() saved.mask=memory:read_u32(Address('g_savedMask'))&0x100000;saved.callback=memory:read_u32(Address('g_savedCallback')) end}
emu.register_frame_done(function()
 frame=frame+1
 local ok,err=pcall(function()
  local sig=lcd.refresh();stable=sig==previous and stable+1 or 1;previous=sig
  assert(frame-since<18000,phase..' deadline')
  assert(memory:read_u32(0x3dfe)==0,'unexpected firmware exception')
  if frame%300==0 then
   local debug=phase..' boot='..bootStep..' PC='..string.format('%x',cpu.state.PC.value)..' SR='..string.format('%x',cpu.state.SR.value)..' callback='..string.format('%x',memory:read_u32(0x48b6))
   if base then debug=debug..string.format(' resets=%x saved=%x events=%x flags=%x count=%x mode=%x dcirq=%x ie=%x otg=%x',memory:read_u32(Address('g_resetCount')),saved.resets or 0,memory:read_u32(Address('g_events')),memory:read_u32(Address('g_irqFlags')),memory:read_u32(Address('g_irqCount')),memory:read_u16(0x200000c),memory:read_u16(0x2000018),memory:read_u16(0x2000014),memory:read_u16(0x20000e4)) end
   debug=debug..string.format(' fault=%x pc=%x addr=%x',memory:read_u32(0x3dfe),memory:read_u32(0x3e02),memory:read_u32(0x3e06))
   debug=debug..string.format(' CURPC=%x SP=%x A4=%x A5=%x stack=',cpu.state.CURPC.value,cpu.state.SP.value,cpu.state.A4.value,cpu.state.A5.value)
   for a=0,92,4 do debug=debug..string.format('%x,',memory:read_u32(cpu.state.SP.value+a)) end
   if base then debug=debug..string.format(' folder=%x scan=%x count=%x',memory:read_u32(Address('g_state')),memory:read_u32(Address('g_state')+4),memory:read_u16(Address('g_state')+518)) end
   Save('debug',debug)
  end
  if recovery.Restore() then return end
  if phase=='release' then
   if frame-since>=3 then held:clear_value();held=nil;Next(after) end
  elseif phase=='boot' then
   for i=1,31 do local p=memory:read_u32(0xe0a+4*i)
    if p>=0x470000 and p<0x800000 then
     local id=memory:read_u16(p+20)
     if id==0xa1f1 then
      local candidate=memory:read_u32(0x355e+4*i)
      if candidate>=0x1000 and candidate<0x7d800 and memory:read_u8(candidate+(symbols.g_active&0x7fffffff))==1 then base=candidate;flash=p end
     end
    end
   end
   if base and base>=0x1000 and base<0x7d800 and memory:read_u8(Address('g_active'))==1 and stable>=3 then
    saved.count=memory:read_u8(0xfde)
    if personality=='p' then Press('P','access') else Next('access') end
   elseif bootStep<2 and stable>=3 and (cpu.state.PC.value==0x426758 or (cpu.state.PC.value>=0x423000 and cpu.state.PC.value<0x424000)) then
    if bootStep==0 then signature=sig;bootStep=1;Press('Y','boot')
    elseif bootStep==1 and sig~=signature then bootStep=2;Press('Enter','boot') end
   elseif bootStep>=2 and not launched and stable>=3 and cpu.state.PC.value==0x426758 then
    launched=true;Press('Applets','launch-home')
   end
  elseif phase=='launch-home' and stable>=3 and cpu.state.PC.value==0x426758 then Press('Home','launch-enter')
  elseif phase=='launch-enter' and stable>=3 and cpu.state.PC.value==0x426758 then Press('Enter','boot')
  elseif phase=='access' and stable>=3 and memory:read_u8(Address('g_active'))==1 and memory:read_u8(Address('g_ptp'))==(personality=='p' and 1 or 0) then
   if access=='r' then Press('R','raw') else Next('raw') end
  elseif phase=='raw' and stable>=3 and memory:read_u8(Address('g_active'))==1 and memory:read_u8(Address('g_writable'))==(access=='w' and 1 or 0) then signature=sig;Press('X','starting')
  elseif phase=='starting' and stable>=3 and sig~=signature and memory:read_u8(Address('g_active'))==1 and memory:read_u32(Address('g_startError'))==0 and SafePoint() then
   assert(memory:read_u8(Address('g_active'))==1,'active')
   assert(memory:read_u8(Address('g_ptp'))==(personality=='p' and 1 or 0),'personality')
   assert(memory:read_u8(Address('g_writable'))==(access=='w' and 1 or 0),'access')
   assert(memory:read_u8(Address('g_raw'))==1,'raw enabled')
   saved.callback=memory:read_u32(Address('g_savedCallback'));saved.mask=memory:read_u32(Address('g_savedMask'))&0x100000
   assert(memory:read_u32(0x48b6)==Address('g_irqEntry'),'RAM callback')
   assert(memory:read_u32(0xfffff304)&0x100000==(early and 0x100000 or 0),'IRQ5 ownership')
   assert((memory:read_u8(0x41a)==2)==early,'firmware USB selector')
   assert(cpu.state.SR.value&0x700==0,'foreground interrupts enabled')
   if not early then assert(memory:read_u16(0x200000c)&1==0,'reserved MODE bit unused') end
   Capture('usb','ready')
  elseif phase=='hide' and Returned() then
   assert(memory:read_u8(0x48be)==12,'cursor hide returned');samples={};sampleSignature=nil;Next('sample')
  elseif phase=='sample' then
   if sampleSignature and sig~=sampleSignature then samples={} end
   sampleSignature=sig;samples[#samples+1]=lcd.frame()
   if #samples==3 then lcd.save(out..'/'..captureName..'.lcd.json',samples);Cursor(mode);Next('restore') end
  elseif phase=='restore' and Returned() then
   assert(memory:read_u8(0x48be)==mode,'cursor restored')
   for i=0,4095 do memory:write_u8(scratch+i,ram[i]) end
   for _,r in ipairs(names) do cpu.state[r].value=registers[r] end
   Next(captureAfter)
  elseif phase=='ready' then Save('ready','installed Neo FileManager\n');Next('running')
  elseif phase=='running' then
   if plain() then return end
            if recovery.Poll() then return end
   if Exists('reset-request') and not Exists('reset-armed') and SafePoint() then
    saved.resets=memory:read_u32(Address('g_resetCount'))
    if early then
     Save('reset-armed','polling PF6')
     return
    end
    saved.irqs=memory:read_u32(Address('g_irqCount'))
    registers,ram={},{}
    for _,r in ipairs(names) do registers[r]=cpu.state[r].value end
 registers.PC=cpu.state.CURPC.value==0x426756 and 0x426752 or cpu.state.CURPC.value
    for i=0,4095 do ram[i]=memory:read_u8(scratch+i) end
    memory:write_u16(code,0x2a7c);memory:write_u32(code+2,0x12345678);memory:write_u16(code+6,0x60fe)
    cpu.state.PC.value=code;cpu.state.SR.value=0x2000
    Save('reset-armed','foreign A5 foreground armed');Next('foreign');return
   end
   if saved.resets and memory:read_u32(Address('g_resetCount'))>saved.resets then Save('reset-observed','reset serviced') end
   if Exists('codec-fixture-request') and not Exists('codec-fixture-ready') then
    local record=memory:read_u32(0xfe2)
    assert(memory:read_u8(0xfe6)==1,'one owned text fixture')
    local address,capacity=memory:read_u32(record),memory:read_u32(record+12)
    assert(memory:read_u16(record+0x46)==0xff,'document tag')
    local encoded='## Native\rVisible '..string.rep(string.char(0xa7),512)..string.char(0xb1,4,0xb1)..'bold'..string.char(0xb2,4,0xb2)..' caf'..string.char(0xe9)..' '..string.char(0xb0,0xb0,0xb0)..string.char(0xb1,1,0xb1)..'HIDDEN'..string.char(0xb2,1,0xb2)..string.char(0xbf,8)..'UNDO'..string.char(8,0xbf)..'\r'
    assert(#encoded<=capacity and memory:read_u32(record+0x20)&4~=0,'editable capacity')
    memory:write_u32(record+0x20,4)
    for i=1,#encoded do memory:write_u8(address+i-1,encoded:byte(i)) end
    memory:write_u32(record+4,#encoded);memory:write_u32(record+8,#encoded)
    Save('codec-fixture-ready','owned native fixture')
   end
   if Exists('stop') then Press('Escape','returned') end
  elseif phase=='foreign' then
   if memory:read_u32(Address('g_irqCount'))>saved.irqs and AtLoop(6) and cpu.state.SR.value&0x700==0 then
    assert(cpu.state.A5.value==0x12345678,'IRQ thunk restores interrupted foreign A5')
    for i=0,4095 do memory:write_u8(scratch+i,ram[i]) end
    for _,r in ipairs(names) do cpu.state[r].value=registers[r] end
    Save('foreign-a5-passed','native IRQ5 with foreign foreground A5');Next('running')
   end
  elseif phase=='returned' and stable>=3 and memory:read_u8(Address('g_active'))==0 and SafePoint() then
   assert(memory:read_u32(0x48b6)==saved.callback,'callback restoration')
   assert(memory:read_u32(0xfffff304)&0x100000==saved.mask,'IRQ mask restoration')
   assert(memory:read_u8(0xfde)==saved.count,'no private journal created')
   if early then
    assert(memory:read_u32(Address('g_irqCount'))==0,'no IRQ5 on polled controller')
   else
   assert(memory:read_u32(Address('g_irqCount'))>0,'real ROM IRQ5 dispatched')
   assert(memory:read_u16(Address('g_irqSr'))&0x700==0x500,'IRQ5 priority')
   assert(memory:read_u16(0x20000e4)&1==0,'disconnected')
   end
   Capture('local','resume')
  elseif phase=='resume' then             Press("I", "space-info")
  elseif phase=='space-info' and stable>=3 and memory:read_u8(Address('g_modal'))==1 and SafePoint() then             Capture("space-info", "space-info-close")
  elseif phase=='space-info-close' then             Press("Escape", "space-info-back")
  elseif phase=='space-info-back' and stable>=3 and memory:read_u8(Address('g_modal'))==0 and SafePoint() then             Press("End", "list-end")
  elseif phase=='list-end' and stable>=3 and SafePoint() then Capture('list-end','list-up-key')
  elseif phase=='list-up-key' then Press('Up','list-up')
  elseif phase=='list-up' and stable>=3 and SafePoint() then Capture('list-up','list-home-key')
  elseif phase=='list-home-key' then Press('Home','list-home')
  elseif phase=='list-home' and stable>=3 and SafePoint() then Capture('list-home','owner-key')
  elseif phase=='owner-key' then Press('Down','owner-selected')
  elseif phase=='owner-selected' and stable>=3 and SafePoint() then Press('Enter','owner-files')
  elseif phase=='owner-files' and stable>=3 and SafePoint() and memory:read_u32(Address('g_state')+4)>65535 then
   local record=memory:read_u32(0xfe2)
   if access=='w' then
    assert(memory:read_u8(0xfe6)==2,'completed text and interrupted empty upload')
    local lost=record+72
    assert(memory:read_u32(lost+4)==0,'interrupted file remains empty')
    Save('file-state.json',string.format('{"id":%d,"size":%d,"tag":%d,"lost_id":%d}',memory:read_u16(record+68),memory:read_u32(record+4),memory:read_u16(record+70),memory:read_u16(lost+68)))
   else assert(memory:read_u8(0xfe6)==0,'empty native folder') end
   Capture('owner-files','owner-back')
  elseif phase=='owner-back' then Press('Escape','resume-usb')
  elseif phase=='resume-usb' then Press('U','restart')
  elseif phase=='restart' and stable>=3 and memory:read_u8(Address('g_active'))==1 and SafePoint() then
   assert(memory:read_u32(0x48b6)==Address('g_irqEntry'),'second ownership cycle')
   registers,ram={},{}
   for _,r in ipairs(names) do registers[r]=cpu.state[r].value end
 registers.PC=cpu.state.CURPC.value==0x426756 and 0x426752 or cpu.state.CURPC.value
   for i=0,4095 do ram[i]=memory:read_u8(scratch+i) end
   memory:write_u16(code,0x60fe);memory:write_u32(stack,code)
   memory:write_u32(stack+4,0x1a);memory:write_u32(stack+8,0);memory:write_u32(stack+12,scratch+1200)
   cpu.state.SR.value=0x2000;cpu.state.A5.value=base;cpu.state.SP.value=stack
   cpu.state.PC.value=flash+symbols.ProcessMessage;Next('kill-focus')
  elseif phase=='kill-focus' and AtLoop(0) then
   assert(memory:read_u8(Address('g_active'))==0,'KillFocus stopped USB')
   assert(memory:read_u32(0x48b6)==saved.callback,'KillFocus restored callback')
   assert(memory:read_u32(0xfffff304)&0x100000==saved.mask,'KillFocus restored mask')
   if not early then assert(memory:read_u16(0x20000e4)&1==0,'KillFocus disconnected') end
   Save('kill-focus-passed','active KillFocus released USB')
   -- Reuse this controlled call context for foreign-owner rejection.
   saved.controller={}
   for _,a in ipairs({0x200000c,0x2000014,0x2000016,0x20000d6,0x20000e4}) do saved.controller[a]=memory:read_u16(a) end
   saved.imr=memory:read_u32(0xfffff304)
   memory:write_u16(code,0x60fe);memory:write_u16(code+20,0x4e75)
   memory:write_u32(0x48b6,code+20);memory:write_u32(stack,code)
   cpu.state.SR.value=0x2700;cpu.state.A5.value=base;cpu.state.SP.value=stack
   cpu.state.PC.value=flash+symbols.UsbNeoStart;Next('foreign-owner')
  elseif phase=='foreign-owner' and AtLoop(0) then
   assert(cpu.state.D0.value&0xff==0,'foreign callback takeover refused')
   assert(memory:read_u32(0x48b6)==code+20,'foreign callback untouched')
   assert(memory:read_u32(0xfffff304)==saved.imr,'foreign owner IMR untouched')
   for a,v in pairs(saved.controller) do assert(memory:read_u16(a)==v,'foreign owner controller untouched') end
   -- A stale private owned flag cannot authorize restoring over a new owner.
   memory:write_u8(Address('g_owned'),1);memory:write_u32(stack,code)
   cpu.state.PC.value=flash+symbols.UsbNeoStop;cpu.state.SP.value=stack
   Next('foreign-stop')
  elseif phase=='foreign-stop' and AtLoop(0) then
   assert(cpu.state.D0.value&0xff==0,'stale stop refused')
   memory:write_u32(stack,code);cpu.state.SP.value=stack
   cpu.state.PC.value=flash+symbols.UsbNeoRecover;Next('foreign-recover')
  elseif phase=='foreign-recover' and AtLoop(0) then
   assert(cpu.state.D0.value==0xffffffff,'foreign recovery refused')
   assert(memory:read_u32(0x48b6)==code+20,'recovery preserves foreign callback')
   assert(memory:read_u32(0xfffff304)==saved.imr,'recovery preserves foreign IRQ mask')
   for a,v in pairs(saved.controller) do assert(memory:read_u16(a)==v,'recovery preserves foreign controller') end
   saved.folder=memory:read_u32(0x35ec);saved.fileCache=memory:read_u32(0x34d2)
   memory:write_u32(0x35ec,31);memory:write_u32(0x34d2,0x12345678)
   memory:write_u32(stack,code);memory:write_u32(stack+4,0);memory:write_u32(stack+8,1)
   cpu.state.SP.value=stack;cpu.state.PC.value=flash+symbols.UsbStart
   Next('foreign-session-start')
  elseif phase=='foreign-session-start' and AtLoop(0) then
   assert(cpu.state.D0.value&0xff==0,'foreign session start refused')
   assert(memory:read_u32(0x35ec)==31 and memory:read_u32(0x34d2)==0x12345678,'foreign start leaves file context untouched')
   memory:write_u8(Address('g_active'),1)
   memory:write_u32(stack,code);cpu.state.SP.value=stack
   cpu.state.PC.value=flash+symbols.UsbStop;Next('foreign-session-stop')
  elseif phase=='foreign-session-stop' and AtLoop(0) then
   assert(memory:read_u8(Address('g_active'))==0,'stale session forgotten')
            assert(
                memory:read_u8(Address("g_storageModel")) == 0,
                "storage queries disabled for foreign ownership"
            )
   assert(memory:read_u32(0x35ec)==31 and memory:read_u32(0x34d2)==0x12345678,'foreign file folder/cache untouched')
   assert(memory:read_u32(0x48b6)==code+20,'foreign session callback untouched')
   assert(memory:read_u32(0xfffff304)==saved.imr,'foreign session mask untouched')
   for a,v in pairs(saved.controller) do assert(memory:read_u16(a)==v,'foreign session controller untouched') end
   memory:write_u32(0x35ec,saved.folder);memory:write_u32(0x34d2,saved.fileCache)
   memory:write_u32(0x48b6,saved.callback)
   for i=0,4095 do memory:write_u8(scratch+i,ram[i]) end
   for _,r in ipairs(names) do cpu.state[r].value=registers[r] end
   Next('passed')
  elseif phase=='passed' then Save('passed','PASS Neo installed USB\n');machine:exit() end
 end)
 if not ok then Save('failure',tostring(err)..' PC='..string.format('%x',cpu.state.PC.value));print('FAIL '..tostring(err));machine:exit() end
end)
