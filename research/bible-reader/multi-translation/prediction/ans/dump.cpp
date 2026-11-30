#include "build/predictor.hpp"
int main(int argc,char**argv){try{
 check(argc==4);Bytes old=read(argv[1]);unsigned family=u32(old,8),alphabet=u32(old,16),ms=u32(old,24);
 Predictor p=deserialize(Bytes(old.begin()+64,old.begin()+64+ms),family,alphabet);Input in=input(read(argv[2]));
 struct D{std::vector<uint16_t> value;std::vector<uint32_t> freq;};std::vector<D> nodes;std::map<const Dist*,unsigned> node;
 auto add=[&](const Dist& d,const Channel& c,bool base){D out;for(unsigned i=0;i<d.freq.size();++i)if(d.freq[i]){unsigned s=base?i:d.values[i];unsigned value=s==c.alphabet?65535:c.explicit_values?c.base.values[s]:s;out.value.push_back(value);out.freq.push_back(d.freq[i]);}node[&d]=nodes.size();nodes.push_back(std::move(out));};
 for(auto& [id,c]:p.channels){add(c.base,c,true);for(auto& [k,d]:c.contexts)add(d,c,false);}
 Bytes out={'B','W','T','A','P','E','0','1'};put32(out,family);put32(out,alphabet);put32(out,p.channels.size());put32(out,nodes.size());put32(out,in.chapters.size());
 for(auto& [id,c]:p.channels){put32(out,id);put32(out,node[&c.base]);put32(out,c.contexts.size());for(auto&[k,d]:c.contexts){p64(out,k);put32(out,node[&d]);}}
 for(auto& d:nodes){put32(out,d.value.size());for(unsigned i=0;i<d.value.size();++i){p16(out,d.value[i]);put32(out,d.freq[i]);}}
 for(auto& chapter:in.chapters){Bytes tape;unsigned count=0;traverse(chapter,family,alphabet,[&](unsigned ch,unsigned value,const State&s){auto&c=p.channels.at(ch);unsigned sym=c.explicit_values?std::lower_bound(c.base.values.begin(),c.base.values.end(),value)-c.base.values.begin():value;
  auto emit=[&](const Dist&d,unsigned actual){auto& n=nodes[node[&d]];auto it=std::find(n.value.begin(),n.value.end(),actual);check(it!=n.value.end());put32(tape,node[&d]);p16(tape,it-n.value.begin());++count;};
  for(auto k:features(family,ch,s)){auto it=c.contexts.find(k);if(it==c.contexts.end())continue;auto&d=it->second;auto jt=std::lower_bound(d.values.begin(),d.values.end(),sym);if(jt!=d.values.end()&&*jt==sym){emit(d,value);return;}emit(d,65535);break;}emit(c.base,value);
 });put32(out,count);out.insert(out.end(),tape.begin(),tape.end());}
 write(argv[3],out);std::cout<<"nodes "<<nodes.size()<<" chapters "<<in.chapters.size()<<"\n";
}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}
