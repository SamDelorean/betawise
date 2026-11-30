// Host-only source-conditioned predictor. Arithmetic primitive is the existing
// tested integer codec. Decoder receives the saved archive and source IDs only.
#define main historical_context_main
#include "../../context_codec.cpp"
#undef main
#include <cmath>
#include <array>
#include <queue>
#include <unordered_map>
#include <memory>
#include <string>
static void p16(Bytes& b,unsigned v){b.push_back(v>>8);b.push_back(v);}
static void p64(Bytes& b,uint64_t v){put32(b,v>>32);put32(b,v);}
static uint64_t r64(const Bytes& b,size_t p){return (uint64_t(u32(b,p))<<32)|u32(b,p+4);}
struct Action{unsigned kind,n;};
struct Chapter{Seq source,target;std::vector<Action> actions;unsigned capacity=0,raw=0;};
struct Input{unsigned alphabet;std::vector<Chapter> chapters;};
static Input input(const Bytes& b,bool source_only=false){
    size_t p=0;Input in;in.alphabet=u32(b,p);p+=4;unsigned nc=u32(b,p);p+=4;
    auto sequence=[&](){unsigned n=u32(b,p);p+=4;Seq s;for(unsigned i=0;i<n;++i,p+=2){s.push_back(u16(b,p));check(s.back()<in.alphabet);}return s;};
    for(unsigned i=0;i<nc;++i){Chapter c;c.source=sequence();if(!source_only){c.target=sequence();unsigned n=u32(b,p);p+=4;for(unsigned j=0;j<n;++j){unsigned k=b.at(p++),v=u16(b,p);p+=2;c.actions.push_back({k,v});}c.capacity=u16(b,p);c.raw=u16(b,p+2);p+=4;}in.chapters.push_back(std::move(c));}check(p==b.size());return in;
}
struct State{
    const Seq& source;unsigned pos=0,prev,prev2,bos,previous_op=4,op=4;
    explicit State(const Seq& s,unsigned alphabet):source(s),prev(alphabet+1),prev2(alphabet+1),bos(alphabet+1){}
    unsigned current()const{return pos<source.size()?source[pos]:bos-1;}
    unsigned left()const{return pos?source[pos-1]:bos;}
    unsigned next()const{return pos+1<source.size()?source[pos+1]:bos-1;}
    void emit(unsigned w){prev2=prev;prev=w;}
};
static uint64_t key(unsigned tag,unsigned a,unsigned b=0,unsigned c=0){check(a<65536&&b<65536&&c<65536);return (uint64_t(tag)<<48)|(uint64_t(a)<<32)|(uint64_t(b)<<16)|c;}
static std::vector<uint64_t> features(unsigned family,unsigned channel,const State& s){
    if(family==0||family==6)return {};
    if(family==1)return {key(1,s.prev)};
    if(family==2)return {key(2,s.prev2,s.prev),key(1,s.prev)};
    if(channel==0)return family==3?std::vector<uint64_t>{key(3,s.current(),s.previous_op)}:
        std::vector<uint64_t>{key(4,s.current(),s.previous_op,s.prev),key(3,s.current(),s.previous_op),key(5,s.previous_op)};
    if(channel>=1&&channel<=4)return {key(6,s.previous_op,s.op)};
    if(family==3)return {key(7,s.current(),s.op)};
    return {key(8,s.current(),s.prev,s.op),key(9,s.left(),s.current(),s.op),key(10,s.current(),s.next(),s.op),key(7,s.current(),s.op),key(11,s.prev,s.op)};
}
static std::vector<uint32_t> quantize(const std::vector<uint32_t>& c){
    uint64_t total=0;for(auto n:c)total+=n;if(total<=65535)return c;
    unsigned lo=0,hi=65536;while(hi-lo>1){unsigned m=(lo+hi)/2;uint64_t sum=0;for(auto n:c)sum+=n?std::max<uint64_t>(1,uint64_t(n)*m/total):0;if(sum<=65535)lo=m;else hi=m;}
    std::vector<uint32_t> out;for(auto n:c)out.push_back(n?std::max<uint64_t>(1,uint64_t(n)*lo/total):0);return out;
}
struct Huff{
    struct Node{int child[2]={-1,-1};int symbol=-1;};
    std::vector<uint64_t> code;std::vector<unsigned> length;std::vector<Node> tree;int single=-1;
    Huff()=default;
    explicit Huff(const std::vector<uint32_t>& freq){
        struct N{uint64_t count;unsigned serial;int a=-1,b=-1,s=-1;};std::vector<N> nodes;
        using Q=std::tuple<uint64_t,unsigned,int>;std::priority_queue<Q,std::vector<Q>,std::greater<Q>> q;unsigned serial=0;
        for(unsigned i=0;i<freq.size();++i)if(freq[i]){nodes.push_back({freq[i],serial,-1,-1,int(i)});q.push({freq[i],serial++,int(nodes.size()-1)});}check(!q.empty());
        if(q.size()==1){single=nodes[std::get<2>(q.top())].s;code.resize(freq.size());length.resize(freq.size());tree.push_back({});tree[0].symbol=single;return;}
        while(q.size()>1){auto [ca,sa,a]=q.top();q.pop();auto [cb,sb,b]=q.top();q.pop();nodes.push_back({ca+cb,serial,a,b,-1});q.push({ca+cb,serial++,int(nodes.size()-1)});}
        code.resize(freq.size());length.resize(freq.size());std::vector<std::pair<int,unsigned>> stack={{std::get<2>(q.top()),0}};
        while(!stack.empty()){auto [i,d]=stack.back();stack.pop_back();if(nodes[i].s>=0)length[nodes[i].s]=std::max(1u,d);else{stack.push_back({nodes[i].a,d+1});stack.push_back({nodes[i].b,d+1});}}
        std::vector<std::pair<unsigned,unsigned>> order;for(unsigned i=0;i<length.size();++i)if(length[i])order.push_back({length[i],i});std::sort(order.begin(),order.end());
        uint64_t c=0;unsigned old=0;tree.push_back({});for(auto [len,s]:order){check(len<63);c<<=len-old;code[s]=c++;old=len;int node=0;for(int i=int(len)-1;i>=0;--i){unsigned bit=(code[s]>>i)&1;if(tree[node].child[bit]<0){tree[node].child[bit]=tree.size();tree.push_back({});}node=tree[node].child[bit];}check(tree[node].symbol<0);tree[node].symbol=s;}
    }
    void encode(BitsOut& out,unsigned s)const{if(single>=0){check(s==unsigned(single));return;}check(s<length.size()&&length[s]);for(int i=int(length[s])-1;i>=0;--i)out.bit((code[s]>>i)&1);}
    unsigned decode(BitsIn& in)const{int p=0;while(tree[p].symbol<0){p=tree[p].child[in.bit()];check(p>=0);}return tree[p].symbol;}
};
struct Dist{
    std::vector<uint16_t> values;std::vector<uint32_t> freq,ends;Huff h;
    void finish(){freq=quantize(freq);unsigned sum=0;for(auto n:freq){sum+=n;ends.push_back(sum);}check(sum>0&&sum<=65535);h=Huff(freq);}
};
struct Channel{unsigned id=0,alphabet=0;bool explicit_values=false;Dist base;std::map<uint64_t,Dist> contexts;};
using Counts=std::map<unsigned,uint32_t>;
struct Training{std::array<std::map<uint64_t,Counts>,7> ctx;std::array<Counts,7> base;};
struct Predictor{
    unsigned family=0,alphabet=0;bool edit=false,identity=false;std::map<unsigned,Channel> channels;
    Channel& channel(unsigned id){return channels.at(id);}
};
template<class Emit>static void traverse(const Chapter& c,unsigned family,unsigned alphabet,Emit emit){
    State state(c.source,alphabet);unsigned tp=0;bool plain=family<=2,identity=family==3||family==4;
    if(plain){for(auto w:c.target){emit(6,w,state);state.emit(w);}return;}
    for(auto act:c.actions){emit(0,act.kind,state);state.op=act.kind;emit(1+act.kind,act.n,state);
        if(act.kind==0){check(state.pos+act.n<=c.source.size());for(unsigned i=0;i<act.n;++i){unsigned w=c.source[state.pos++];check(tp<c.target.size()&&w==c.target[tp++]);state.emit(w);}}
        else if(act.kind==1){check(state.pos+act.n<=c.source.size());state.pos+=act.n;}
        else {check(act.kind==2||act.kind==3);for(unsigned i=0;i<act.n;++i){unsigned w=c.target.at(tp++);bool same=w==state.current();if(identity)emit(5,same,state);if(!identity||!same)emit(6,w,state);state.emit(w);if(act.kind==3){check(state.pos<c.source.size());++state.pos;}}}
        state.previous_op=act.kind;
    }check(tp==c.target.size()&&state.pos==c.source.size());
}
static Predictor train(const Input& in,unsigned family,size_t budget){
    Training t;for(auto& c:in.chapters)traverse(c,family,in.alphabet,[&](unsigned ch,unsigned sym,const State& s){++t.base[ch][sym];for(auto k:features(family,ch,s))++t.ctx[ch][k][sym];});
    Predictor p;p.family=family;p.alphabet=in.alphabet;p.edit=family>=5;p.identity=family==3||family==4;
    for(unsigned ch=0;ch<7;++ch)if(!t.base[ch].empty()){
        Channel c;c.id=ch;c.explicit_values=ch>=1&&ch<=4;c.alphabet=ch==0?4:ch==5?2:ch==6?in.alphabet:t.base[ch].size();
        if(c.explicit_values)for(auto [s,n]:t.base[ch])c.base.values.push_back(s);
        c.base.freq.resize(c.alphabet);for(auto [s,n]:t.base[ch]){unsigned j=c.explicit_values?std::lower_bound(c.base.values.begin(),c.base.values.end(),s)-c.base.values.begin():s;c.base.freq.at(j)=n;}c.base.finish();p.channels[ch]=std::move(c);
    }
    struct Candidate{unsigned ch;uint64_t key;double gain;size_t bytes;Dist d;};std::vector<Candidate> candidates;
    for(auto& [ch,c]:p.channels){double base_total=c.base.ends.back();for(auto& [k,counts]:t.ctx[ch]){
        std::vector<std::pair<unsigned,unsigned>> ranked;uint64_t total=0;double old_bits=0;
        for(auto [sym,n]:counts){unsigned id=c.explicit_values?std::lower_bound(c.base.values.begin(),c.base.values.end(),sym)-c.base.values.begin():sym;ranked.push_back({n,id});total+=n;old_bits-=n*std::log2(c.base.freq[id]/base_total);}std::sort(ranked.rbegin(),ranked.rend());
        double best_gain=0;Candidate best{};
        for(unsigned limit:{1u,2u,4u,8u,16u,32u,64u,128u}){
            unsigned n=std::min<unsigned>(limit,ranked.size());std::map<unsigned,unsigned> chosen;uint64_t selected=0;for(unsigned i=0;i<n;++i){chosen[ranked[i].second]=ranked[i].first;selected+=ranked[i].first;}
            Dist d;for(auto [sym,count]:chosen){d.values.push_back(sym);d.freq.push_back(count);}if(selected<total){d.values.push_back(c.alphabet);d.freq.push_back(total-selected);}auto quant=quantize(d.freq);uint64_t qt=0;for(auto f:quant)qt+=f;
            double bits=0;for(auto [sym,count]:counts){unsigned id=c.explicit_values?std::lower_bound(c.base.values.begin(),c.base.values.end(),sym)-c.base.values.begin():sym;auto it=chosen.find(id);unsigned j=it==chosen.end()?d.values.size()-1:std::lower_bound(d.values.begin(),d.values.end(),id)-d.values.begin();bits-=count*std::log2(double(quant[j])/qt);if(it==chosen.end())bits-=count*std::log2(c.base.freq[id]/base_total);}
            size_t bytes=10+4*d.values.size();double gain=old_bits-bits-8*bytes;if(gain>best_gain){best_gain=gain;best={ch,k,gain,bytes,std::move(d)};}
            if(n==ranked.size())break;
        }if(best_gain>0)candidates.push_back(std::move(best));
    }}
    std::sort(candidates.begin(),candidates.end(),[](const Candidate&a,const Candidate&b){double x=a.gain/a.bytes,y=b.gain/b.bytes;return x!=y?x>y:std::tie(a.ch,a.key)<std::tie(b.ch,b.key);});
    size_t used=0;for(auto& c:candidates)if(used+c.bytes<=budget){c.d.finish();p.channels[c.ch].contexts.emplace(c.key,std::move(c.d));used+=c.bytes;}
    return p;
}
static Bytes serialize(const Predictor& p){
    Bytes b;put32(b,p.channels.size());for(auto& [id,c]:p.channels){b.push_back(id);b.push_back(c.explicit_values);p16(b,c.alphabet);put32(b,c.contexts.size());if(c.explicit_values)for(auto v:c.base.values)p16(b,v);for(auto f:c.base.freq)p16(b,f);for(auto& [k,d]:c.contexts){p64(b,k);p16(b,d.values.size());for(unsigned i=0;i<d.values.size();++i){p16(b,d.values[i]);p16(b,d.freq[i]);}}}return b;
}
static Predictor deserialize(const Bytes& b,unsigned family,unsigned alphabet){
    Predictor p;p.family=family;p.alphabet=alphabet;p.edit=family>=5;p.identity=family==3||family==4;unsigned n=u32(b,0);size_t pos=4;
    for(unsigned i=0;i<n;++i){Channel c;c.id=b.at(pos++);c.explicit_values=b.at(pos++);c.alphabet=u16(b,pos);pos+=2;unsigned nc=u32(b,pos);pos+=4;if(c.explicit_values)for(unsigned j=0;j<c.alphabet;++j,pos+=2)c.base.values.push_back(u16(b,pos));for(unsigned j=0;j<c.alphabet;++j,pos+=2)c.base.freq.push_back(u16(b,pos));c.base.finish();for(unsigned j=0;j<nc;++j){uint64_t k=r64(b,pos);pos+=8;unsigned nv=u16(b,pos);pos+=2;Dist d;for(unsigned v=0;v<nv;++v){d.values.push_back(u16(b,pos));d.freq.push_back(u16(b,pos+2));pos+=4;}d.finish();c.contexts.emplace(k,std::move(d));}p.channels[c.id]=std::move(c);}check(pos==b.size());return p;
}
struct OutputCoder{bool arithmetic;Encoder arithmetic_out;BitsOut huffman_out;explicit OutputCoder(bool a):arithmetic(a){}void symbol(const Dist& d,unsigned i){check(i<d.freq.size()&&d.freq[i]);if(arithmetic)arithmetic_out.symbol(i?d.ends[i-1]:0,d.ends[i],d.ends.back());else d.h.encode(huffman_out,i);}Bytes finish(){return arithmetic?arithmetic_out.finish():huffman_out.finish();}};
struct InputCoder{bool arithmetic;Decoder arithmetic_in;BitsIn huffman_in;InputCoder(bool a,const Bytes& b):arithmetic(a),arithmetic_in(b),huffman_in{b}{}unsigned symbol(const Dist& d){if(!arithmetic)return d.h.decode(huffman_in);unsigned t=arithmetic_in.target(d.ends.back());unsigned i=std::upper_bound(d.ends.begin(),d.ends.end(),t)-d.ends.begin();check(i<d.freq.size()&&d.freq[i]);arithmetic_in.symbol(i?d.ends[i-1]:0,d.ends[i],d.ends.back());return i;}};
static void encode_symbol(const Predictor& p,OutputCoder& out,unsigned ch,unsigned value,const State& s){
    auto& c=p.channels.at(ch);unsigned sym=c.explicit_values?std::lower_bound(c.base.values.begin(),c.base.values.end(),value)-c.base.values.begin():value;check(sym<c.alphabet);
    for(auto k:features(p.family,ch,s)){auto it=c.contexts.find(k);if(it==c.contexts.end())continue;auto& d=it->second;auto jt=std::lower_bound(d.values.begin(),d.values.end(),sym);bool found=jt!=d.values.end()&&*jt==sym;unsigned i=found?jt-d.values.begin():d.values.size()-1;check(found||d.values[i]==c.alphabet);out.symbol(d,i);if(found)return;break;}out.symbol(c.base,sym);
}
static unsigned decode_symbol(const Predictor& p,InputCoder& in,unsigned ch,const State& s){
    auto& c=p.channels.at(ch);unsigned sym=c.alphabet;for(auto k:features(p.family,ch,s)){auto it=c.contexts.find(k);if(it==c.contexts.end())continue;auto& d=it->second;sym=d.values.at(in.symbol(d));break;}if(sym==c.alphabet)sym=in.symbol(c.base);check(sym<c.alphabet);return c.explicit_values?c.base.values[sym]:sym;
}
static Bytes encode_archive(const Input& input,const Predictor& p,bool arithmetic){
    Bytes model=serialize(p),records,payload;for(auto& c:input.chapters){OutputCoder coder(arithmetic);traverse(c,p.family,p.alphabet,[&](unsigned ch,unsigned sym,const State&s){encode_symbol(p,coder,ch,sym,s);});Bytes bytes=coder.finish();put32(records,payload.size());put32(records,bytes.size());put32(records,p.family<=2?c.target.size():c.actions.size());put32(records,c.target.size());p16(records,c.capacity);p16(records,c.raw);payload.insert(payload.end(),bytes.begin(),bytes.end());}
    Bytes archive={'B','W','P','R','E','D','0','1'};put32(archive,p.family);put32(archive,arithmetic);put32(archive,p.alphabet);put32(archive,input.chapters.size());put32(archive,model.size());archive.resize(64);archive.insert(archive.end(),model.begin(),model.end());archive.insert(archive.end(),records.begin(),records.end());archive.insert(archive.end(),payload.begin(),payload.end());return archive;
}
static std::vector<Seq> decode_prediction(const Bytes& archive,const Input& source){
    check(archive.size()>=64&&std::string(archive.begin(),archive.begin()+8)=="BWPRED01");unsigned family=u32(archive,8),nc=u32(archive,20),ms=u32(archive,24);bool arithmetic=u32(archive,12);check(source.alphabet==u32(archive,16)&&source.chapters.size()==nc);Predictor p=deserialize(Bytes(archive.begin()+64,archive.begin()+64+ms),family,source.alphabet);size_t records=64+ms,payload=records+20*nc;std::vector<Seq> result(nc);
    for(int ch=int(nc)-1;ch>=0;--ch){size_t r=records+20*ch;unsigned off=u32(archive,r),size=u32(archive,r+4),actions=u32(archive,r+8),expected=u32(archive,r+12);check(payload+off+size<=archive.size());Bytes bytes(archive.begin()+payload+off,archive.begin()+payload+off+size);InputCoder coder(arithmetic,bytes);State s(source.chapters[ch].source,p.alphabet);Seq out;
        auto word=[&](){unsigned w=p.identity&&decode_symbol(p,coder,5,s)?s.current():decode_symbol(p,coder,6,s);check(w<p.alphabet);out.push_back(w);s.emit(w);};
        if(family<=2){for(unsigned j=0;j<actions;++j)word();}
        else for(unsigned j=0;j<actions;++j){unsigned kind=decode_symbol(p,coder,0,s);s.op=kind;unsigned n=decode_symbol(p,coder,1+kind,s);check(n>0);if(kind==0){check(s.pos+n<=s.source.size());for(unsigned k=0;k<n;++k){unsigned w=s.source[s.pos++];out.push_back(w);s.emit(w);}}else if(kind==1){check(s.pos+n<=s.source.size());s.pos+=n;}else{check(kind==2||kind==3);for(unsigned k=0;k<n;++k){word();if(kind==3){check(s.pos<s.source.size());++s.pos;}}}s.previous_op=kind;check(out.size()<=expected);}check(out.size()==expected);if(family>2)check(s.pos==s.source.size());result[ch]=std::move(out);
    }return result;
}
int main(int argc,char** argv){try{
    if(argc==5&&std::string(argv[1])=="--decode"){auto source=input(read(argv[3]),true);write(argv[4],serialize_sequences(decode_prediction(read(argv[2]),source)));return 0;}
    check(argc==7);Input in=input(read(argv[1]));unsigned family=std::stoul(argv[3]);bool arithmetic=std::string(argv[4])=="arithmetic";size_t budget=std::stoul(argv[5]);Predictor p=train(in,family,budget);Bytes archive=encode_archive(in,p,arithmetic);write(argv[2],archive);Input source=in;for(auto& c:source.chapters){c.target.clear();c.actions.clear();}auto decoded=decode_prediction(read(argv[2]),source);for(unsigned i=0;i<decoded.size();++i)check(decoded[i]==in.chapters[i].target);write(argv[6],serialize_sequences(decoded));size_t contexts=0,context_bytes=0;for(auto& [id,c]:p.channels)for(auto& [k,d]:c.contexts){++contexts;context_bytes+=10+4*d.values.size();}
    std::cout<<"{\"bytes\":"<<archive.size()<<",\"model_bytes\":"<<u32(archive,24)<<",\"payload_bytes\":"<<archive.size()-64-u32(archive,24)-20*in.chapters.size()<<",\"context_bytes\":"<<context_bytes<<",\"contexts\":"<<contexts<<",\"verified_chapters\":"<<decoded.size()<<"}\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
