-- Actual native foreground changes. RAM/message counters, never screen inference.
local machine=manager.machine;local cpu=machine.devices[':maincpu'];local m=cpu.spaces.program
local frame=0
local bootChoice,held,releaseAt
local bootSeen={}
local function key(name)
 for row=0,15 do for _,f in pairs(machine.ioport.ports[':ROW'..row].fields)do
  if f.name:sub(1,#name+2)==name..' ['then return f end
 end end
 error('missing key '..name)
end
local bootTap=m:install_read_tap(0x426466,0x426467,'memory-focus-bootstrap',function()
 local a=cpu.state.A4.value
 if a>0x400 and a<0x80000 then local q=m:read_u8(a);if q==0xf or q==0x69 then bootChoice=q end end
end)
local function base(id)
 for i=1,31 do local p=m:read_u32(0xe0a+4*i)
  if p>=0x400000 and p<0x800000 and m:read_u16(p+0x14)==id then return m:read_u32(0x355e+4*i)end
 end
 return 0
end
local function value(id,name)local b=base(id);return b~=0 and m:read_u32(b+fields[name]) or 0 end
local function wait(fn,label)
 local limit=frame+1200
 repeat if fn()then return end;assert(frame<limit,'deadline '..label);coroutine.yield()until false
end
local function idle()return cpu.state.PC.value==0x426758 and not held end
local function pulse(name)
 wait(function()return not held end,'released input')
 held=key(name);held:set_value(1);releaseAt=frame+6 -- specified native key pulse
 wait(function()return not held end,'key release')
 wait(idle,'native key wait')
end
local A,B=0xa1ed,0xa1ee
local function at(id,name)return base(id)+fields[name]end
local function set(id,name,v)m:write_u32(at(id,name),v)end
local function trace(id,off)return m:read_u32(at(id,'trace')+off)end
local function flag(id)return m:read_u8(at(id,'timer_record')+4)end
local events,booting,taps={},false,{}
local function event(s) if booting then events[#events+1]=s end end
local function tap(a,label,fn)
 taps[#taps+1]=m:install_read_tap(a,a+1,label,function()
  if booting then event(label);if fn then fn()end end
 end)
end
tap(0x41ffb6,'irq-reset')
tap(0x424670,'timer-init')
tap(0x42475c,'timer-cleared',function()
 for i=0,4 do
  local a=0x5d3c+14*i
  assert(m:read_u8(a)==0 and m:read_u16(a+2)==0 and m:read_u32(a+6)==0 and m:read_u32(a+10)==0,'timer slot not cleared')
 end
end)
tap(0x41f816,'usb-globals-init')
local function count(label)local n=0;for _,s in ipairs(events)do if s==label then n=n+1 end end;return n end
local function position(label)for i,s in ipairs(events)do if s==label then return i end end;return 0 end
local main=coroutine.create(function()
 wait(function()return base(A)~=0 and value(A,'init_count')==1 and idle()end,'native INIT')
 if value(A,'focus_count')==0 then pulse('Applets');pulse('Down');pulse('Enter')end
 wait(function()return value(A,'focus_count')==1 and idle()end,'A first focus')
 for _,id in ipairs({A,B})do
  local image=0
  for i=1,31 do local p=m:read_u32(0xe0a+4*i);if p>=0x400000 and p<0x800000 and m:read_u16(p+20)==id then image=p end end
  assert(image~=0,'probe header')
  tap(image+fields.BwProcessMessage,'dispatch-'..id,function()
   local msg=m:read_u32(cpu.state.SP.value+4)
   event(string.format('msg-%04x-%x',id,msg))
  end)
 end
 for _,target in ipairs({A,B})do
  set(A,'startupWanted',target);pulse('T')
  assert(value(A,'startupDispatched')==0 and value(A,'startupRead')==target and m:read_u16(0x35e6)==target,string.format('private settings write/read (public target zero refused): dispatched=%x read=%x RAM=%x',value(A,'startupDispatched'),value(A,'startupRead'),m:read_u16(0x35e6)))
  pulse('L');assert(value(A,'start_status')==0 and flag(A)==0xa5,'pending timer')
  local lostA,lostB=value(A,'lost_count'),value(B,'lost_count')
  local initA,initB=value(A,'init_count'),value(B,'init_count')
  local focused=value(target,'focus_count')
  -- Qualified retained-RAM main boot entry, not a physical latch model.
  events={};booting=true
  cpu.state.SR.value=0x2700;cpu.state.PC.value=0x410082
  wait(function()return value(target,'focus_count')==focused+1 and idle()end,'startup-selected focus')
  booting=false
  assert(m:read_u16(0x35e6)==target,'startup identity retained')
  assert(value(A,'lost_count')==lostA and value(B,'lost_count')==lostB,'restart delivered KillFocus')
  assert(value(A,'init_count')==initA and value(B,'init_count')==initB,'retained restart reinitialized applet RAM')
  assert(flag(A)==0xa5 and trace(A,16)==0,'restart notified abandoned timer')
  assert(position('irq-reset')>0 and position('timer-cleared')>position('timer-init'),'initialization ordering')
  local focus=string.format('msg-%04x-19',target)
  assert(position(focus)>position('timer-cleared') and position(focus)>position('usb-globals-init'),'focus before OS initialization')
  assert(count(string.format('msg-%04x-1a',A))==0 and count(string.format('msg-%04x-1a',B))==0,'delayed kill focus')
  print(string.format('PASS retained main restart to %04X: no KillFocus/INIT; IRQ/timer/USB initialization precedes SETFOCUS; pending timer discarded',target))
 end
 -- Let more than the old ten-second delay elapse; no wake-time catch-up.
 set(B,'observed_flag',at(A,'timer_record')+4)
 pulse('W');pulse('V')
 assert(flag(A)==0xa5 and trace(A,16)==0,'abandoned timer later fired')
 print('PASS old timer remains silent beyond its deadline after restart')
 print('PASS startup reentry complete');machine:exit()
end)
emu.register_frame_done(function()
 frame=frame+1
 assert(bootTap)
 if held and frame>=releaseAt then held:clear_value();held=nil end
 if bootChoice and not bootSeen[bootChoice] and not held then
  local name=bootChoice==0xf and 'Y' or 'Enter';held=key(name);held:set_value(1);releaseAt=frame+6;bootSeen[bootChoice]=true
 end
 if coroutine.status(main)=='dead'then return end
 local ok,err=coroutine.resume(main)
 if not ok then print(string.format('FAIL startup reentry %s PC=%x counts=%d/%d flags=%x/%x',tostring(err),cpu.state.PC.value,base(A)~=0 and trace(A,16)or 0,base(B)~=0 and trace(B,16)or 0,base(A)~=0 and flag(A)or 0,base(B)~=0 and flag(B)or 0));machine:exit()end
end)
