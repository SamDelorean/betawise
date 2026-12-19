local machine=manager.machine;local cpu=machine.devices[':maincpu'];local mem=cpu.spaces.program
io.stdout:setvbuf('no');local lcd=dofile(lcd_module)
local frame,index,phase,start=0,1,'boot',0;local editor,flash,ram,probe,fuzz,target;local saved,original,samples,signature,mode
local scratch,stack,code=0x3f000,0x3fe00,0x3ff00
local regs={'D0','D1','D2','D3','D4','D5','D6','D7','A0','A1','A2','A3','A4','A5','A6','SP','PC','SR'}
local function eq(a,b,s)assert(a==b,(s or '')..string.format(' %x ~= %x',a,b))end
local function bytes(a,n)local t={};for i=0,n-1 do t[#t+1]=string.char(mem:read_u8(a+i))end;return table.concat(t)end
local function write(name,data)local f=assert(io.open(directory..'/'..name,'wb'));f:write(data);f:close()end
local function key(name)for row=0,15 do for _,f in pairs(machine.ioport.ports[':ROW'..row].fields)do if f.name:sub(1,#name+2)==name..' ['then return f end end end;error('key '..name)end
local events={};local function press(t,names)if type(names)=='string'then names={names}end;events[t]=function()for _,n in ipairs(names)do key(n):set_value(1)end end;events[t+4]=function()for _,n in ipairs(names)do key(n):clear_value()end end end
press(150,'Y');press(360,'Enter');press(700,{'Left Ctrl','Left Alt','Command','F'});press(850,'Home');press(920,'End');press(990,'Enter')
local function app(id)for i=1,31 do local p=mem:read_u32(0xe0a+4*i);if p>=0x400000 and p<0x800000 and mem:read_u16(p+20)==id then return p,mem:read_u32(0x355e+4*i),i end end end
local function save()saved={};for _,r in ipairs(regs)do saved[r]=cpu.state[r].value end;original=bytes(scratch,4096)end
local function restore()for i=1,#original do mem:write_u8(scratch+i-1,original:byte(i))end;for k,v in pairs(saved)do cpu.state[k].value=v end end
local function returned()return cpu.state.PC.value==code+2 or cpu.state.PC.value==code+4 end
local function launch()
 save();local f=assert(io.open(directory..'/batch-'..index..'.bin','rb'));local data=f:read('a');f:close();assert(#data<2048,'batch bound')
 for i=1,#data do mem:write_u8(scratch+4+i-1,data:byte(i))end
 mem:write_u32(scratch,#data);mem:write_u16(code,0xa244);mem:write_u16(code+2,0x60fe);mem:write_u32(stack,code+2);mem:write_u32(stack+4,target);mem:write_u32(stack+8,0xf0);mem:write_u32(stack+12,scratch);mem:write_u32(stack+16,code+8);mem:write_u32(code+8,0xffffffff)
 cpu.state.SP.value=stack;cpu.state.SR.value=saved.SR & 0xf8ff;cpu.state.PC.value=code;phase='call';start=frame
end
local got_tap,got_error
local records=assert(io.open(directory..'/records.bin','wb'));local report=assert(io.open(directory..'/steps.jsonl','w'))
local function record()
 local r=mem:read_u32(0x34d2);local n=mem:read_u32(r+4);assert(n<65536,'file bound');local b=bytes(mem:read_u32(r),n)
 records:write(string.pack('>I4I4',index,n),bytes(editor,94),b);records:flush()
 report:write(string.format('{"case":%d,"steps":%d,"error":%d,"caret":%d,"length":%d}\n',index,mem:read_u32(fuzz),mem:read_u32(fuzz+4),mem:read_u32(fuzz+8),mem:read_u32(fuzz+12)));report:flush()
 eq(mem:read_u32(fuzz+4),0,'fuzz error case '..index..' step '..mem:read_u32(fuzz));assert(cpu.state.D0.value~=0,'batch dispatch failed');eq(mem:read_u32(code+8),0,'batch return')
 eq(mem:read_u16(0x5c72),mem:read_u16(editor+60),'hardware cursor x');eq(mem:read_u16(0x5c74),mem:read_u16(editor+62),'hardware cursor y')
end
local function callmode(n)
 mem:write_u16(code,0xa018);mem:write_u16(code+2,0x60fe);mem:write_u32(stack,code+2);mem:write_u32(stack+4,n);cpu.state.SR.value=0x2700;cpu.state.SP.value=stack;cpu.state.PC.value=code
end
local function next_case()
 if index%100==0 then print('PASS sequences '..index)end
 index=index+1;if index>count then records:close();report:close();print('PASS guest fuzz '..count);machine:exit()else launch()end
end
local failed=false
emu.register_frame_done(function()
 if failed then return end;frame=frame+1
 local ok,err=pcall(function()
  assert(not got_error,got_error)
  if events[frame]then events[frame]()end
  local sig=lcd.refresh()
  if phase=='boot'and frame>1100 then
   flash,ram,target=app(0xa101);local _,awram=app(0xa000)
   if flash and ram and awram and mem:read_u32(ram+probe_offset)==0x4d445052 then
    editor=awram+0x12
    probe=ram+probe_offset
    fuzz=ram+fuzz_offset
    print('PASS firmware-dispatched fuzz driver')
    -- Only historical linkers allowed a GOT in applet RAM.
    if got_size>0 then
     got_tap=mem:install_write_tap(ram,ram+got_size-1,'watch_got',function(offset,data,mask)
      got_error=got_error or string.format('unexpected GOT write step=%d PC=%x addr=%x',
       mem:read_u32(fuzz),cpu.state.CURPC.value,offset)
     end)
    end
    launch()
   end
  elseif phase=='call'and returned()then
   record();restore()
   if sample_cases[index]then save();mode=mem:read_u8(0x48be);callmode(12);phase='hide';start=frame else next_case()end
  elseif phase=='hide'and returned()then eq(mem:read_u8(0x48be),12,'hide return');samples={};signature=nil;phase='sample'
  elseif phase=='sample'then
   if signature and sig~=signature then samples={}end;signature=sig;samples[#samples+1]=lcd.frame()
   if #samples==3 then lcd.save(directory..'/screen-'..index..'.lcd.json',samples);callmode(mode);phase='restore'end
  elseif phase=='restore'and returned()then eq(mem:read_u8(0x48be),mode,'cursor restore');restore();next_case()
  end
  assert(phase=='boot'and frame<1800 or phase~='boot'and frame-start<1200,string.format('bounded call deadline phase=%s PC=%x',phase,cpu.state.PC.value))
 end)
 if not ok then failed=true;print('FAIL '..tostring(err));if editor then local r=mem:read_u32(0x34d2);local n=mem:read_u32(r+4);if n<65536 then write('failure-file.bin',bytes(mem:read_u32(r),n))end;write('failure-editor.bin',bytes(editor,94));write('failure-probe.bin',bytes(probe,484));write('failure-stack.bin',bytes(cpu.state.SP.value,math.min(1024,0x80000-cpu.state.SP.value)));write('failure-registers.txt',string.format('PC=%x SP=%x A5=%x SR=%x',cpu.state.PC.value,cpu.state.SP.value,cpu.state.A5.value,cpu.state.SR.value));write('failure-fuzz.bin',bytes(fuzz,16));write('failure-got.bin',bytes(ram,512))end;records:close();report:close();machine:exit()end
end)
