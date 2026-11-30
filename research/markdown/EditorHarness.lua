local machine=manager.machine;local cpu=machine.devices[':maincpu'];local memory=cpu.spaces.program
io.stdout:setvbuf('no')
local lcd=dofile(lcd_module)
local function eq(a,b,why)assert(a==b,(why or '')..string.format(' %x ~= %x',a,b))end
local function dump(name,a,n)local f=assert(io.open(capture_directory..'/'..name,'wb'));local t={};for i=0,n-1 do t[#t+1]=string.char(memory:read_u8(a+i))end;f:write(table.concat(t));f:close()end
local function bytes(a,n)local t={};for i=0,n-1 do t[#t+1]=string.char(memory:read_u8(a+i))end;return table.concat(t)end
local function key(name)for row=0,15 do for _,f in pairs(machine.ioport.ports[':ROW'..row].fields)do if f.name:sub(1,#name+2)==name..' ['then return f end end end;error('key '..name)end
local frame,phase,index,probe,editor,last,stable,start=0,'boot',1,nil,nil,nil,0,0
local events={};local function press(t,names)if type(names)=='string'then names={names}end;events[t]=function()for _,n in ipairs(names)do key(n):set_value(1)end end;events[t+4]=function()for _,n in ipairs(names)do key(n):clear_value()end end end
press(150,'Y');press(360,'Enter');press(700,{'Left Ctrl','Left Alt','Command','F'});press(850,'Home');if not select_system_font then press(920,'End')end;press(990,'Enter')
local function app(id)for i=1,31 do local p=memory:read_u32(0xe0a+4*i);if p>=0x400000 and p<0x800000 and memory:read_u16(p+20)==id then return i,p,memory:read_u32(0x355e+4*i)end end end
local function source()
 if not source_from_file then return bytes(probe+92,memory:read_u32(probe+68))end
 local record=memory:read_u32(0x34d2);assert(record>=0x1000 and record<0x80000,'source file record')
 local base=memory:read_u32(record);local length=memory:read_u32(record+4)
 local first=memory:read_u32(editor+40);local lastgap=memory:read_u32(editor+44)
 local result={};local i=0;local flags=0
 while i<length and #result<255 do
  if i==first and lastgap>i then i=lastgap
  else
   local c=memory:read_u8(base+i)
   if c==0xbf then local n=memory:read_u8(base+i+1);assert(n>=4 and i+n<=length and memory:read_u8(base+i+n-2)==n and memory:read_u8(base+i+n-1)==0xbf,'history packet');i=i+n
   elseif c==0xb1 or c==0xb2 then local mask=memory:read_u8(base+i+1);if c==0xb1 then flags=flags|mask else flags=flags&~mask end;assert(i+2<length and memory:read_u8(base+i+2)==c,'source flags');i=i+3
   elseif c==0xb0 then assert(i+2<length and memory:read_u8(base+i+2)==c,'source escape');if flags&1==0 then result[#result+1]=string.char(memory:read_u8(base+i+1))end;i=i+3
   elseif c==0x8f then i=i+1 -- native inserted word-wrap marker, not a source glyph
   else if flags&1==0 then result[#result+1]=string.char(c==0x81 and 32 or c)end;i=i+1 end
  end
 end
 return table.concat(result)
end
local original_fonts
local held,mods,keyindex,sequence,baseline,hold_for
local function_taps={};local function_returns={}
local native_pending,native_callback_count
local perf,timing_tap,full_timing_tap;local timings={};local full_timings={}
local work_tap;local work_events={}
local seed_begin
local pressure_begin
local function begin_keys()
 local check=checks[index]
 if (check.pressure_keep or check.release_pressure)and not check.pressure_done then pressure_begin(check);return end
 if check.seed_text and not check.seed_done then seed_begin(check.seed_text);return end
 if check.seed then memory:write_u32(seed,check.seed)end;if check.command~=nil then memory:write_u32(probe+8,check.command)end
 sequence=check.keys;keyindex=1;phase=#sequence==0 and 'wait'or 'press';start=frame;baseline=memory:read_u32(probe+28)
end
local saved,ram,original_mode,samples,sample_sig
local companion_flash,companion_ram,pressure_saved,pressure_ram,pressure_stack,pressure_return,pressure_id
pressure_begin=function(check)
 pressure_saved={};for _,r in ipairs({"D0","D1","D2","D3","D4","D5","D6","D7","A0","A1","A2","A3","A4","A5","A6","SP","PC","SR"})do pressure_saved[r]=cpu.state[r].value end
 pressure_stack=cpu.state.SP.value-2048;pressure_ram={};for i=0,2047 do pressure_ram[i]=memory:read_u8(pressure_stack+i)end
 start=frame;pressure_return=companion_flash+stop_offset;local sp=pressure_stack+1800;memory:write_u32(sp,pressure_return);memory:write_u32(sp+4,check.release_pressure and pressure_id or check.pressure_keep)
 cpu.state.A5.value=companion_ram;cpu.state.SP.value=sp;cpu.state.PC.value=companion_flash+(check.release_pressure and release_offset or pressure_offset);phase="pressure_call"
end
local scratch,code,stack=0x3f000,0x3ff00,0x3fe00
local regs={'D0','D1','D2','D3','D4','D5','D6','D7','A0','A1','A2','A3','A4','A5','A6','SP','PC','SR'}
local function callmode(n)memory:write_u16(code,0xa018);memory:write_u16(code+2,0x60fe);memory:write_u32(stack,code+2);memory:write_u32(stack+4,n);cpu.state.SR.value=0x2700;cpu.state.SP.value=stack;cpu.state.PC.value=code end
local function returned()return cpu.state.PC.value==code+2 or cpu.state.PC.value==code+4 end
-- Large-document setup uses real scanner APIs and at most 512 payload bytes.
-- It is test-only guest injection, preserving the same registers/scratch as capture.
local seed_text,seed_pos,seed_count,seed_stage
local seed_scan=scratch+0x800
local function seed_call(op,args)
 memory:write_u16(code,op);memory:write_u16(code+2,0x60fe);memory:write_u32(stack,code+2)
 for i,v in ipairs(args)do memory:write_u32(stack+4*i,v)end
 cpu.state.SR.value=0x2700;cpu.state.SP.value=stack;cpu.state.PC.value=code;phase='seed_call'
end
local function seed_insert()
 seed_count=math.min(512,#seed_text-seed_pos)
 for i=1,seed_count do memory:write_u8(scratch+i-1,seed_text:byte(seed_pos+i))end
 seed_stage='insert';seed_call(0xa2d4,{seed_scan,scratch,seed_count,1})
end
seed_begin=function(text)
 saved={};ram={};for _,r in ipairs(regs)do saved[r]=cpu.state[r].value end
 for i=0,4095 do ram[i]=memory:read_u8(scratch+i)end
 seed_text=text;seed_pos=0;seed_stage='init';seed_call(0xa2c8,{editor,seed_scan,0})
end
local function seed_returned()
 if seed_stage=='read'then eq(cpu.state.D0.value,seed_count,'seed scan count')else eq(cpu.state.D0.value,0,'seed API status')end
 if seed_stage=='init'then seed_insert()
 elseif seed_stage=='insert'then seed_stage='read';seed_call(0xa2cc,{seed_scan,seed_count,0,0,1,0,0,0,1,0})
 elseif seed_stage=='read'then
  seed_pos=seed_pos+seed_count
  if seed_pos<#seed_text then seed_insert()else seed_stage='position';seed_call(0xa2d8,{seed_scan,0})end
 else
  for i=0,4095 do memory:write_u8(scratch+i,ram[i])end
  for _,r in ipairs(regs)do cpu.state[r].value=saved[r]end
  checks[index].seed_done=true;begin_keys()
 end
end
local function capture()
 local check=checks[index]
 if companion_disabled then eq(memory:read_u32(perf),native_callback_count,'companion received an event while disabled');eq(memory:read_u32(editor-0x12+0x16a),0,'companion stays disabled')end
 if preserve_fonts then for j=0,3 do eq(memory:read_u32(editor+78+4*j),original_fonts[j+1],'selected font preserved')end end
 local x,y=memory:read_u16(editor+60),memory:read_u16(editor+62)
 if check.preview==1 then eq(memory:read_u8(0x48be),12,'preview cursor hidden');assert(memory:read_u16(0x5c72)<264 and memory:read_u16(0x5c74)<64,'hidden overlay cursor bounds')else eq(memory:read_u16(0x5c72),x,'cursor x');eq(memory:read_u16(0x5c74),y,'cursor y')end;assert(x<264 and y<64,'cursor bounds')
 if check.x then eq(x,check.x,'expected cursor x')end
 if check.y then eq(y,check.y,'expected cursor y')end
 if check.selection then assert(memory:read_u16(editor+54)~=0,'selection absent')end
 if cache_offset then dump(string.format('cache-%02d.bin',index),probe-probe_offset+cache_offset,20)end
 local record=memory:read_u32(0x34d2)
 assert(record>=0x1000 and record<0x80000,'current record')
 local n=memory:read_u32(record+4);assert(memory:read_u32(editor+40)<=memory:read_u32(editor+44) and memory:read_u32(editor+44)<=n,'invalid editor gap');if check.require_gap_sentinel then assert(memory:read_u32(editor+40)<memory:read_u32(editor+44),'native gap sentinel exhausted')end;assert(n<(file_bound or 4096),'file bound');dump(string.format('file-%02d.bin',index),memory:read_u32(record),n)
 if history_offset and history_offset~=0 then dump(string.format('history-%02d.bin',index),probe-probe_offset+history_offset,40)end
 if perf_offset and perf_offset~=0 then dump(string.format('perf-%02d.bin',index),perf,32)end
 dump(string.format('editor-%02d.bin',index),editor,94);dump(string.format('probe-%02d.bin',index),probe,484)
 local f=assert(io.open(string.format('%s/state-%02d.json',capture_directory,index),'w'))
 f:write(string.format('{"x":%d,"y":%d,"length":%d,"caret":%d,"gap_start":%d,"gap_end":%d,"flags":%d,"viewport":%d,"selection":%d,"hotkeys":%d,"preview":%d}',x,y,n,memory:read_u32(editor+36),memory:read_u32(editor+40),memory:read_u32(editor+44),memory:read_u16(editor+28),memory:read_u32(editor+24),memory:read_u16(editor+54),memory:read_u32(probe+28),memory:read_u32(probe+32)));f:close()
 if check.empty_file then
  eq(memory:read_u16(editor+54),0,'selection cleared');eq(memory:read_u16(editor+28),0,'caret styles cleared')
  local raw=bytes(memory:read_u32(record),n);local first=memory:read_u32(editor+40);local lastgap=memory:read_u32(editor+44)
  assert(source()=='','visible source not empty')
 end
 if check.same_size then eq(memory:read_u32(probe+44),memory:read_u32(probe+72),'same size');eq(memory:read_u32(probe+48),memory:read_u32(probe+76),'same caret');eq(memory:read_u32(probe+52),memory:read_u32(probe+80),'same gap start');eq(memory:read_u32(probe+56),memory:read_u32(probe+84),'same gap end')end
 if check.clip then local len=memory:read_u32(probe+348);assert(bytes(probe+352,len)==check.clip,'clipboard text mismatch')end
 if check.raw_keyboard then
  local raw=bytes(memory:read_u32(record),n):gsub(string.char(0xa7),'')
  assert(raw:find(string.char(0xb0,0xb1,0xb0),1,true),'keyboard B1 not escaped')
  assert(raw:find(string.char(0xb0,0xb2,0xb0),1,true),'keyboard B2 not escaped')
 end
 saved={};ram={};for _,r in ipairs(regs)do saved[r]=cpu.state[r].value end;for i=0,4095 do ram[i]=memory:read_u8(scratch+i)end
 original_mode=memory:read_u8(0x48be);callmode(12);phase='hide'
end
local failed=false
emu.register_frame_done(function()
 if failed then return end;frame=frame+1
 local ok,err=pcall(function()
 if companion_disabled and editor then memory:write_u32(editor-0x12+0x16a,0);memory:write_u8(editor-0x12+0x172,0)end
 if events[frame]then events[frame]()end
 assert(frame<18000,'overall deadline')
 local sig=lcd.refresh();stable=sig==last and stable+1 or 1;last=sig
 if phase=='boot'and frame>1100 then
  local i,p,a=app(shortcut_mode and 0xa006 or private_probe_id)
  if i and a>0 and memory:read_u32(a+probe_offset)==0x4d445052 then
   companion_flash=p;companion_ram=a;probe=a+probe_offset;perf=a+(perf_offset or 0);seed=a+(seed_offset or 0)
   if perf_offset and perf_offset~=0 then timing_tap=memory:install_write_tap(perf+28,perf+29,'markdown_timing',function(offset,data,mask)
    if mask~=0 then timings[#timings+1]={check=index,key=keyindex,phase=data,time=machine.time:as_double(),message=memory:read_u32(perf+20),param=memory:read_u32(perf+24)}end
   end)end
   if not companion_disabled and history_phase_offset and history_phase_offset~=0 then full_timing_tap=memory:install_write_tap(a+history_phase_offset,a+history_phase_offset+1,'undo_timing',function(offset,data,mask)
    if mask~=0 then full_timings[#full_timings+1]={check=index,key=keyindex,phase=data,time=machine.time:as_double(),message=memory:read_u32(perf+20),param=memory:read_u32(perf+24)}end
   end)end
   if work_offset and work_offset~=0 then work_tap=memory:install_write_tap(a+work_offset,a+work_offset+1,'work_stages',function(offset,data,mask)
    if mask~=0 then work_events[#work_events+1]={check=index,key=keyindex,phase=data,time=machine.time:as_double(),message=0,param=0}end
   end)end
   local ai,ap,aa=app(0xa000);editor=aa+0x12
   eq(memory:read_u32(p+16)&1,1,'hidden companion');eq(memory:read_u32(aa+0x16a),shortcut_mode and 0 or i,'AlphaWord companion lookup')
   assert(memory:read_u16(editor)~=0,'editor missing')
   original_fonts={};for j=0,3 do original_fonts[j+1]=memory:read_u32(editor+78+4*j)end
   if system_font then
    assert(original_fonts[1]>=0x400000 and original_fonts[1]<0x800000,'System font is firmware-owned')
    for j=2,4 do eq(original_fonts[j],original_fonts[1],'System fallback faces')end
   else
    eq(memory:read_u8(original_fonts[1]),font_height,'font selection')
    local seen={};for j=1,4 do local face=original_fonts[j];assert(face~=0 and not seen[face],'distinct font faces');seen[face]=true end
   end
   if companion_disabled then
    local _,awflash=app(0xa000);local native_call=awflash+0xd6a;local native_finish=awflash+0xd6e
    eq(memory:read_u16(native_call),0x4ebb,'native editor call');eq(memory:read_u16(native_finish),0x4fef,'native editor return')
    local function watch_return(ret)
     if function_returns[ret]then return end
     function_returns[ret]=memory:install_read_tap(ret,ret+1,'timed_return_'..ret,function()
      local cur=cpu.state.CURPC.value
      if native_pending and ret==native_finish and cur~=native_call then
       full_timings[#full_timings+1]={check=native_pending.check,key=native_pending.key,phase=2,time=machine.time:as_double(),message=native_pending.message,param=native_pending.param};native_pending=nil
      end
     end)
    end
    if companion_disabled then
     function_taps[#function_taps+1]=memory:install_read_tap(native_call,native_call+1,'native_key_entry',function()
      if not native_pending then
       native_pending={check=index,key=keyindex,phase=1,time=machine.time:as_double(),message=0x1000001,param=cpu.state.D7.value};full_timings[#full_timings+1]=native_pending;watch_return(native_finish)
      end
     end)
    end
   end
   if companion_disabled then native_callback_count=memory:read_u32(perf);memory:write_u32(aa+0x16a,0);memory:write_u8(aa+0x172,0)end
   print('PASS hidden companion discovery, live editor and selected font');begin_keys()
  end
 elseif phase=='pressure_call'and frame-start>900 then error(string.format('pressure deadline PC=%x SP=%x return=%x',cpu.state.PC.value,cpu.state.SP.value,pressure_return))
 elseif phase=='pressure_call'and(cpu.state.PC.value==pressure_return or cpu.state.PC.value==pressure_return+2)then
  local result=cpu.state.D0.value
  if checks[index].release_pressure then eq(result,0,'release pressure')else assert(result>0 and result<0x80000000,'allocate pressure filler');pressure_id=result end
  for i=0,2047 do memory:write_u8(pressure_stack+i,pressure_ram[i])end;for r,v in pairs(pressure_saved)do cpu.state[r].value=v end
  checks[index].pressure_done=true;begin_keys()
 elseif phase=='seed_call'and returned()then seed_returned()
 elseif phase=='press'and frame-start>(checks[index].key_deadline or 600) then error(string.format('keypress deadline check=%d key=%d PC=%x',index,keyindex,cpu.state.PC.value))
 elseif phase=='press'and frame-start>=8 and stable>=2 and cpu.state.PC.value==0x426758 then
  local names=sequence[keyindex];hold_for=4;if type(names)=='table'and names.names then hold_for=names.frames or 4;names=names.names end;if type(names)=='string'then names={names}end
  held={};for _,n in ipairs(names)do local f=key(n);f:set_value(1);held[#held+1]=f end
  phase='release';start=frame
 elseif phase=='release'and frame-start>=hold_for then
  for _,f in ipairs(held)do f:clear_value()end
  keyindex=keyindex+1;start=frame;stable=0;last=nil
  phase=keyindex<=#sequence and 'press'or 'wait'
 elseif phase=='wait'then
  if frame%120==0 then print('WAIT',index,string.format('%x',cpu.state.PC.value),memory:read_u32(probe+12),memory:read_u32(probe+28))end
  assert(frame-start<(checks[index].wait_frames or 600),string.format('checkpoint %d PC=%x SP=%x stage=%d',index,cpu.state.PC.value,cpu.state.SP.value,memory:read_u32(probe+12)))
  if frame-start>8 and stable>=3 and cpu.state.PC.value==0x426758 and (checks[index].automatic or memory:read_u32(probe+28)>baseline) then
   local check=checks[index];eq(memory:read_u32(probe+16),check.expected_error or 0,'probe operation')
   if check.text then assert(source()==check.text,'source mismatch '..source())end
   if check.reply_message then eq(memory:read_u32(probe+12),check.reply_message,'shortcut callback message')end
   if check.preview~=nil then eq(memory:read_u32(probe+32),check.preview,'preview state')end
   capture()
  end
 elseif phase=='hide'and returned()then eq(memory:read_u8(0x48be),12,'hide return');samples={};sample_sig=nil;phase='sample'
 elseif phase=='sample'then
  if sample_sig and sig~=sample_sig then samples={}end
  sample_sig=sig;samples[#samples+1]=lcd.frame()
  if #samples==3 then lcd.save(string.format('%s/checkpoint-%02d.lcd.json',capture_directory,index),samples);callmode(original_mode);phase='restore'end
 elseif phase=='restore'and returned()then
  eq(memory:read_u8(0x48be),original_mode,'restore return');for i=0,4095 do memory:write_u8(scratch+i,ram[i])end;for _,r in ipairs(regs)do cpu.state[r].value=saved[r]end
  print('PASS checkpoint '..index..' '..checks[index].name);index=index+1
  if index>#checks then local wf=assert(io.open(capture_directory..'/work-timings.json','w'));wf:write('[');for j,t in ipairs(work_events)do if j>1 then wf:write(',')end;wf:write(string.format('{"check":%d,"key":%d,"phase":%d,"time":%.9f}',t.check,t.key,t.phase,t.time))end;wf:write(']');wf:close();local hf=assert(io.open(capture_directory..'/history-timings.json','w'));hf:write('[');for j,t in ipairs(full_timings)do if j>1 then hf:write(',')end;hf:write(string.format('{"check":%d,"key":%d,"phase":%d,"time":%.9f,"message":%d,"param":%d}',t.check,t.key or 0,t.phase,t.time,t.message,t.param))end;hf:write(']');hf:close();local f=assert(io.open(capture_directory..'/timings.json','w'));f:write('{\"events\":[');for j,t in ipairs(timings)do if j>1 then f:write(',')end;f:write(string.format('{\"check\":%d,\"key\":%d,\"phase\":%d,\"time\":%.9f,\"message\":%d,\"param\":%d}',t.check,t.key or 0,t.phase,t.time,t.message,t.param))end;f:write(']}');f:close();print('PASS AlphaWord companion editor suite');machine:exit()else begin_keys()end
 end
 end)
 if not ok then failed=true;print('FAIL '..phase..' '..tostring(err));if probe then local r=memory:read_u32(0x34d2);if r>=0x1000 and r<0x80000 then local n=memory:read_u32(r+4);if n<(file_bound or 32768)then dump('failure-file.bin',memory:read_u32(r),n)end end;if perf_offset and perf_offset~=0 then dump('failure-perf.bin',perf,32)end;dump('failure-probe.bin',probe,484);dump('failure-editor.bin',editor,94);dump('failure-stack.bin',cpu.state.SP.value,math.min(512,0x80000-cpu.state.SP.value))end;machine:exit()end
end)
