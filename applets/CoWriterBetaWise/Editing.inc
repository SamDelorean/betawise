/* Native edits operate on the current file; temporary storage is word/prefix sized. */
static int word(uint8_t c){return live_word(c)||c=='_'||c>=0xc0;}
static uint8_t flags_at(const View* v,uint32_t pos){
 uint32_t p=0;uint8_t flags=0;
 while(p<pos&&p<v->n){
  uint32_t limit=p<v->gap&&v->gap<pos?v->gap:pos;
  const uint8_t* q=v->data+p+(p>=v->gap?v->size:0);
  while(p<limit&&*q<0x80){++q;++p;}
  if(p>=pos)break;if(p==limit)continue;
  /* Only controls affect flags; glyph traversal is not needed here. */
  {uint8_t c=at(v,p);if(c==0xbf){uint32_t n=at(v,p+1);if(n<4||n>v->n-p)break;p+=n;}
   else if(c==0xb1||c==0xb2){if(p+2>=v->n||at(v,p+2)!=c)break;if(c==0xb1)flags|=at(v,p+1);else flags&=~at(v,p+1);p+=3;}
   else p+=c==0xb0?3:1;
  }
 }return flags;
}
static int literal(const View* v,uint32_t caret){
 uint32_t start=0,fence=0,p=caret,count=0,slash=0;uint8_t flags=0,c=0;Reader r;Atom a,b;Line l;int escaped=0;uint32_t recent=0,ticks=0;
 if(live_file==ed->file_id&&cache_eof&&h_is_eof(v,caret)){if(cache_literal)return 1;}
 else{
 start=line_start(v,caret);
 context(v,start,&fence,&flags);l=line_info(v,start,fence);if(l.code)return 1;
 r.pos=start;r.flags=flags;
 while(next(v,&r,&a)>0&&a.text<caret){
  if(a.ch=='`'&&!escaped){Reader q=r;count=1;while(next(v,&q,&b)>0&&b.ch=='`'&&b.text<caret)++count;
   if(!ticks)ticks=count;else if(ticks==count)ticks=0;
   while(--count)next(v,&r,&b);
  }
  escaped=a.ch=='\\'&&!escaped;
 }
 if(ticks)return 1;
 }
 while(previous(v,&p,&c)>0&&c=='\\')++slash;if(slash&1)return 1;
 p=caret;
 while(previous(v,&p,&c)>0&&!live_space(c)){
  if(c=='@')return 1;recent=(recent<<8)|c;if((recent&0xffffff)==0x2f2f3a||recent==0x2e777777)return 1;
 }
 return 0;
}
/* Select a local range, invoke native Delete, then native character insertion.
 * The return value includes any native metadata normalization in the size delta. */
static int replace_local(uint32_t a,uint32_t b,const uint8_t* bytes,uint32_t n,uint32_t restore){
 View v;uint32_t distance=0,i;int32_t status=0;uint8_t f;int err,was_end=0;
 if((err=view_open(&v)))return err;if(a>b||b>v.n)return TEXT_ERROR_INVALID_TEXT;
 f=flags_at(&v,a);
 if(restore!=UINT32_MAX){
  Reader r={b,flags_at(&v,b)};Atom atom;
  while(next(&v,&r,&atom)>0&&atom.text<restore)++distance;
  was_end=restore==v.n;
 }
 ed->selection_anchor=physical(a);ed->selection_flags=f;ed->selection_state=a!=b;
 if((err=seek_logical(b,0)))return err;
 if(a!=b&&history_native(ed,MSG_KEY,KEY_DELETE,0,&status)!=1)return TEXT_ERROR_INVALID_TEXT;
 if(status)return status;
 for(i=0;i<n;++i){if(history_native(ed,MSG_CHAR,bytes[i],0,&status)!=1||status)return status?status:TEXT_ERROR_INVALID_TEXT;}
 if((err=view_open(&v)))return err;
 if(restore!=UINT32_MAX){
  Reader r={logical(ed->caret_offset),ed->caret_scan_flags};Atom atom;
  while(distance&&next(&v,&r,&atom)>0)--distance;
  if(distance)return TEXT_ERROR_INVALID_TEXT;
  if((err=seek_logical(was_end?v.n:r.pos,0)))return err;
 }
 live_changed=1;return 0;
}
static int smart_dash(void){
 View v;uint32_t caret,p,q,hend,hstart,rs;uint8_t c=0,dash;int rightspace=0,leftspace=0,numeric=1,have=0,err;
 if((err=view_open(&v)))return -err;caret=p=logical(ed->caret_offset);
 while((q=p,previous(&v,&q,&c))>0&&word(c)){if(c<'0'||c>'9')numeric=0;p=q;have=1;}
 if(!have)return 0;rs=p;
 while((q=p,previous(&v,&q,&c))>0&&c==' '){p=q;rightspace=1;}
 hend=p;
 while((q=p,previous(&v,&q,&c))>0&&c=='-')p=q;
 hstart=p;if(hend-hstart<1||hend-hstart>2)return 0;
 while((q=p,previous(&v,&q,&c))>0&&c==' '){p=q;leftspace=1;}
 have=0;
 while((q=p,previous(&v,&q,&c))>0&&word(c)){if(c<'0'||c>'9')numeric=0;p=q;have=1;}
 if(!have||(hend-hstart==1&&!(leftspace&&rightspace)))return 0;
 dash=leftspace||numeric?0x96:0x97;
 (void)rs;err=replace_local(hstart,hend,&dash,1,caret);return err?-err:1;
}
static int smart_elision(void){
 static const char*const words[]={"tis","twas","twere","em","cause","cuz","bout","round","til","till"};
 View v;uint32_t caret,p,q,n=0,i,j;uint8_t c=0,rev[8],apostrophe=0x92;int numeric=1,err;
 if((err=view_open(&v)))return -err;caret=p=logical(ed->caret_offset);
 while((q=p,previous(&v,&q,&c))>0&&word(c)){
  if(n<sizeof(rev))rev[n]=c;++n;if(c<'0'||c>'9')numeric=0;p=q;
 }
 /* Abbreviated decades have a trailing s. */
 if(n>=2&&n<=sizeof(rev)&&rev[0]=='s'){numeric=1;for(i=1;i<n;++i)if(rev[i]<'0'||rev[i]>'9')numeric=0;}
 q=p;if(!n||previous(&v,&q,&c)<=0||c!=0x91)return 0;
 if(!numeric){
  for(i=0;i<sizeof(words)/sizeof(words[0]);++i){
   if(strlen(words[i])!=n||n>sizeof(rev))continue;
   for(j=0;j<n;++j)if((rev[n-1-j]|32)!=(uint8_t)words[i][j])break;
   if(j==n)break;
  }
  if(i==sizeof(words)/sizeof(words[0]))return 0;
 }
 err=replace_local(q,p,&apostrophe,1,caret);return err?-err:1;
}
static int smart_character(uint32_t* character){
 View v;uint32_t p,q;uint8_t c=0;int err,changed=0,prior=0;
 if(!smart_quotes&&!smart_dashes)return 0;
 if(*character!='\''&&*character!='"'&&*character!=' '&&*character!='\r'&&*character!='\t'&&*character!='.'&&*character!=',')return 0;
 if((err=view_open(&v)))return -err;p=logical(ed->caret_offset);if(literal(&v,p))return 0;
 if(smart_dashes&&live_space(*character)){err=smart_dash();if(err<0)return err;changed|=err;}
 if(smart_quotes&&(live_space(*character)||*character=='.'||*character==',')){err=smart_elision();if(err<0)return err;changed|=err;}
 if(smart_quotes&&(*character=='\''||*character=='"')){
  if((err=view_open(&v)))return -err;p=logical(ed->caret_offset);
  while((prior=(q=p,previous(&v,&q,&c)))>0&&(c=='*'||c=='_'))p=q;
  if(prior<=0)c=0;
  if(live_space(c)||c=='('||c=='['||c=='{'||c==0x91||c==0x93||c==0x96||c==0x97)*character=*character=='\''?0x91:0x93;
  else *character=*character=='\''?0x92:0x94;
  return 1;
 }
 return changed;
}
static int list_enter(uint8_t* prefix,uint32_t* n){
 View v;Reader r;Atom a;Line l;uint32_t start,caret,fence;uint8_t flags;uint32_t i=0,value=0,marker=0;int err,empty=1;
 *n=0;if(view_open(&v))return 0;caret=logical(ed->caret_offset);if(literal(&v,caret))return 0;
 start=line_start(&v,caret);context(&v,start,&fence,&flags);l=line_info(&v,start,fence);
 if(!l.list||l.body>48)return 0;r.pos=start;r.flags=flags;
 while(i<l.body&&next(&v,&r,&a)>0){prefix[i++]=a.ch;}
 if(i!=l.body||r.pos>caret)return 0;
 while(next(&v,&r,&a)>0&&a.ch!='\r'&&a.ch!='\n')if(a.ch!=' '&&a.ch!='\t')empty=0;
 if(empty){err=replace_local(start,caret,0,0,UINT32_MAX);return err?-err:1;}
 *n=l.body;
 if(l.list==2){
  uint8_t digits[6] __attribute__((aligned(2))),separator=prefix[l.body-2];uint32_t d=0,k;
  while(marker<l.body&&(prefix[marker]==' '||prefix[marker]=='\t'))++marker;
  for(k=marker;k<l.body-2;++k)value=value*10+prefix[k]-'0';
  if(value==999999){*n=0;return 0;}++value;
  do{digits[d++]=value%10+'0';value/=10;}while(value);
  i=marker;while(d)prefix[i++]=digits[--d];prefix[i++]=separator;prefix[i++]=' ';*n=i;
 }
 return 0;
}
static int live_event(uint32_t message,uint32_t param,struct Control* control){
 View before,after;uint32_t oldcaret,start,oldline,prefix_n=0,i,key=param&~KEY_MOD_CAPS_LOCK;
 uint8_t prefix[64] __attribute__((aligned(2)));int32_t status=0,used;int err=0,manual=0,quick=0,changed=0,propagate=0,clip=0;
 ++g_perf.events;g_perf.message=message;g_perf.param=param;g_perf.phase=1;
 if(!locate()){g_perf.phase=4;return 0;}
 if((err=view_open(&before))){g_probe.error=err;control->action=0;g_perf.phase=4;return 1;}
 if(message==0x1000003){
  if(key==(KEY_MOD_CTRL|KEY_MOD_ALT|KEY_Q)){smart_quotes=!smart_quotes;++g_probe.hotkeys;control->action=0;g_perf.phase=4;return 1;}
  if(key==(KEY_MOD_CTRL|KEY_MOD_ALT|KEY_D)){smart_dashes=!smart_dashes;++g_probe.hotkeys;control->action=0;g_perf.phase=4;return 1;}
 }
 oldcaret=logical(ed->caret_offset);
 oldline=live_file==ed->file_id&&cache_eof&&h_is_eof(&before,oldcaret)?cache_line:line_start(&before,oldcaret);
 clip=(message==0x1000003&&(key==(KEY_MOD_CTRL|KEY_C)||key==(KEY_MOD_CTRL|KEY_X)))||(message==0x1000001&&(param==3||param==24));
 if(message==0x1000001&&((param>=32&&param<=255)||param==13||param==9)&&ed->selection_state){
  if(history_native(ed,MSG_KEY,KEY_DELETE,0,&status)!=1||status){err=status?status:TEXT_ERROR_INVALID_TEXT;goto done;}
  manual=propagate=1;if(view_open(&before)){err=TEXT_ERROR_FILE;goto done;}oldcaret=logical(ed->caret_offset);oldline=line_start(&before,oldcaret);
 }
 if(message==0x1000001){
  used=BW_PLAIN?0:smart_character(&param);if(used<0){err=-used;goto done;}manual|=used;
  if(!BW_PLAIN&&param==13){used=list_enter(prefix,&prefix_n);if(used<0){err=-used;goto done;}if(used){manual=changed=propagate=1;goto styled;}}
 }
 quick=message==0x1000001&&!manual&&!ed->selection_state&&param>=32&&param<=255&&param!='*'&&param!='_'&&param!='`'&&param!='\\'&&param!='#'&&param!='>'&&param!='-'&&param!='+'&&
  live_file==ed->file_id&&cache_eof&&h_is_eof(&before,oldcaret)&&!cache_pending&&cache_last!='_'&&(ed->caret_scan_flags&12)==cache_flags;
 used=history_native(ed,message==0x1000001?MSG_CHAR:MSG_KEY,param,0,&status);
 if(used!=1){g_perf.phase=4;return 0;}
 if(status){err=status;goto done;}
 if(view_open(&after)){err=TEXT_ERROR_FILE;goto done;}
 changed=after.n!=before.n||manual;
 /* Metadata-neutral selection/copy/navigation continue exactly as native keys. */
 if(!changed&&message==0x1000003){if(clip)g_probe.clip_length=ClipboardGet((void*)g_probe.clip,127,CLIPBOARD_TEXT_PLAIN);live_observe();control->action=0;g_perf.phase=4;return 1;}
 if(prefix_n){for(i=0;i<prefix_n;++i)if(history_native(ed,MSG_CHAR,prefix[i],0,&status)!=1||status){err=status?status:TEXT_ERROR_INVALID_TEXT;goto done;}}
 if(message==0x1000001&&(param==13||param==10||param==8||param==127||param=='`'||param==22||param==24))propagate=1;
 if(message==0x1000003)propagate=1;
styled:
 if(quick){
  ++g_perf.fastpath;cache_caret=logical(ed->caret_offset);cache_last=param;
 }else{
  if(view_open(&after)){err=TEXT_ERROR_FILE;goto done;}
  start=line_start(&after,logical(ed->caret_offset));
  if(propagate&&start>oldline)start=oldline;
  err=format_from(start,propagate);manual|=live_changed;
 }
done:
 g_probe.error=err;if(clip)g_probe.clip_length=ClipboardGet((void*)g_probe.clip,127,CLIPBOARD_TEXT_PLAIN);
 live_observe();control->action=manual?3:0;g_perf.phase=4;return 1;
}
