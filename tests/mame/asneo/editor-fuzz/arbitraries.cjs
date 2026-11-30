const fc=require('fast-check');
const text=()=>fc.array(fc.constantFrom(...'ab huxy.*_`#-9'),{minLength:1,maxLength:3}).map(a=>a.join(''),s=>{if(typeof s!=='string')throw Error('expected string');return s.split('')});
const action=fc.record({kind:fc.integer({min:1,max:3}),pos:fc.nat(1000),n:fc.integer({min:1,max:3}),text:text()});
const walk=fc.record({kind:fc.integer({min:0,max:4}),pos:fc.nat(1000),n:fc.integer({min:1,max:3}),text:text()});
exports.scenario=fc.record({edits:fc.array(action,{minLength:2,maxLength:5}),walk:fc.array(walk,{minLength:0,maxLength:5})});
