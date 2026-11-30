/* Experimental persistent undo. All durable state is in BF packets in this
 * file. The native scanner skips [BF,length,payload,length,BF] both ways.
 * Original BetaWise code: public domain. No heap, recursion or text-sized RAM. */
#ifndef BW_HISTORY
#define BW_HISTORY 1
#endif
#ifndef BW_HISTORY_BUDGET
#define BW_HISTORY_BUDGET 16384
#endif
#define H_PACKET 64
#define H_ROOT 61
#define H_MAGIC (BW_HISTORY==3?0x42574831UL:BW_HISTORY==2?0x42574936UL:0x42574a35UL)
#define H_FIXED (16*64+H_ROOT) /* Hybrid: sixteen fixed metadata slots. */
typedef struct {uint32_t magic,bytes,current,next,group,lastcaret,count,kind,stamp,total,rawcaret,run,usage,txoff;} HRoot;
typedef struct {uint32_t id,bc,ba,bs,ac,aa,as,minpos,wide,prev,next;} HTx;
typedef struct {uint32_t id,pos,removed,added;} HOp;
/* Diagnostic counters are cumulative, never required to reconstruct history. */
volatile struct {uint32_t writes,shift_bytes,reclaimed,undos,redos,rejected,packets,errors,free_before,free_after;} g_history;
/* Test-only entry points, retained explicitly by the MAME test linker. They
 * allocate a disposable filler file through the actual firmware allocator. */
void HistoryTestStop(void){for(;;)__asm__ volatile("");}
uint32_t HistoryTestPressure(uint32_t keep){
 uint32_t free=FileGetFreeSpace();int32_t id;g_history.free_before=free;
 if(free<=keep)return 0;id=FileCreate(0,"BWUndoPressure",free-keep,free-keep);
 FileOpen(ed->file_id,FILE_OPEN_KEEP_POSITION);g_history.free_after=FileGetFreeSpace();return id;
}
uint32_t HistoryTestRelease(uint32_t id){int32_t result=FileDelete(id);FileOpen(ed->file_id,FILE_OPEN_KEEP_POSITION);return result;}
volatile uint16_t g_history_phase;
static uint8_t h_active,h_replaying,h_changed,h_created,h_layout_dirty,h_view_ok;
static int h_error;
static int history_local(void){return h_replaying&&h_layout_dirty&&h_view_ok;}
static int h_get(uint32_t p,void* out,uint32_t n){
 View v;uint32_t i;if(view_open(&v)||p>v.n||n>v.n-p)return TEXT_ERROR_FILE;
 for(i=0;i<n;++i)((uint8_t*)out)[i]=at(&v,p+i);return 0;
}
static int h_insert(uint32_t p,const void* data,uint32_t n){
 View v;int e;uint32_t vp=logical(ed->viewport_offset),cp=logical(ed->caret_offset),ap=logical(ed->selection_anchor);if(view_open(&v))return TEXT_ERROR_FILE;
 g_history.shift_bytes+=v.n-p;g_history.writes+=n;
 e=insert_controls(p,data,n);
 if(!e&&BW_HISTORY>=2){
  if(h_replaying){adjust_mark(&vp,p,0,n);adjust_mark(&cp,p,0,n);adjust_mark(&ap,p,0,n);}
  else{if(vp>p)vp+=n;if(cp>p)cp+=n;if(ap>p)ap+=n;}
  ed->viewport_offset=physical(vp);ed->caret_offset=physical(cp);ed->selection_anchor=physical(ap);
 }
 return e;
}
static int h_delete(uint32_t p,uint32_t n){
 View v;int e;uint32_t vp=logical(ed->viewport_offset),cp=logical(ed->caret_offset),ap=logical(ed->selection_anchor);if(view_open(&v))return TEXT_ERROR_FILE;
 g_history.shift_bytes+=v.n-p-n;g_history.writes+=n;e=delete_controls(p,n);
 if(!e&&BW_HISTORY>=2&&h_replaying){adjust_mark(&vp,p,n,0);adjust_mark(&cp,p,n,0);adjust_mark(&ap,p,n,0);ed->viewport_offset=physical(vp);ed->caret_offset=physical(cp);ed->selection_anchor=physical(ap);}
 return e;
}
static int h_packet(uint32_t p,uint8_t type,const void* data,uint32_t n,int insert){
 uint8_t b[H_PACKET] __attribute__((aligned(2)));uint32_t i;if(n>H_PACKET-5)return TEXT_ERROR_INVALID_TEXT;
 b[0]=b[n+4]=0xbf;b[1]=b[n+3]=n+5;b[2]=type;
 for(i=0;i<n;++i)b[3+i]=((const uint8_t*)data)[i];++g_history.packets;
 return insert?h_insert(p,b,n+5):overwrite_controls(p,b,n+5);
}
static int h_root(HRoot* root){
 View v;uint8_t b[H_ROOT] __attribute__((aligned(2)));if(view_open(&v))return -1;
 if(v.n>=9&&at(&v,v.n-1)==0xbf){uint32_t n=at(&v,v.n-2);
  if(n>=9&&n<=v.n&&at(&v,v.n-n)==0xbf&&at(&v,v.n-n+2)=='R'&&at(&v,v.n-n+3)=='B'&&at(&v,v.n-n+4)=='W'&&n!=H_ROOT)return -1;
 }
 if(v.n<H_ROOT)return 0;if(h_get(v.n-H_ROOT,b,H_ROOT))return -1;
 if(b[0]!=0xbf||b[1]!=H_ROOT||b[2]!='R'||b[H_ROOT-2]!=H_ROOT||b[H_ROOT-1]!=0xbf)return 0;
 memcpy(root,b+3,sizeof(*root));
 if(root->magic!=H_MAGIC||root->bytes<H_ROOT||root->bytes>v.n||root->count>16)return -1;
 return 1;
}
static int h_run_visible(const View* v,uint32_t p){
 HRoot r;uint32_t birth=0,death=0,i;if(h_root(&r)!=1)return 0;
 for(i=0;i<4;++i){birth=(birth<<8)|at(v,p+3+i);death=(death<<8)|at(v,p+7+i);}
 return birth<=r.current&&(!death||death>r.current);
}
static uint32_t h_head(const HRoot* r){View v;if(view_open(&v))return 0;return v.n-r->bytes;}
static uint32_t h_text_end(const View* v){
#if BW_HISTORY
 HRoot r;return h_root(&r)==1?v->n-r.bytes:v->n;
#else
 return v->n;
#endif
}
static int h_record(uint32_t,uint8_t*,uint32_t*);
/* Padding is valid opaque native text, never unframed zero bytes. A live slot
 * is a 49-byte transaction plus 15-byte pad; an unused slot is one 64-byte pad. */
static uint32_t h_used(const HRoot* r){
#if BW_HISTORY == 3
 return r->count*64; /* Persisted count is the fixed-slot write cursor. */
#else
 return r->bytes-H_ROOT;
#endif
}
static int h_is_eof(const View* v,uint32_t p){
 View body=*v;Reader scan={p,ed->caret_scan_flags};Atom atom;body.n=h_text_end(v);
 return p>=body.n||next(&body,&scan,&atom)==0;
}
static int h_save(const HRoot* r){View v;if(view_open(&v))return TEXT_ERROR_FILE;return h_packet(v.n-H_ROOT,'R',r,sizeof(*r),0);}
static int h_init(HRoot* r){
 int found;View v;WORK(10);found=h_root(r);if(found<0)return TEXT_ERROR_INVALID_TEXT;if(found){WORK(13);return 0;}
 if(view_open(&v))return TEXT_ERROR_FILE;memset(r,0,sizeof(*r));r->magic=H_MAGIC;r->bytes=H_ROOT;r->next=1;
 WORK(11);r->total=adopt_count(&v);r->rawcaret=logical(ed->caret_offset);r->lastcaret=r->rawcaret>=v.n?r->total:source_index(&v,r->rawcaret);
#if BW_HISTORY == 3
 uint32_t original=v.n,created=0,pool=FileGetFreeSpace(),local=FileGetUnusedCapacity(ed->file_id);
 if(BW_HISTORY_BUDGET<H_FIXED+256||(pool>local?pool:local)<H_FIXED+1024)return TEXT_ERROR_NO_SPACE;
#endif
 WORK(12);found=h_packet(v.n,'R',r,sizeof(*r),1);
#if BW_HISTORY == 3
 if(!found){created=H_ROOT;uint8_t pad[59] __attribute__((aligned(2)))={0};uint32_t i;
  for(i=0;i<16&&!found;++i){if(view_open(&v))return TEXT_ERROR_FILE;
   found=h_packet(v.n-H_ROOT,'P',pad,sizeof(pad),1);if(!found){r->bytes+=64;created+=64;}}
  if(!found)found=h_save(r);
 }
 if(found&&created){int cleanup=h_delete(original,created);if(cleanup)return cleanup;}
#endif
 WORK(13);return found;
}
static int h_append(HRoot* r,uint8_t type,const void* data,uint32_t n){
 View v;int e;if(view_open(&v))return TEXT_ERROR_FILE;
#if BW_HISTORY == 3
 uint32_t used=r->txoff;uint8_t pad[10] __attribute__((aligned(2)))={0};
 if(type!='T'||n!=sizeof(HTx)||used+64>r->bytes-H_ROOT)return TEXT_ERROR_NO_SPACE;
 if((e=h_packet(h_head(r)+used,type,data,n,0)))return e;
 if((e=h_packet(h_head(r)+used+n+5,'P',pad,sizeof(pad),0)))return e;
 return h_save(r);
#else
 if((e=h_packet(v.n-H_ROOT,type,data,n,1)))return e;r->bytes+=n+5;return h_save(r);
#endif
}
static int h_record(uint32_t p,uint8_t* type,uint32_t* length){
 View v;uint32_t n;if(view_open(&v)||p+3>v.n||at(&v,p)!=0xbf)return TEXT_ERROR_INVALID_TEXT;
 n=at(&v,p+1);if(n<5||n>H_PACKET||n>v.n-p||at(&v,p+n-2)!=n||at(&v,p+n-1)!=0xbf)return TEXT_ERROR_INVALID_TEXT;
 *type=at(&v,p+2);*length=n;return 0;
}
static uint32_t h_total(void){HRoot r;View v;if(h_root(&r)==1)return r.total;if(view_open(&v))return 0;return source_index(&v,v.n);}
static uint32_t h_caret(void){
 HRoot r;View v;uint32_t p;if(view_open(&v))return 0;p=logical(ed->caret_offset);if(!p)return 0;
 if(h_root(&r)==1){Reader scan={p,ed->caret_scan_flags};Atom atom;v.n-=r.bytes;
  if(p==r.rawcaret)return r.lastcaret;
  if(p>=v.n||next(&v,&scan,&atom)==0)return r.total;
 }return source_index(&v,p);
}
static uint32_t h_anchor(void){View v;uint32_t p;if(!ed->selection_state)return h_caret();if(view_open(&v))return 0;p=logical(ed->selection_anchor);return p?source_index(&v,p):0;}
static int h_seek(uint32_t index,int draw){View v;HRoot r;if(view_open(&v))return TEXT_ERROR_FILE;return seek_logical(h_root(&r)==1&&index==r.total?h_text_end(&v):source_position(&v,index),draw);}
static int h_restore(uint32_t caret,uint32_t anchor,uint32_t selected){
 View v;Reader scan={0,0};Atom atom;uint32_t count=0,c=0,a=0;uint8_t af=0;int e;
 if(!selected&&!h_layout_dirty&&caret==h_caret()){ed->selection_state=0;ed->selection_anchor=ed->caret_offset;ed->selection_flags=ed->caret_scan_flags;return 0;}
 if(!selected&&h_layout_dirty&&h_view_ok){
  uint32_t target;if(view_open(&v))return TEXT_ERROR_FILE;
  target=caret==h_total()?h_text_end(&v):source_position(&v,caret);
  if(target>=logical(ed->viewport_offset)){
   ed->selection_state=0;ed->caret_offset=physical(target);
   if((e=local_layout()))return e;ed->selection_anchor=ed->caret_offset;ed->selection_flags=ed->caret_scan_flags;return 0;
  }
 }
 if(!selected){ed->selection_state=0;if((e=h_seek(caret,1)))return e;ed->selection_anchor=ed->caret_offset;ed->selection_flags=ed->caret_scan_flags;return 0;}
 if(view_open(&v))return TEXT_ERROR_FILE;
 if(!anchor&&caret==h_total()){ed->selection_anchor=physical(0);ed->selection_flags=0;ed->selection_state=selected;return h_seek(caret,1);}
 while(count<caret||count<anchor){if(next(&v,&scan,&atom)<=0)return TEXT_ERROR_INVALID_TEXT;++count;if(count==caret)c=scan.pos;if(count==anchor){a=scan.pos;af=scan.flags;}}
 ed->selection_anchor=physical(a);ed->selection_flags=af;ed->selection_state=selected;
 return seek_logical(c,1);
}
static void h_note_seek(uint32_t raw){
#if BW_HISTORY
 HRoot r;View v;if(h_active&&!h_replaying&&h_root(&r)==1&&!view_open(&v)){
  r.rawcaret=raw;r.lastcaret=source_index(&v,raw);h_save(&r);
 }
#else
 (void)raw;
#endif
}
/* Native End/Select All can include the trailer; normalize those boundaries to
 * source positions before editing. This never translates navigation key codes. */
static int h_sanitize(void){
 View v;HRoot r;uint32_t end,c,a;int e;if(h_root(&r)!=1)return 0;if(view_open(&v))return TEXT_ERROR_FILE;
 end=v.n-r.bytes;c=logical(ed->caret_offset);a=logical(ed->selection_anchor);
 if(c>end){if((e=seek_logical(end,0)))return e;}
 if(a>end)ed->selection_anchor=physical(end);return 0;
}
static int h_tx_find(const HRoot* r,uint32_t id,uint32_t* offset,HTx* tx){
 uint32_t p=0,n;uint8_t t;
 while(p<h_used(r)){if(h_record(h_head(r)+p,&t,&n))return TEXT_ERROR_INVALID_TEXT;
  if(t=='T'){if(n!=sizeof(*tx)+5||h_get(h_head(r)+p+3,tx,sizeof(*tx)))return TEXT_ERROR_INVALID_TEXT;
   if(tx->id==id){*offset=p;return 0;}}
  p+=n;
 }return TEXT_ERROR_INVALID_TEXT;
}
static int h_trim(HRoot* r,uint32_t begin,uint32_t end){
 int e;if(end<=begin)return 0;
#if BW_HISTORY == 3
 uint32_t used=h_used(r),q;uint8_t buf[64] __attribute__((aligned(2))),pad[59] __attribute__((aligned(2)))={0};
 if(begin%64||end%64||end>used)return TEXT_ERROR_INVALID_TEXT;
 for(q=end;q<used;q+=64){if((e=h_get(h_head(r)+q,buf,64))||(e=overwrite_controls(h_head(r)+q-end+begin,buf,64)))return e;}
 for(q=used-end+begin;q<used;q+=64)if((e=h_packet(h_head(r)+q,'P',pad,sizeof(pad),0)))return e;
#else
 if((e=h_delete(h_head(r)+begin,end-begin)))return e;r->bytes-=end-begin;
#endif
 if(r->txoff>=end)r->txoff-=end-begin;return h_save(r);
}
static int h_native_raw(TextEditor_t*,uint32_t,uint32_t,uint32_t,int32_t*);
#if BW_HISTORY >= 2
#include "InlineHistory.inc"
#endif
static int h_drop_redo(HRoot* r){
 uint32_t p=0,n;uint8_t t;HTx tx;int e;
 if(r->group&&r->group==r->current)return 0;
 while(p<h_used(r)){if((e=h_record(h_head(r)+p,&t,&n)))return e;
  if(t=='T'){if(h_get(h_head(r)+p+3,&tx,sizeof(tx)))return TEXT_ERROR_FILE;
   if(tx.id>r->current){
#if BW_HISTORY >= 2
    if((e=hi_branch(r)))return e;
#endif
    if((e=h_trim(r,p,h_used(r))))return e;
    r->count=0;{uint32_t q=0;while(q<p){if(h_record(h_head(r)+q,&t,&n))return TEXT_ERROR_FILE;if(t=='T')++r->count;q+=n;}}
    r->group=0;r->kind=0;return h_save(r);
   }}p+=n;
 }return 0;
}
static int h_retire(HRoot* r){
 uint32_t p=0,n,end;uint8_t t;HTx tx;int e;
 if(!r->count)return TEXT_ERROR_NO_SPACE;
 if(h_record(h_head(r),&t,&n)||t!='T'||h_get(h_head(r)+3,&tx,sizeof(tx)))return TEXT_ERROR_INVALID_TEXT;
 if(tx.id>r->current)return TEXT_ERROR_NO_SPACE;
 end=n;p=n;
 while(p<h_used(r)){if(h_record(h_head(r)+p,&t,&n))return TEXT_ERROR_FILE;if(t=='T')break;p+=n;end=p;}
#if BW_HISTORY >= 2
 if((e=hi_retire(r,tx.id)))return e;
#endif
 if((e=h_trim(r,0,end)))return e;
 --r->count;if(r->group==tx.id){r->group=r->kind=0;}++g_history.reclaimed;return h_save(r);
}
static uint32_t h_available(void){
 uint32_t pool=FileGetFreeSpace(),local=FileGetUnusedCapacity(ed->file_id);
 /* Do not add potentially overlapping allocator estimates. A logical trim
  * also makes the current allocation reusable without another allocation. */
 return pool>local?pool:local;
}
static int h_room(HRoot* r,uint32_t need){
 int e;uint32_t used=r->bytes;
 if(need+H_ROOT>BW_HISTORY_BUDGET)return TEXT_ERROR_NO_SPACE;
#if BW_HISTORY >= 2
 used+=r->usage;
#endif
 while((used+need>BW_HISTORY_BUDGET||h_available()<need+1024)&&r->count){
  if((e=h_retire(r)))return e;
  used=r->bytes;
#if BW_HISTORY >= 2
  used+=r->usage;
#endif
 }
 if(used+need>BW_HISTORY_BUDGET||h_available()<need+1024)return TEXT_ERROR_NO_SPACE;
 return 0;
}
static int h_begin(uint32_t kind,uint32_t reserve){
 HRoot r;HTx tx;uint32_t c;int e;
 h_active=h_changed=h_created=0;h_error=0;
 if((e=h_init(&r))||(e=h_drop_redo(&r)))return e;c=h_caret();
 if((e=h_room(&r,reserve)))return e;
 if(!(r.group&&r.kind==kind&&r.lastcaret==c&&(uint32_t)(GetUptimeMilliseconds()-r.stamp)<1500&&kind&&kind<4&&!ed->selection_state)){
  while(r.count>=16)if((e=h_retire(&r)))return e;
  memset(&tx,0,sizeof(tx));tx.id=r.next++;tx.bc=tx.ac=c;tx.ba=tx.aa=h_anchor();tx.bs=tx.as=ed->selection_state;tx.minpos=c;
  if(r.current&&r.count){HTx prior;uint32_t off=r.txoff;
   if(h_get(h_head(&r)+off+3,&prior,sizeof(prior))||prior.id!=r.current){if((e=h_tx_find(&r,r.current,&off,&prior)))return e;}
   tx.prev=h_used(&r)-off;prior.next=tx.prev;
   if((e=h_packet(h_head(&r)+off,'T',&prior,sizeof(prior),0)))return e;
  }
  r.group=r.current=tx.id;r.kind=kind;++r.count;
#if BW_HISTORY == 3
  r.txoff=(r.count-1)*64;
#else
  r.txoff=h_used(&r);
#endif
  if((e=h_append(&r,'T',&tx,sizeof(tx))))return e;
  h_created=1;
 }
 h_active=1;return 0;
}
static int h_finish(void){
 HRoot r;HTx tx;uint32_t p;int e;
 if(!h_active)return h_error;h_active=0;if(h_root(&r)!=1)return TEXT_ERROR_INVALID_TEXT;
 if(!r.group)return h_error;
 p=r.txoff;if(h_get(h_head(&r)+p+3,&tx,sizeof(tx))||tx.id!=r.group){if((e=h_tx_find(&r,r.group,&p,&tx)))return e;}
 if(h_created&&!h_changed){
  uint32_t q=0,n,last=0;uint8_t t;HTx prior;
  if((e=h_trim(&r,p,h_used(&r))))return e;
  if(r.count)--r.count;
  while(q<p){if(h_record(h_head(&r)+q,&t,&n))return TEXT_ERROR_FILE;if(t=='T'){h_get(h_head(&r)+q+3,&prior,sizeof(prior));last=prior.id;}q+=n;}
  r.current=last;r.group=r.kind=0;if((e=h_save(&r)))return e;return h_error;
 }
 tx.ac=h_caret();tx.aa=h_anchor();tx.as=ed->selection_state;
 r.lastcaret=tx.ac;r.rawcaret=logical(ed->caret_offset);r.stamp=GetUptimeMilliseconds();if(r.kind>=4)r.kind=0;
 if((e=h_packet(h_head(&r)+p,'T',&tx,sizeof(tx),0)))return e;
 return h_save(&r);
}
/* Chunk a visible source range directly into the journal: 56 source bytes per
 * packet, independent of paragraph, paste or selection size. */
static int h_capture(HRoot* r,uint8_t type,uint32_t pos,uint32_t count){
 uint8_t buf[56] __attribute__((aligned(2)));uint32_t done=0,n;int e;View v;Reader reader;Atom atom;
 if(!count)return 0;
 if(view_open(&v))return TEXT_ERROR_FILE;
 {uint32_t c=h_caret(),p=logical(ed->caret_offset),left=count;uint8_t ch;
  if(pos==c){reader.pos=p;reader.flags=ed->caret_scan_flags;}
  else if(count<=64&&pos+count==c){while(left--){if(previous(&v,&p,&ch)<=0)return TEXT_ERROR_INVALID_TEXT;}reader.pos=p;reader.flags=0;}
  else{reader.pos=source_position(&v,pos);reader.flags=flags_at(&v,reader.pos);}
 }
 while(done<count){
  /* Appending trailer packets cannot move the logical source prefix. Rebind
   * after possible file relocation, but retain the streaming scan position. */
  if(view_open(&v))return TEXT_ERROR_FILE;n=0;
  while(n<sizeof(buf)&&done+n<count){if(next(&v,&reader,&atom)<=0)return TEXT_ERROR_INVALID_TEXT;buf[n++]=atom.ch;}
  if((e=h_append(r,type,buf,n)))return e;done+=n;
 }return 0;
}
static int h_input(HRoot* r,uint32_t msg,uint32_t param,uint32_t count){
 uint8_t buf[56] __attribute__((aligned(2)));uint32_t done=0,n;View clip;Reader reader={0,0};Atom atom;int e;
 int paste=msg==MSG_CHAR?param==22:param==(KEY_MOD_CTRL|KEY_V);
 if(paste){clip.data=ClipboardGetData();clip.n=ClipboardGetLength(CLIPBOARD_TEXT_RAW);clip.gap=clip.size=0;}
 while(done<count){n=0;while(n<sizeof(buf)&&done+n<count){
   if(paste){if(next(&clip,&reader,&atom)<=0)return TEXT_ERROR_INVALID_TEXT;buf[n++]=atom.ch;}
   else buf[n++]=param;
  }if((e=h_append(r,'A',buf,n)))return e;done+=n;
 }return 0;
}
static int h_native_raw(TextEditor_t* editor,uint32_t msg,uint32_t param,uint32_t unused,int32_t* status){
 int used;WORK(50);unbind_view();used=TextEditorHandleMessage(editor,(Message_e)msg,param,unused,status);unbind_view();WORK(51);return used;
}
/* Source ranges affected by native editing. Unsupported modified deletion keys
 * stay native but end the typing group; no alternate navigation bindings. */
static int h_edit_range(uint32_t msg,uint32_t param,uint32_t* pos,uint32_t* remove,uint32_t* expected){
 uint32_t c=h_caret(),a=h_anchor(),total=h_total(),key=param&~KEY_MOD_CAPS_LOCK;
 int back=0,forward=0,paste=0,cut=0,insert=0;
 if(msg==MSG_CHAR){insert=(param>=32&&param<=255)||param==13||param==9;back=param==8;forward=param==127;paste=param==22;cut=param==24;}
 else{
  back=key==KEY_BACKSPACE;forward=key==KEY_DELETE||key==(KEY_MOD_CTRL|KEY_BACKSPACE);
  paste=key==(KEY_MOD_CTRL|KEY_V);cut=key==(KEY_MOD_CTRL|KEY_X);
 }
 if(!insert&&!back&&!forward&&!paste&&!cut)return 0;
 *pos=c;*remove=0;*expected=insert?1:paste?ClipboardGetLength(CLIPBOARD_TEXT_PLAIN):0;
 if(ed->selection_state){*pos=c<a?c:a;*remove=c>a?c-a:a-c;}
 else if(back&&c){*pos=c-1;*remove=1;}
 else if(forward&&c<total)*remove=1;
 if(cut&&!ed->selection_state)return 0;
 return 1;
}
static int h_touch(HRoot* r,uint32_t pos,uint32_t wide){
 HTx tx;uint32_t where=h_head(r)+r->txoff;
 if(h_get(where+3,&tx,sizeof(tx))||tx.id!=r->group)return TEXT_ERROR_INVALID_TEXT;
 if(pos<tx.minpos||(wide&~tx.wide)){if(pos<tx.minpos)tx.minpos=pos;tx.wide|=wide;return h_packet(where,'T',&tx,sizeof(tx),0);}return 0;
}
static int history_native(TextEditor_t* editor,uint32_t msg,uint32_t param,uint32_t unused,int32_t* status){
 HRoot r;HOp op;uint32_t expected,total,offset,old_count;int e,used;
 if(!BW_HISTORY||h_replaying||!h_active)return h_native_raw(editor,msg,param,unused,status);
 if((e=h_sanitize()))goto fail;
 if(!h_edit_range(msg,param,&op.pos,&op.removed,&expected))return h_native_raw(editor,msg,param,unused,status);
 if(h_root(&r)!=1){e=TEXT_ERROR_INVALID_TEXT;goto fail;}
 if((e=h_room(&r,128+op.removed+(op.removed/56+1)*5+expected+(expected/56+1)*5)))goto fail;
 /* Reclamation can retire a large current group: create a fresh transaction. */
 if(!r.group){h_active=0;if((e=h_begin(4,256)))goto fail;if(h_root(&r)!=1){e=TEXT_ERROR_FILE;goto fail;}}
 if(msg!=MSG_CHAR||expected!=1||op.removed||param=='`')adopt_plain=0;
 op.id=r.group;total=h_total();old_count=r.bytes;offset=h_used(&r);op.added=expected;
 {uint32_t wide=live_file==ed->file_id&&cache_eof&&cache_plain?0:2;
  if(param==13||param==10||param=='`'||expected>1)wide|=3;
  if(param=='*'||param=='_'||param=='\\'||param=='#'||param=='>'||param=='-'||param=='+')wide|=2;
  if(op.removed){View v;uint32_t p=logical(ed->caret_offset),left=op.removed;uint8_t c;
   if(left<=64&&op.pos+left==h_caret()&&!view_open(&v)){while(left--){if(previous(&v,&p,&c)<=0){wide|=3;break;}if(c=='\r'||c=='\n'||c=='`')wide|=3;if(c=='*'||c=='_'||c=='\\'||c=='#'||c=='>'||c=='-'||c=='+')wide|=2;}}
   else wide|=3;
  }
  if((e=h_touch(&r,op.pos,wide)))goto fail;
 }
#if BW_HISTORY >= 2
 used=hi_native(&r,&op,msg,param,unused,status);
 if(*status){e=*status;goto fail;}r.total=total-op.removed+expected;r.lastcaret=op.pos+expected;r.rawcaret=logical(ed->caret_offset);if((e=h_save(&r)))goto fail;h_changed=1;return used;
#else
 if((e=h_append(&r,'O',&op,sizeof(op)))||(e=h_capture(&r,'B',op.pos,op.removed))||(e=h_input(&r,msg,param,expected))){h_trim(&r,old_count-H_ROOT,h_used(&r));goto fail;}
 used=h_native_raw(editor,msg,param,unused,status);
 if(*status||used!=1){e=*status?*status:TEXT_ERROR_INVALID_TEXT;h_trim(&r,old_count-H_ROOT,h_used(&r));goto fail;}
 op.added=expected;r.total=total-op.removed+expected;r.lastcaret=op.pos+expected;r.rawcaret=logical(ed->caret_offset);if((e=h_save(&r)))goto fail;
 if((e=h_packet(h_head(&r)+offset,'O',&op,sizeof(op),0)))goto fail;
 h_changed=1;return used;
#endif
fail:
 h_error=e;++g_history.errors;if(e==TEXT_ERROR_NO_SPACE)++g_history.rejected;*status=e;return 1;
}
static int h_apply_data(HRoot* r,uint32_t offset,uint8_t wanted,uint32_t count){
 uint32_t n,i,used,done=0,pos=logical(ed->caret_offset),encoded_size=0;uint8_t t,buf[56],encoded[60];int e,bulk=count>=56;
 if(!bulk){
  uint32_t q=offset,finished=0;int32_t status=0;
  while(q<h_used(r)&&finished<count){if((e=h_record(h_head(r)+q,&t,&n)))return e;
   if(t==wanted){if(h_get(h_head(r)+q+3,buf,n-5))return TEXT_ERROR_FILE;for(i=0;i<n-5&&finished<count;++i){if(h_native_raw(ed,MSG_CHAR,buf[i],0,&status)!=1||status)return status?status:TEXT_ERROR_FILE;++finished;}}
   else if(t=='T'||t=='O')break;q+=n;
  }return finished==count?0:TEXT_ERROR_INVALID_TEXT;
 }
 h_layout_dirty=1;
 if(bulk){
  uint32_t q=offset,copied=0,oldraw=FileQuerySize(ed->file_id),rawpos=physical(pos),grown=0;View v;
  /* Size first, then grow at EOF and move the trailer once. Chunking the
   * insertion itself would memmove the retained journal for every 56 bytes. */
  while(q<h_used(r)&&copied<count){if((e=h_record(h_head(r)+q,&t,&n)))return e;
   if(t==wanted){if(h_get(h_head(r)+q+3,buf,n-5))return TEXT_ERROR_FILE;for(i=0;i<n-5&&copied<count;++i){encoded_size+=quote_source_byte(buf[i])?3:1;++copied;}}
   else if(t=='T'||t=='O')break;q+=n;
  }if(copied!=count)return TEXT_ERROR_INVALID_TEXT;memset(encoded,0,sizeof(encoded));unbind_view();
  while(grown<encoded_size){uint32_t take=encoded_size-grown;if(take>sizeof(encoded))take=sizeof(encoded);
   if(FileWriteBuffer(ed->file_id,encoded,take,FILE_WRITE_APPEND)!=(int32_t)take){FileSeek(ed->file_id,oldraw,FILE_SEEK_START);FileDeleteAtPosition(grown);unbind_view();return TEXT_ERROR_NO_SPACE;}grown+=take;
  }unbind_view();if(view_open(&v))return TEXT_ERROR_FILE;
  memmove((uint8_t*)v.data+rawpos+encoded_size,v.data+rawpos,oldraw-rawpos);
  if(rawpos<ed->gap_start){ed->gap_start+=encoded_size;ed->gap_end+=encoded_size;}unbind_view();
 }
 while(offset<h_used(r)&&done<count){
  if((e=h_record(h_head(r)+offset,&t,&n)))return e;
  if(t==wanted){if(n-5>sizeof(buf)||h_get(h_head(r)+offset+3,buf,n-5))return TEXT_ERROR_INVALID_TEXT;
   used=0;for(i=0;i<n-5&&done<count;++i){uint8_t c=buf[i];
    if(used+3>sizeof(encoded)){if((e=(bulk?overwrite_controls(pos,encoded,used):h_insert(pos,encoded,used))))return e;pos+=used;used=0;}
    if(quote_source_byte(c)){encoded[used++]=0xb0;encoded[used++]=c;encoded[used++]=0xb0;}else encoded[used++]=c;++done;
   }if(used){if((e=(bulk?overwrite_controls(pos,encoded,used):h_insert(pos,encoded,used))))return e;pos+=used;}
  }else if(t=='T'||t=='O')break;offset+=n;
 }if(done!=count)return TEXT_ERROR_INVALID_TEXT;ed->caret_offset=physical(pos);ed->selection_state=0;return 0;
}
static int h_apply_op(HRoot* r,uint32_t offset,int redo){
 HOp op;View v;Reader reader={0,0};Atom atom;uint32_t a=0,b=0,count=0,target;uint8_t flags=0;int32_t status=0;int e;
 if(h_get(h_head(r)+offset+3,&op,sizeof(op))||view_open(&v))return TEXT_ERROR_FILE;
 target=op.pos+(redo?op.removed:op.added);
 /* Replay a local backspace through the same incremental native operation
  * as typing, rather than rebuilding a selection and repositioning its end. */
 if(target==r->total&&target-op.pos==1&&h_is_eof(&v,logical(ed->caret_offset))&&!ed->selection_state){
  if(h_native_raw(ed,MSG_KEY,KEY_BACKSPACE,0,&status)!=1||status)return status?status:TEXT_ERROR_FILE;
  if((e=h_apply_data(r,offset+sizeof(op)+5,redo?'A':'B',redo?op.added:op.removed)))return e;
  r->total=r->total-(redo?op.removed:op.added)+(redo?op.added:op.removed);return h_save(r);
 }
 if(target<=r->total&&r->total-op.pos<=64&&h_is_eof(&v,logical(ed->caret_offset))){
  TextScan_t reverse;if((e=TextScanInit(ed,&reverse,TEXT_POSITION_CARET)))return e;
  if(TextScanRead(&reverse,r->total-target,0,true,TEXT_BYTES_PLAIN,true,true,false,true,0)!=r->total-target)return TEXT_ERROR_INVALID_TEXT;
  b=logical(reverse.offset);
  if(TextScanRead(&reverse,target-op.pos,0,true,TEXT_BYTES_PLAIN,true,true,false,true,0)!=target-op.pos)return TEXT_ERROR_INVALID_TEXT;
  a=logical(reverse.offset);flags=reverse.flags;
 }else{
  while(count<target){if(next(&v,&reader,&atom)<=0)return TEXT_ERROR_INVALID_TEXT;++count;
   if(count==op.pos){a=reader.pos;flags=reader.flags;}}
  b=reader.pos;if(op.pos==target){a=b;flags=reader.flags;}
 }
 ed->selection_anchor=physical(a);ed->selection_flags=flags;ed->selection_state=a!=b;
 if(b!=logical(ed->caret_offset)&&(e=seek_logical(b,0)))return e;
 if(a!=b&&(h_native_raw(ed,MSG_KEY,KEY_DELETE,0,&status)!=1||status))return status?status:TEXT_ERROR_FILE;
 if((e=h_apply_data(r,offset+sizeof(op)+5,redo?'A':'B',redo?op.added:op.removed)))return e;
 r->total=r->total-(redo?op.removed:op.added)+(redo?op.added:op.removed);return h_save(r);
}
static int h_move(int redo){
 HRoot r;HTx tx;uint32_t p=0,n,id=0,txoff=0,end,previous_id=0;uint8_t t;int e=0;
 WORK(30);if(h_root(&r)!=1||!r.count)return 0;
 /* Persisted relative links survive moving the source and trimming the
  * journal prefix. The root bookmarks the currently applied transaction. */
 end=h_used(&r);
 if(r.current){
  txoff=r.txoff;
  if(h_get(h_head(&r)+txoff+3,&tx,sizeof(tx))||tx.id!=r.current){if((e=h_tx_find(&r,r.current,&txoff,&tx)))return e;}
  if(redo){if(!tx.next||tx.next>=end-txoff)return 0;txoff+=tx.next;
   if(h_get(h_head(&r)+txoff+3,&tx,sizeof(tx)))return TEXT_ERROR_FILE;}
 }else{if(!redo||!r.count)return 0;txoff=0;if(h_get(h_head(&r)+3,&tx,sizeof(tx)))return TEXT_ERROR_FILE;}
 if(h_record(h_head(&r)+txoff,&t,&n)||t!='T'||n!=sizeof(tx)+5)return TEXT_ERROR_INVALID_TEXT;
 id=tx.id;if(tx.next&&tx.next<end-txoff)end=txoff+tx.next;
 if(tx.prev&&tx.prev<=txoff){HTx prior;if(h_get(h_head(&r)+txoff-tx.prev+3,&prior,sizeof(prior)))return TEXT_ERROR_FILE;previous_id=prior.id;}
 WORK(31);h_replaying=1;h_layout_dirty=0;h_view_ok=1;
#if BW_HISTORY >= 2
 (void)p;(void)n;(void)t;
#else
 if(redo){p=txoff+sizeof(tx)+5;while(p<end&&!e){if((e=h_record(h_head(&r)+p,&t,&n)))break;if(t=='O')e=h_apply_op(&r,p,1);p+=n;}}
 else{p=end;while(p>txoff+sizeof(tx)+5&&!e){uint8_t len;if(h_get(h_head(&r)+p-2,&len,1)||len>p){e=TEXT_ERROR_INVALID_TEXT;break;}p-=len;
   if((e=h_record(h_head(&r)+p,&t,&n)))break;if(t=='O')e=h_apply_op(&r,p,0);}}
#endif
 if(!e){
  r.current=redo?id:previous_id;r.txoff=redo?txoff:previous_id?txoff-tx.prev:0;r.group=r.kind=0;
#if BW_HISTORY >= 2
  WORK(32);e=hi_visibility(&r);
#endif
  if(!e)e=h_save(&r);
  if(!e){
   WORK(33);View v;uint32_t start=0,target=tx.minpos<r.total?tx.minpos:r.total,left=r.total-target;uint8_t ch;
   if(view_open(&v))e=TEXT_ERROR_FILE;
   else{if(left<=64){start=h_text_end(&v);while(left--)if(previous(&v,&start,&ch)<=0){e=TEXT_ERROR_INVALID_TEXT;break;}}else start=source_position(&v,target);
    if(!e)start=line_start(&v,start);
    if(start<logical(ed->viewport_offset))h_view_ok=0;
    if(h_layout_dirty&&!h_view_ok){ed->selection_state=0;ed->caret_offset=physical(0);ed->caret_scan_flags=0;ed->viewport_offset=physical(0);ed->viewport_scan_flags=0;}
    if(!e)e=format_from(start,tx.wide&1);

   }
  }
  WORK(34);if(!e)e=h_restore(redo?tx.ac:tx.bc,redo?tx.aa:tx.ba,redo?tx.as:tx.bs);
  WORK(35);if(!e&&h_layout_dirty){int32_t status=0;if(h_native_raw(ed,MSG_REFRESH,0,0,&status)!=1||status)e=status?status:TEXT_ERROR_FILE;}
  if(!e){r.rawcaret=logical(ed->caret_offset);r.lastcaret=redo?tx.ac:tx.bc;e=h_save(&r);}
 }
 WORK(36);h_replaying=h_layout_dirty=0;if(!e){if(redo)++g_history.redos;else ++g_history.undos;}else ++g_history.errors;return e;
}
static int h_event(uint32_t message,uint32_t param,struct Control* control){
 uint32_t key=param&~KEY_MOD_CAPS_LOCK,kind=0;HRoot r;int e;
 if(!BW_HISTORY||!locate()||ed->read_only)return 0;
 /* Native Find/Replace, spell-check and thesaurus bypass history_native. Do not let it mutate
  * retained revisions or invalidate journal positions. Keep plain Find native.
  * Consume both press/release and Ctrl/Cmd variants without ROM patching. */
 if((message==0x1000003&&(((key&0x7f)==KEY_FIND&&(key&(KEY_MOD_CTRL|KEY_MOD_CMD)))||(key&0x7f)==KEY_SPELL_CHECK||((key&0x7f)==KEY_T&&(key&(KEY_MOD_CTRL|KEY_MOD_CMD)))))||(message==0x1000001&&param==20)){
  if(message==0x1000001||!(key&KEY_MOD_KEY_UP))++g_probe.hotkeys;
  control->action=0;return 1;
 }
 if(ed->gap_start>ed->gap_end){g_probe.error=TEXT_ERROR_INVALID_TEXT;control->action=0;return 1;}
 if((message==0x1000003&&(key==(KEY_MOD_CTRL|KEY_Z)||key==(KEY_MOD_CTRL|KEY_Y)||key==(KEY_MOD_CTRL|KEY_MOD_LEFTSHIFT|KEY_Z)||key==(KEY_MOD_CTRL|KEY_MOD_RIGHTSHIFT|KEY_Z)))||(message==0x1000001&&(param==26||param==25))){
  e=h_move(param==25||key!=(KEY_MOD_CTRL|KEY_Z)&&param!=26);g_probe.error=e;live_observe();control->action=3;return 1;
 }
 if(message==0x1000001&&((param>=32&&param<=255)||param==9||param==13))kind=param==13||param==9?4:1;
 else if(message==0x1000001&&(param==8||param==127||param==22||param==24))kind=param==8?2:param==127?3:4;
 else if(message==0x1000003){
  if(key==KEY_BACKSPACE)kind=2;else if(key==KEY_DELETE||key==(KEY_MOD_CTRL|KEY_BACKSPACE))kind=3;
  else if(key==(KEY_MOD_CTRL|KEY_V)||key==(KEY_MOD_CTRL|KEY_X))kind=4;
 }
 if(kind){uint32_t reserve=256;
#if BW_HISTORY == 1
  if(message==0x1000001&&param==13)reserve=2048;
#endif
  e=h_begin(kind,reserve);if(e){g_probe.error=e;++g_history.rejected;control->action=0;return 1;}}
 else if(message==0x1000003&&!(key&KEY_MOD_KEY_UP)&&((key&0x7f)==KEY_LEFT||(key&0x7f)==KEY_RIGHT||(key&0x7f)==KEY_UP||(key&0x7f)==KEY_DOWN||(key&0x7f)==KEY_HOME||(key&0x7f)==KEY_END||(key&0x7f)==KEY_FILE_1||(key&0x7f)==KEY_FILE_2||(key&0x7f)==KEY_FILE_3||(key&0x7f)==KEY_FILE_4||(key&0x7f)==KEY_FILE_5||(key&0x7f)==KEY_FILE_6||(key&0x7f)==KEY_FILE_7||(key&0x7f)==KEY_FILE_8)&&h_root(&r)==1){r.group=r.kind=0;h_save(&r);}
 return 0;
}
