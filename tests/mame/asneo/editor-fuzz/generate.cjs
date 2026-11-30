const fs=require('fs'),path=require('path'),fc=require('fast-check'),{spawn}=require('child_process'),readline=require('readline');
const dir=path.resolve(process.argv[2]),seed=Number(process.argv[3]||20261127),count=Number(process.argv[4]||2000);fs.mkdirSync(dir,{recursive:true});
const arbitrary=require('./arbitraries.cjs').scenario;
(async()=>{
 const child=spawn('/usr/bin/python3',[path.join(__dirname,'gtk-oracle.py')]);let pending;const lines=readline.createInterface({input:child.stdout});lines.on('line',line=>{const r=JSON.parse(line);if(pending){pending(r);pending=null}});child.stderr.on('data',x=>process.stderr.write(x));
 const oracle=spec=>new Promise(resolve=>{pending=resolve;child.stdin.write(JSON.stringify(spec)+'\n')});let output=[];
 try{
  const result=await fc.check(fc.asyncProperty(arbitrary,async spec=>{const r=await oracle(spec);if(!r.ok)throw Error(r.error);output.push({index:output.length,spec,steps:r.steps,edits:r.edits});if(output.length%100===0)console.log('GtkSourceView sequences',output.length)}),{seed,numRuns:count});
  if(result.failed){fs.writeFileSync(dir+'/generation-failure.json',JSON.stringify(result,(k,v)=>v instanceof Error?{message:v.message,stack:v.stack}:v,2));throw Error('Reference property failed; seed/path and shrunk counterexample saved')}
  const provenance={seed,count,reference:'installed libgtksourceview-4.so.0 (Mousepad backend), /usr/bin/python3 GI',fast_check:fc.__version};fs.writeFileSync(dir+'/cases.json',JSON.stringify({...provenance,cases:output}));fs.writeFileSync(dir+'/generation.json',JSON.stringify({...provenance,operations:output.reduce((n,c)=>n+c.steps.length,0)},null,2));console.log('PASS GtkSourceView',count,'sequences');
 }finally{child.stdin.end();lines.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
