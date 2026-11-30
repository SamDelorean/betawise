// Native Chromium textarea edits through CDP. No value/selection assignment after setup.
const fs=require('fs'),{spawn}=require('child_process'),WebSocket=require('ws');
const dir=process.argv[2], input=JSON.parse(fs.readFileSync(dir+'/input.json'));
const child=spawn('/usr/bin/chromium',['--headless','--no-sandbox','--disable-gpu','--remote-debugging-port=0','--user-data-dir='+dir+'/chromium-'+process.pid,'about:blank']);
process.on('SIGTERM',()=>{child.kill();process.exit(1)});let log='';child.stderr.on('data',x=>log+=x);
(async()=>{try{
 let endpoint;for(let i=0;i<200;i++){endpoint=log.match(/DevTools listening on (ws:\/\/\S+)/);if(endpoint)break;await new Promise(r=>setTimeout(r,25));}if(!endpoint)throw Error(log);
 const ws=new WebSocket(endpoint[1]);await new Promise(r=>ws.onopen=r);let id=0,pending=new Map();ws.onmessage=e=>{const m=JSON.parse(e.data);if(m.id){const p=pending.get(m.id);pending.delete(m.id);m.error?p[1](Error(JSON.stringify(m.error))):p[0](m.result);}};
 const call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{const n=++id;const deadline=setTimeout(()=>reject(Error("CDP timeout "+method)),10000);pending.set(n,[v=>{clearTimeout(deadline);resolve(v)},e=>{clearTimeout(deadline);reject(e)}]);ws.send(JSON.stringify({id:n,method,params,sessionId}));});
 const target=await call('Target.createTarget',{url:'about:blank'}),{sessionId}=await call('Target.attachToTarget',{targetId:target.targetId,flatten:true});
 const c=(m,p)=>call(m,p,sessionId),ev=async expression=>(await c('Runtime.evaluate',{expression,returnByValue:true})).result.value;
 await ev("document.body.innerHTML='<textarea id=t spellcheck=false></textarea>';t.focus()");if(input.start)await c('Input.insertText',{text:input.start});
 const key=async(key,code,vk)=>{await c('Input.dispatchKeyEvent',{type:key==='Enter'?'keyDown':'rawKeyDown',text:key==='Enter'?'\r':undefined,key,code,windowsVirtualKeyCode:vk});await c('Input.dispatchKeyEvent',{type:'keyUp',key,code,windowsVirtualKeyCode:vk});};
 const map={' ': 'Space','\n':'Enter','\\':'Backslash','-':'Minus','.':'Period',',':'Comma','/':'Slash',';':'Semicolon',"'":'Quote','`':'Grave','=':'Equals','[':'Left bracket',']':'Right bracket'};
 const shifted={'!':'1','@':'2','#':'3','$':'4','%':'5','^':'6','&':'7','*':'8','(':'9',')':'0','_':'Minus','+':'Equals','{':'Left bracket','}':'Right bracket',':':'Semicolon','"':'Quote','<':'Comma','>':'Period','?':'Slash','|':'Backslash','~':'Grave'};
 const neo=ch=>{if(map[ch])return map[ch];if(shifted[ch])return ['Left Shift',shifted[ch]];if(/[A-Z]/.test(ch))return ['Left Shift',ch];if(/[a-z0-9]/.test(ch))return ch.toUpperCase();throw Error('unsupported character '+JSON.stringify(ch));};
 let caret=input.start.length,expected=input.start,checks=[];if(input.start)checks.push({name:'Seed recorded window',keys:['End'],text:input.start,caret,seed_text:input.start});
 for(const [i,[pos,n,text]] of input.patches.entries()){
  if(i%20===0)console.log("Replay",i);const keys=[];const target=pos+n;
  while(caret!==target){const right=caret<target;await key(right?'ArrowRight':'ArrowLeft',right?'ArrowRight':'ArrowLeft',right?39:37);keys.push(right?'Right':'Left');caret+=right?1:-1;}
  for(let j=0;j<n;j++){await key('Backspace','Backspace',8);keys.push('Backspace');caret--;}
  for(const ch of text){if(ch==='\n')await key('Enter','Enter',13);else await c('Input.insertText',{text:ch});keys.push(neo(ch));caret++;}
  expected=expected.slice(0,pos)+text+expected.slice(pos+n);
  const state=await ev('({text:t.value,start:t.selectionStart,end:t.selectionEnd})');
  if(state.text!==expected||state.start!==caret||state.end!==caret)throw Error('browser mismatch at '+i+' '+JSON.stringify({state,expected,caret}));
  checks.push({name:'Recorded patch '+i,keys,text:state.text,caret,patch:[pos,n,text]});
 }
 fs.writeFileSync(dir+'/replay.json',JSON.stringify({provenance:input.provenance,browser:await call('Browser.getVersion'),method:'CDP arrow/Backspace/Enter key events; Input.insertText for literal typing (IME path)',checks},null,2));
 console.log('PASS Chromium',checks.length,'recorded patches');ws.close();
 }finally{child.kill();}})().catch(e=>{console.error(e);process.exitCode=1;});
