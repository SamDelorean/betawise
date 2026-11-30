/* Inline alternative: non-nested runs with birth/death transaction IDs.
 * Deletions retain glyphs at their original location. Visibility is a derived
 * B1/B2 hidden flag; native style controls are never used as revision identity. */
typedef struct {uint32_t birth,death;} HNode;
#define HI_HEAD 19
#define HI_END 16
static int hi_visible(const HNode* n,const HRoot* r){return n->birth<=r->current&&(!n->death||n->death>r->current);}
static int hi_bounds(const HRoot* r,uint32_t p,HNode* node,uint32_t* end,uint32_t* after){
 View v;uint8_t t;uint32_t n,q;if(view_open(&v)||h_record(p,&t,&n)||t!='N'||n!=13||h_get(p+3,node,sizeof(*node)))return TEXT_ERROR_INVALID_TEXT;
 q=p+13;
 while(q<v.n-r->bytes){
  uint8_t c=at(&v,q);
  if(c<128){uint32_t next=ascii_end(&v,q,v.n-r->bytes);if(next==q)return TEXT_ERROR_INVALID_TEXT;q=next;continue;}
  if(c==0xbf&&q+13<=v.n&&at(&v,q+1)==13&&at(&v,q+2)=='E'){
   *end=q;*after=q+13;return 0;
  }
  if(c==0xb0||c==0xb1||c==0xb2)q+=3;
  else if(c==0xbf){if(h_record(q,&t,&n))return TEXT_ERROR_INVALID_TEXT;q+=n;}
  else ++q;
 }return TEXT_ERROR_INVALID_TEXT;
}
static uint32_t hi_count(uint32_t begin,uint32_t end){
 View v;uint32_t count=0,p=begin;if(view_open(&v))return 0;
 while(p<end){uint8_t c=at(&v,p);
  if(c<128){uint32_t next=ascii_end(&v,p,end);if(next==p)return count;count+=next-p;p=next;continue;}
  if(c==0xb1||c==0xb2)p+=3;else if(c==0x8f)++p;
  else if(c==0xbf)p+=at(&v,p+1);else{++count;p+=c==0xb0?3:1;}}
 return count;
}
static int hi_prefix(uint32_t p,const HNode* node,const HRoot* r){
 uint32_t end,after,q=p+13;HNode check;View v;int e;uint8_t b[3] __attribute__((aligned(2)));
 if((e=hi_bounds(r,p,&check,&end,&after)))return e;
 if((e=h_packet(end,'E',node,sizeof(*node),0)))return e;
 if(view_open(&v))return TEXT_ERROR_FILE;
 while(q<end){
  b[0]=at(&v,q);
  if(b[0]<128){uint32_t next=ascii_end(&v,q,end);if(next==q)return TEXT_ERROR_INVALID_TEXT;q=next;continue;}
  if(b[0]==0xb1||b[0]==0xb2){b[1]=at(&v,q+1);b[2]=b[0];
   if(b[1]&1){b[1]&=~1;if(!b[1]){if((e=h_delete(q,3)))return e;end-=3;if(view_open(&v))return TEXT_ERROR_FILE;continue;}
    if((e=overwrite_controls(q,b,3)))return e;}q+=3;
  }else q+=b[0]==0xb0?3:b[0]==0xbf?at(&v,q+1):1;
 }
 if(!hi_visible(node,r)){b[0]=b[2]=0xb2;b[1]=1;if((e=h_insert(end,b,3)))return e;b[0]=b[2]=0xb1;return h_insert(p+13,b,3);}
 return 0;
}
static int hi_open(uint32_t p,const HNode* node,const HRoot* r){
 uint8_t b[HI_HEAD] __attribute__((aligned(2)))={0xbf,13,'N',0,0,0,0,0,0,0,0,13,0xbf,0xb2,13,0xb2,0xb1,0,0xb1};uint32_t i;
 for(i=0;i<sizeof(*node);++i)((volatile uint8_t*)b)[3+i]=((const uint8_t*)node)[i];b[17]=hi_visible(node,r)?0:1;
 ++g_history.packets;return h_insert(p,b,sizeof(b));
}
static int hi_close(uint32_t p,const HNode* node){
 uint8_t b[HI_END] __attribute__((aligned(2)))={0xb2,13,0xb2,0xbf,13,'E',0,0,0,0,0,0,0,0,13,0xbf};uint32_t i;
 for(i=0;i<sizeof(*node);++i)((volatile uint8_t*)b)[6+i]=((const uint8_t*)node)[i];++g_history.packets;return h_insert(p,b,sizeof(b));
}
static int hi_init(HRoot* r){
 View v;uint8_t t;uint32_t n,end=h_head(r);HNode node={0,0};int e;
 if(!end)return 0;
 if(!h_record(0,&t,&n)&&t=='N')return 0;
 if((e=hi_close(end,&node)))return e;
 if((e=hi_open(0,&node,r)))return e;r->usage+=HI_HEAD+HI_END;return 0;
}
/* Split only at actual source-character boundaries; never split a native
 * escape, face control or firmware word-wrap marker. Return outside both runs. */
static int hi_split(HRoot* r,uint32_t pos,uint32_t* raw){
 uint32_t p=0,end,after,count,acc=0,q,i;HNode node;View v;Reader reader;Atom atom;int e;
 while(p<h_head(r)){
  if((e=hi_bounds(r,p,&node,&end,&after)))return e;count=hi_visible(&node,r)?hi_count(p+13,end):0;
  if(count&&pos==acc){*raw=p;return 0;}
  if(count&&pos<acc+count){
   if(view_open(&v))return TEXT_ERROR_FILE;reader.pos=p+13;reader.flags=0;
   for(i=acc;i<pos;++i)if(next(&v,&reader,&atom)<=0)return TEXT_ERROR_INVALID_TEXT;
   q=reader.pos;if((e=hi_close(q,&node))||(e=hi_open(q+HI_END,&node,r)))return e;
   *raw=q+HI_END;return 0;
  }
  acc+=count;p=after;
 }
 if(pos!=acc)return TEXT_ERROR_INVALID_TEXT;*raw=p;return 0;
}
static int hi_visibility(HRoot* r){
 uint32_t p=0,end,after;HNode node;HRoot old;int e;h_layout_dirty=1;if(h_root(&old)!=1)return TEXT_ERROR_INVALID_TEXT;
 while(p<h_head(r)){
  if((e=hi_bounds(r,p,&node,&end,&after)))return e;
  if(hi_visible(&node,&old)!=hi_visible(&node,r)){
   if(p+13<logical(ed->viewport_offset))h_view_ok=0;
   uint32_t count=hi_count(p+13,end);if(hi_visible(&node,r))r->total+=count;else r->total-=count;
   if((e=hi_prefix(p,&node,r))||(e=hi_bounds(r,p,&node,&end,&after)))return e;
  }p=after;
 }return 0;
}
static uint32_t hi_usage(const HRoot*);
static int hi_collect(HRoot* r,uint32_t id,int branch){
 live_file=0;
 uint32_t p=0,end,after,c=h_caret(),a=h_anchor(),s=ed->selection_state,n;uint8_t t;HNode node;int e,remove,change;
 if(h_head(r)&&(h_record(0,&t,&n)||t!='N'))return 0;
 while(p<h_head(r)){
  if((e=hi_bounds(r,p,&node,&end,&after)))return e;
  remove=branch?node.birth>id:node.death&&node.death<=id;
  if(remove){if((e=h_delete(p,after-p)))return e;continue;}
  change=0;if(branch){if(node.death>id){node.death=0;change=1;}}
  else if(node.birth&&node.birth<=id){node.birth=0;change=1;}
  if(change&&((e=h_packet(p,'N',&node,sizeof(node),0))||(e=hi_prefix(p,&node,r))))return e;
  if((e=hi_bounds(r,p,&node,&end,&after)))return e;p=after;
 }
 /* Retiring insertion identities lets adjacent committed runs coalesce. Without
  * this, dead IDs disappear but their run headers would accumulate forever. */
 p=0;
 while(p<h_head(r)){
  uint32_t next_end,next_after;HNode right;
  if((e=hi_bounds(r,p,&node,&end,&after)))return e;
  if(!node.birth&&!node.death&&after<h_head(r)){
   if((e=hi_bounds(r,after,&right,&next_end,&next_after)))return e;
   if(!right.birth&&!right.death){if((e=h_delete(end,13+13)))return e;continue;}
  }p=after;
 }
 r->usage=hi_usage(r);if((e=refresh_editor()))return e;return h_restore(c,a,s);
}
static int hi_branch(HRoot* r){return hi_collect(r,r->current,1);}
static int hi_retire(HRoot* r,uint32_t id){return hi_collect(r,id,0);}
static uint32_t hi_usage(const HRoot* r){
 uint32_t p=0,end,after,total=0,n;uint8_t t;HNode node;
 if(h_head(r)&&(!h_record(0,&t,&n)&&t!='N'||h_record(0,&t,&n)))return 0;
 while(p<h_head(r)){if(hi_bounds(r,p,&node,&end,&after))return BW_HISTORY_BUDGET;
  total+=HI_HEAD+HI_END;if(!hi_visible(&node,r))total+=end-p-HI_HEAD;p=after;}
 return total;
}
static int hi_native(HRoot* r,HOp* op,uint32_t msg,uint32_t param,uint32_t unused,int32_t* status){
 uint32_t raw,p=0,end,after,count,acc=0,i,n=0,insert_at;HNode node;int e;View clip;Reader reader;Atom atom;
 uint8_t bytes[3] __attribute__((aligned(2)));int paste=msg==MSG_CHAR?param==22:param==(KEY_MOD_CTRL|KEY_V);
 int cut=msg==MSG_CHAR?param==24:param==(KEY_MOD_CTRL|KEY_X);
 (void)unused;
 if(!op->removed&&op->added==1&&!paste&&r->run<h_head(r)){
  View v;HNode active;uint32_t end=h_head(r)-13;uint8_t tag;uint32_t len;
  if(!view_open(&v)&&!h_record(r->run,&tag,&len)&&tag=='N'&&len==13&&!h_get(r->run+3,&active,sizeof(active))&&active.birth==op->id&&!active.death&&at(&v,end)==0xbf&&at(&v,end+2)=='E'){
   Reader tail={logical(ed->caret_offset),ed->caret_scan_flags};Atom last;v.n=end;
   if(tail.pos>=r->run+13&&tail.pos<=end&&next(&v,&tail,&last)==0)return h_native_raw(ed,msg,param,unused,status);
  }
 }
 /* Retain a single EOF backspace locally after native gap deletion. The
  * display/caret geometry is already correct; the retained glyph is hidden. */
 if(op->removed==1&&!op->added&&!ed->selection_state&&op->pos+1==r->total&&r->run<h_head(r)){
  View v;HNode active,left;uint8_t tag,c;uint32_t len,oldend,after,start=logical(ed->caret_offset);int used;
  if(!view_open(&v)&&!h_record(r->run,&tag,&len)&&tag=='N'&&len==13&&!h_get(r->run+3,&active,sizeof(active))&&hi_visible(&active,r)&&!hi_bounds(r,r->run,&active,&oldend,&after)&&start<=oldend&&previous(&v,&start,&c)>0&&start>=r->run+13){
   used=h_native_raw(ed,msg,param,unused,status);if(*status)return used;
   start=logical(ed->caret_offset);left=active;active.death=op->id;
   if((e=hi_close(start,&left))||(e=hi_open(start+HI_END,&active,r)))goto fail;
   bytes[0]=c;n=1;if(quote_source_byte(c)){bytes[0]=bytes[2]=0xb0;bytes[1]=c;n=3;}
   if((e=h_insert(start+HI_END+HI_HEAD,bytes,n)))goto fail;
   if((e=hi_bounds(r,start+HI_END,&left,&oldend,&after)))goto fail;
   if((e=h_packet(oldend,'E',&active,sizeof(active),0)))goto fail;
   {uint8_t clear[3] __attribute__((aligned(2)))={0xb2,13,0xb2};if((e=h_insert(oldend,clear,3)))goto fail;}
   ed->caret_offset=physical(start);r->usage+=HI_HEAD+HI_END+n+3;*status=0;return 1;
  }
 }
 /* A new typing run at visible EOF only needs two boundaries. Its glyphs
  * subsequently use the native gap; do not rescan/split earlier text runs. */
 if(!op->removed&&op->added==1&&!paste&&op->pos==r->total){
  uint8_t style=ed->caret_scan_flags&12;uint32_t at;
  if((e=hi_init(r)))goto fail;at=h_head(r);r->run=at;node.birth=op->id;node.death=0;
  if((e=hi_close(at,&node))||(e=hi_open(at,&node,r)))goto fail;at+=HI_HEAD;
  if(style){uint8_t face[3] __attribute__((aligned(2)))={0xb1,style,0xb1};if((e=h_insert(at,face,3)))goto fail;at+=3;}
  ed->caret_offset=physical(at);ed->caret_scan_flags=style;ed->selection_state=0;
  r->usage+=HI_HEAD+HI_END;return h_native_raw(ed,msg,param,unused,status);
 }
 if(cut){int32_t s=0;if(h_native_raw(ed,MSG_KEY,KEY_MOD_CTRL|KEY_C,0,&s)!=1||s){e=s?s:TEXT_ERROR_FILE;goto fail;}}
 if((e=hi_init(r))||(e=hi_split(r,op->pos+op->removed,&raw))||(e=hi_split(r,op->pos,&raw)))goto fail;
 while(p<h_head(r)){
  if((e=hi_bounds(r,p,&node,&end,&after)))goto fail;count=hi_visible(&node,r)?hi_count(p+13,end):0;
  if(count&&acc>=op->pos&&acc<op->pos+op->removed){node.death=op->id;
   if((e=h_packet(p,'N',&node,sizeof(node),0))||(e=hi_prefix(p,&node,r)))goto fail;}
  acc+=count;if((e=hi_bounds(r,p,&node,&end,&after)))goto fail;p=after;
 }
 if(op->added){
  if((e=hi_split(r,op->pos,&raw)))goto fail;
  /* Extend the adjacent run when it belongs to this typing transaction. */
  p=0;insert_at=raw;
  while(p<raw){if((e=hi_bounds(r,p,&node,&end,&after)))goto fail;
   if(after==raw&&node.birth==op->id&&!node.death){r->run=p;insert_at=end;break;}p=after;}
  if(insert_at==raw){r->run=raw;node.birth=op->id;node.death=0;if((e=hi_close(raw,&node))||(e=hi_open(raw,&node,r)))goto fail;insert_at=raw+HI_HEAD;}
  if(paste){clip.data=ClipboardGetData();clip.n=ClipboardGetLength(CLIPBOARD_TEXT_RAW);clip.gap=clip.size=0;reader.pos=0;reader.flags=0;}
  for(i=0;i<op->added;++i){
   uint8_t c=param;if(paste){if(next(&clip,&reader,&atom)<=0){e=TEXT_ERROR_INVALID_TEXT;goto fail;}c=atom.ch;}
   if(quote_source_byte(c)){bytes[0]=bytes[2]=0xb0;bytes[1]=c;n=3;}else{bytes[0]=c;n=1;}
   if((e=h_insert(insert_at,bytes,n)))goto fail;insert_at+=n;
  }
 }
 r->usage=hi_usage(r);ed->selection_state=0;if((e=refresh_editor()))goto fail;
 /* The persisted root still describes the pre-edit length. Comparing our
  * post-edit caret with that old total mistakes a penultimate insertion for
  * EOF, skipping the final visible glyph. Use the post-edit total here. */
 {View v;uint32_t target=op->pos+op->added,total=r->total-op->removed+op->added;
  if((e=view_open(&v)))goto fail;
  if((e=seek_logical(target==total?h_text_end(&v):source_position(&v,target),1)))goto fail;
 }
 *status=0;return 1;
fail:*status=e;return 1;
}
