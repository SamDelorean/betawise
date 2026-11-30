const {spawn}=require('child_process');
const WebSocket=require('ws');
exports.launch=async function(dir){
 const child=spawn('/usr/bin/chromium',['--headless','--no-sandbox','--disable-gpu','--remote-debugging-port=0','--user-data-dir='+dir+'/chromium-'+process.pid,'about:blank']);
 let log='';child.stderr.on('data',x=>log+=x);process.on('exit',()=>child.kill());
 let endpoint;for(let i=0;i<400;i++){endpoint=log.match(/DevTools listening on (ws:\/\/\S+)/);if(endpoint)break;await new Promise(r=>setTimeout(r,25));}if(!endpoint){child.kill();throw Error(log);}
 const ws=new WebSocket(endpoint[1]);await new Promise((resolve,reject)=>{ws.onopen=resolve;ws.onerror=reject});let id=0,pending=new Map();
 ws.onmessage=e=>{const m=JSON.parse(e.data);if(m.id){const p=pending.get(m.id);pending.delete(m.id);if(p)m.error?p[1](Error(JSON.stringify(m.error))):p[0](m.result);}};
 const call=(method,params={},sessionId)=>new Promise((resolve,reject)=>{const n=++id,t=setTimeout(()=>reject(Error('CDP timeout '+method)),15000);pending.set(n,[v=>{clearTimeout(t);resolve(v)},e=>{clearTimeout(t);reject(e)}]);ws.send(JSON.stringify({id:n,method,params,sessionId}));});
 const target=await call('Target.createTarget',{url:'about:blank'}),{sessionId}=await call('Target.attachToTarget',{targetId:target.targetId,flatten:true});
 return {send:(method,params)=>call(method,params,sessionId),version:await call('Browser.getVersion'),evaluate:async expression=>{const r=await call('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true},sessionId);if(r.exceptionDetails)throw Error(JSON.stringify(r.exceptionDetails));return r.result.value},close:()=>{ws.close();child.kill()}};
};
