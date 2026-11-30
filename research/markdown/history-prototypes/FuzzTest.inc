/* Test-only guest driver: absent from release builds. Actual hooks/native ROM
 * execute every event. Expected buffers come from the independent browser. */
volatile struct {uint32_t step,error,actual_caret,actual_length;} g_fuzz;
static int fuzz_message(uint32_t message,uint32_t param){
 struct Control c;int32_t status=0;ProcessMessage((Message_e)message,param,(uint32_t*)&c);
 if(g_probe.error)return g_probe.error;
 if(c.action==1){if(h_native_raw(ed,message==0x1000001?MSG_CHAR:MSG_KEY,param,0,&status)!=1||status)return status?status:1;}
 /* The hook/native operations already update layout; screen samples verify
  * the final result without a redundant outer repaint after every event. */
 return 0;
}
static uint32_t fuzz_u16(const volatile uint8_t* p){return ((uint32_t)p[0]<<8)|p[1];}
static int fuzz_seek(uint32_t pos){
 HRoot r;int e;ed->selection_state=0;
 if(h_root(&r)==1){r.group=r.kind=0;if((e=h_save(&r)))return e;}
 return h_seek(pos,1);
}
/* A property case starts with an empty undo stack, not the previous case's
 * retained transactions. Reset only the disposable file via native APIs. */
static int fuzz_reset(void){
 FontHeader_t* fonts[4];uint32_t i,max=ed->max_length;uint16_t file=ed->file_id,width=ed->width,height=ed->height;int e;
 for(i=0;i<4;++i)fonts[i]=ed->fonts[i];
 unbind_view();if(FileSetCurrentLength(0)!=0)return 204;
 if((e=TextEditorInit(ed,file,TEXT_EDITOR_EDITABLE,max,0,0,width,height)))return e;
 if((e=TextEditorSetFonts(ed,fonts[0],fonts[1],fonts[2],fonts[3],0)))return e;
 unbind_view();live_file=0;cache_eof=0;h_active=h_replaying=h_changed=h_created=h_layout_dirty=h_view_ok=0;h_error=0;
 return 0;
}
/* Independent, small decoder: does not use the production lexer/count/cache.
 * Verifies the whole buffer, caret ordinal, root count, packet framing and gap. */
static int fuzz_check(const uint8_t* expected,uint32_t length,uint32_t caret,uint32_t px){
 uint8_t* b;uint32_t size,p=0,count=0,cp,seen=0,flags=0,i,atcaret=0,have=0;HRoot root;
 if(ed->gap_start>=ed->gap_end)return 101;
 size=FileQuerySize(ed->file_id);if(ed->gap_end>size)return 102;
 b=FileBindState(ed->file_id,0,0,0,0);if(!b)return 103;
 for(i=ed->gap_start;i<ed->gap_end;++i)if(b[i]!=0xa7)return 104;
 cp=ed->caret_offset;
 while(p<size){uint8_t ch;
  if(!have&&p>=cp){atcaret=count;have=1;}
  if(p==ed->gap_start){p=ed->gap_end;continue;}
  ch=b[p];
  if(ch==0xbf){uint32_t n=p+1<size?b[p+1]:0;if(n<4||p+n>size||b[p+n-2]!=n||b[p+n-1]!=0xbf)return 105;p+=n;continue;}
  if(ch==0xb1||ch==0xb2){if(p+2>=size||b[p+2]!=ch)return 106;flags=ch==0xb1?flags|b[p+1]:flags&~b[p+1];p+=3;continue;}
  if(ch==0xb0){if(p+2>=size||b[p+2]!=ch)return 107;ch=b[p+1];p+=3;}else ++p;
  if(flags&1||ch==0x8f)continue;if(ch==0x81)ch=32;
  if(count>=length||expected[count]!=ch)return 108;++count;
 }
 if(!have)atcaret=count;g_fuzz.actual_caret=atcaret;g_fuzz.actual_length=count;
 if(count!=length)return 109;if(atcaret!=caret)return 110;
 if(ed->caret_x!=px||ed->caret_y)return 111;
 if(h_root(&root)==1&&root.total!=count)return 112;
 return 0;
}
uint32_t FuzzTestBatch(const uint8_t* data,uint32_t size){
 uint32_t offset=0,pos,n,len,want,caret,px,kind,j;int e=0;
 if(!BW_PLAIN||!locate())return 200;
 g_fuzz.step=0;g_fuzz.error=0;
 while(offset<size){
  if(size-offset<11){e=201;break;}
  kind=data[offset];pos=fuzz_u16(data+offset+1);n=fuzz_u16(data+offset+3);len=data[offset+5];want=data[offset+6];caret=fuzz_u16(data+offset+7);px=fuzz_u16(data+offset+9);offset+=11;
  if(size-offset<len+want){e=202;break;}
  if(kind==0&&!n)e=fuzz_reset();
  else if(kind==0){uint32_t total=h_total();e=fuzz_seek(0);for(j=0;j<total&&!e;++j)e=fuzz_message(0x1000003,KEY_MOD_LEFTSHIFT|KEY_RIGHT);if(!e&&total)e=fuzz_message(0x1000003,KEY_DELETE);}
  else if(kind==3||kind==4)e=fuzz_message(0x1000003,KEY_MOD_CTRL|(kind==3?KEY_Z:KEY_Y));
  else{
   if((e=fuzz_seek(pos+(kind==2||kind==5?n:0))))break;
   if(kind==2){for(j=0;j<n&&!e;++j)e=fuzz_message(0x1000003,KEY_BACKSPACE);}
   else if(kind==1||kind==5){
    if(kind==5)for(j=0;j<n&&!e;++j)e=fuzz_message(0x1000003,KEY_MOD_LEFTSHIFT|KEY_LEFT);
    for(j=0;j<len&&!e;++j)e=fuzz_message(0x1000001,data[offset+j]);
   }else e=203;
  }
  if(!e)e=fuzz_check(data+offset+len,want,caret,px);
  if(e)break;offset+=len+want;++g_fuzz.step;
 }
 g_fuzz.error=e;return e;
}
