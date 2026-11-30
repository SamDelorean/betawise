// Shrink an isolated MAME failure with the same fast-check arbitrary/oracle.
const fs=require('fs'),path=require('path'),crypto=require('crypto'),{spawn}=require('child_process'),readline=require('readline'),fc=require('fast-check');
const args={};for(let i=2;i<process.argv.length;i++){const k=process.argv[i].replace(/^--/,'');args[k]=k==='terminal'?true:process.argv[++i]}
for(const k of ['failure','output','sdk-lib','font-image'])if(!args[k])throw Error('Missing --'+k);
const parent=path.resolve(args.failure),dir=path.resolve(args.output);fs.mkdirSync(dir,{recursive:false});
const source=JSON.parse(fs.readFileSync(parent+'/cases.json')),reports=fs.readFileSync(parent+'/steps.jsonl','utf8').trim().split('\n').map(JSON.parse),failed=reports.find(x=>x.error);
if(!failed)throw Error('No returned guest property failure to shrink (timeouts require diagnosis first)');
const original=source.cases[failed.case-1].spec,target=failed.error,history=args.history||'inline',arbitrary=require('./arbitraries.cjs').scenario;
if(!arbitrary.canShrinkWithoutContext(original))throw Error('Imported scenario is not shrinkable');
const child=spawn('/usr/bin/python3',[path.join(__dirname,'gtk-oracle.py')]);let pending;
readline.createInterface({input:child.stdout}).on('line',line=>{const r=JSON.parse(line);if(pending){clearTimeout(pending.timer);pending.resolve(r);pending=null}});
child.stderr.on('data',x=>process.stderr.write(x));child.on('exit',code=>{if(pending){pending.reject(Error('oracle exited '+code));pending=null}});
const oracle=spec=>new Promise((resolve,reject)=>{pending={resolve,reject,timer:setTimeout(()=>reject(Error('oracle timeout')),10000)};child.stdin.write(JSON.stringify(spec)+'\n')});
const signature=steps=>JSON.stringify(steps);let prefixes=[],passed=new Set(),attempts=0,hits=0,fatal;
async function test(spec){
 const r=await oracle(spec);if(!r.ok)throw Error(r.error);
 // The guest consumes records strictly in order and cannot observe future
 // records before failing. Reuse only an exact verified failing wire prefix.
 if(prefixes.some(p=>r.steps.length>=p.length&&signature(r.steps.slice(0,p.length))===p.signature)){hits++;return false}
 const sig=signature(r.steps);if(passed.has(sig)){hits++;return true}
 const n=++attempts,fixture=path.join(dir,'candidate-'+n+'.json'),out=path.join(dir,'trial-'+n);fs.writeFileSync(fixture,JSON.stringify({seed:source.seed,count:1,cases:[{index:0,spec,steps:r.steps,edits:r.edits}]}));
 const cmd=[path.resolve(__dirname,'../check-editor-fuzz.py'),'--cases',fixture,'--output',out,'--history',history,'--sdk-lib',path.resolve(args['sdk-lib']),'--font-image',path.resolve(args['font-image'])];if(args.terminal)cmd.push('--terminal');if(args['app-source'])cmd.push('--app-source',path.resolve(args['app-source']));
 const fd=fs.openSync(path.join(dir,'trial-'+n+'.log'),'w');const code=await new Promise(resolve=>{const p=spawn('/usr/bin/python3',cmd,{stdio:['ignore',fd,fd]});p.on('exit',resolve)});fs.closeSync(fd);
 if(code===0){passed.add(sig);console.log('Shrink trial',n,'passed');return true}
 const diagnostic=path.join(out,'failure-fuzz.bin');if(!fs.existsSync(diagnostic))throw Error('Infrastructure failure; inspect '+out);
 const data=fs.readFileSync(diagnostic),error=data.readUInt32BE(4),step=data.readUInt32BE(0);if(error!==target)throw Error('Different failure '+error+'; preserved at '+out);
 prefixes.push({length:step+1,signature:signature(r.steps.slice(0,step+1))});fs.writeFileSync(path.join(dir,'last-reproduced.json'),JSON.stringify({spec,steps:r.steps,error,step,trial:n},null,2));console.log('Shrink trial',n,'reproduced',error,'step',step);return false;
}
(async()=>{try{
 if(await test(original))throw Error('Failure did not reproduce in isolation; retain/replay its preceding session history');
 const result=await fc.check(fc.asyncProperty(arbitrary,async spec=>{try{return await test(spec)}catch(e){fatal=e;fc.pre(false)}}),{seed:source.seed,numRuns:1,examples:[[original]],maxSkipsPerRun:1,interruptAfterTimeLimit:Number(args['budget-ms']||120000)});
 if(fatal)throw fatal;if(!result.failed||!result.counterexample)throw Error('No reproducing counterexample returned');
 const minimal=result.counterexample[0],r=await oracle(minimal);if(await test(minimal))throw Error('Returned counterexample no longer reproduces');
 const output={seed:source.seed,path:result.counterexamplePath,interrupted:result.interrupted,shrinks:result.numShrinks,native_trials:attempts,exact_prefix_cache_hits:hits,expected_error:target,spec:minimal,cases:[{index:0,spec:minimal,steps:r.steps,edits:r.edits}]};fs.writeFileSync(dir+'/reduced.json',JSON.stringify(output,null,2));console.log('PASS reduced failure',JSON.stringify({shrinks:output.shrinks,native_trials:attempts,interrupted:output.interrupted,spec:minimal}));
 }finally{child.stdin.end()}})().catch(e=>{console.error(e);process.exitCode=1});
