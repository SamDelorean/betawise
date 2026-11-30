local machine=manager.machine;local cpu=machine.devices[':maincpu'];local m=cpu.spaces.program
io.stdout:setvbuf('no')
local function key(name)for row=0,15 do for _,f in pairs(machine.ioport.ports[':ROW'..row].fields)do if f.name:sub(1,#name+2)==name..' ['then return f end end end;error('key '..name)end
local function app(id)for i=1,31 do local p=m:read_u32(0xe0a+4*i);if p>=0x400000 and p<0x800000 and m:read_u16(p+20)==id then return m:read_u32(0x355e+4*i)end end end
local function bytes(a,n)local s={};for i=0,n-1 do s[#s+1]=string.char(m:read_u8(a+i))end;return table.concat(s)end
local editor,record
local function source()
 if not editor then return ''end
 record=record or m:read_u32(0x34d2);assert(record>0 and record<0x80000,'file record')
 local b,n=m:read_u32(record),m:read_u32(record+4)
 local gs,ge=m:read_u32(editor+40),m:read_u32(editor+44)
 if not(b>0 and b+n<=0x80000 and gs<=ge and ge<=n)then return nil end
 local s=bytes(b,gs)..bytes(b+ge,n-ge)
 return (s:gsub(string.char(0x8f),''):gsub(string.char(0x81),' '))
end
local frame,phase,step,ki,start=0,'boot',1,1,0
local held={};local old,addr,state,events,tap
local f=assert(io.open(output..'/coverage.jsonl','w'))
local function quote(s)return '"'..s:gsub('[%z\1-\31\127-\255\\"]',function(c)return string.format('\\u%04x',c:byte())end)..'"'end
local previous='';local lastpost='';local coverage={};local escaped=0
local function sample(kind,op,depth,extra)
 local s=source();f:write('{"kind":'..quote(kind)..',"step":'..step..',"opcode":'..(op or 0)..',"depth":'..(depth or 0)..',"text":'..(s and quote(s)or 'null')..',"extra":'..(extra or 0)..'}\n');f:flush();return s
end
local function install()
 -- Test-only reserved applet RAM, discovered by its fixture ID.
 addr=assert(app(0xa1ef),'observer RAM fixture')+0x1000;state=addr+state_offset;events=addr+events_offset
 assert(#blob<0x6000,'observer extent');old=m:read_u32(0x28)
 for i,v in ipairs(blob)do m:write_u8(addr+i-1,v)end
 m:write_u32(state,old)
 if hooked then
  tap=m:install_write_tap(state+10,state+11,'persistent_events',function(offset,data,mask)
   local n=data&0xffff
   if n==0 then return end
   assert(n<=512,'trace index');local e=events+(n-1)*32
   local op,post,depth=m:read_u32(e),m:read_u32(e+4),m:read_u32(e+8)
   local s=sample(post==0 and 'entry'or'return',op,depth,m:read_u32(e+28))
   if post==0 and depth==0 and s and lastpost and s~=lastpost then escaped=escaped+1;sample('escaped-before-entry',op,depth)end
   if post==1 then if s then lastpost=s end;coverage[op]=(coverage[op]or 0)+1 end
  end)
  m:write_u32(0x28,addr)
 end
 previous=source();lastpost=previous
end
local function begin()ki=1;phase='press';start=frame;print('STEP',step,steps[step][1])end
emu.register_frame_done(function()
 frame=frame+1
 local ok,err=pcall(function()
 assert(frame<10500,'overall deadline')
 if frame%1000==0 then print('PROGRESS',frame,phase,string.format('%x',cpu.state.PC.value),app(0xa000),app(0xa1ef))end
 if frame==150 then key('Y'):set_value(1)elseif frame==154 then key('Y'):clear_value()elseif frame==360 then key('Enter'):set_value(1)elseif frame==364 then key('Enter'):clear_value()end
 if phase=='boot'and frame>1100 then
  local aw=app(0xa000)
  if aw and aw>0 and m:read_u16(aw+0x12)>0 then editor=aw+0x12;assert(m:read_u32(aw+0x16a)==0,'unexpected CoWriter');install();begin()end
 elseif phase=='press'and frame-start>=12 and cpu.state.PC.value==0x426758 then
  local names=steps[step][2][ki]
  if not names then phase='settle';start=frame else
   if type(names)=='string'then names={names}end
   held={};for _,n in ipairs(names)do local k=key(n);k:set_value(1);held[#held+1]=k end;phase='release';start=frame
  end
 elseif phase=='release'and frame-start>=4 then
  for _,k in ipairs(held)do k:clear_value()end;held={};ki=ki+1;phase='press';start=frame
 elseif phase=='settle'then
  local expected=steps[step][3];local s=source()
  if frame-start>60 and cpu.state.PC.value==0x426758 and s and (not expected or s==expected)then
   if hooked then assert(m:read_u32(state+4)==0,'wrapper still active');assert(m:read_u32(state+12)==0,'observer overflow')end
   local raw=assert(io.open(output..'/checkpoint-'..step..'.bin','wb'));raw:write(bytes(editor,0x5e));raw:write(bytes(m:read_u32(record),m:read_u32(record+4)));raw:close()
   sample('checkpoint');print('CHECKPOINT',step,string.format('%q',s),'caret',m:read_u32(editor+36),'gap',m:read_u32(editor+40),m:read_u32(editor+44))
   if hooked then m:write_u32(state+8,0)end
   step=step+1
   if step>#steps then
    if hooked then assert(m:read_u32(0x28)==addr);m:write_u32(0x28,old)end
    assert(m:read_u32(0x28)==old);assert(escaped==0,'unbracketed document mutation');f:close();print('PASS persistent UI coverage','escaped',escaped)
    for op,n in pairs(coverage)do print('COVERAGE',string.format('%x',op),n)end
    phase='done';machine:exit()
   else begin()end
  elseif frame-start>600 then error('checkpoint deadline expected '..tostring(expected)..' got '..string.format('%q',s or '<unstable gap>'))end
 end
 if editor and phase~='done'then
  local s=source()
  if s and s~=previous then
   if hooked and s~=lastpost and m:read_u32(state+4)==0 then escaped=escaped+1;sample('escaped')end
   previous=s
  end
 end
 end)
 if not ok then print('FAIL persistent UI',err,'PC',string.format('%x',cpu.state.PC.value));if old then m:write_u32(0x28,old)end;f:close();phase='done';machine:exit()end
end)
