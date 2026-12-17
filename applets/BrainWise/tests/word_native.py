"""Shared target-ABI descriptions and word-game native test actions."""
FIELDS=['pool','input','enemies','count','related','source','length','error','cursor','round','cells','matches','eaten','revision','explosion_ms','used_words','group_index','group_name','boss_words_total','boss_words_left']
WIDTHS=dict(pool=264,input=11,enemies=9,count=1,related=1,source=1,length=1,error=1,cursor=1,round=1,cells=9,matches=2,eaten=2,revision=4,explosion_ms=6,used_words=4,group_index=2,group_name=41,boss_words_total=1,boss_words_left=1)
NAMES=['words_'+k for k in FIELDS]+['words_size','words_lanes','words_hunt_cells','words_hunt_cols']
VALUES=['offsetof(BWWordGame,'+k+')' for k in FIELDS]+['sizeof(BWWordGame)','BW_WORD_LANES','BW_WORD_HUNT_CELLS','BW_WORD_HUNT_COLS']
FIXTURE_GROUPS=[set(s.split()) for s in [
    'happy glad joyful merry cheerful','cold chilly icy frosty freezing',
    'quick fast rapid swift speedy','large big huge enormous gigantic',
    'quiet silent hushed noiseless soundless','brave bold daring fearless courageous']]


def vocabulary(w,hunter):
    """Check the authored lesson meanings independently of C game state."""
    assert w['source'] in (1,2,3)



def decode(raw,layout):
    lanes=layout.get('words_lanes',3)
    widths={**WIDTHS,'enemies':3*lanes,'explosion_ms':2*lanes}
    w={k:int.from_bytes(raw[layout['words_'+k]:layout['words_'+k]+widths[k]],'big') for k in FIELDS if k not in ['pool','input','enemies','cells','explosion_ms','group_name']}
    def data(k):return raw[layout['words_'+k]:layout['words_'+k]+widths[k]]
    w['pool']=[data('pool')[i*11:(i+1)*11].split(b'\0')[0].decode('ascii') for i in range(24)]
    w['input']=data('input').split(b'\0')[0].decode('ascii')
    w['group_name']=data('group_name').split(b'\0')[0].decode('ascii')
    w['enemies']=[dict(zip(['word','column','active'],data('enemies')[i*3:(i+1)*3])) for i in range(lanes)]
    w['cells']=list(data('cells'))
    w['explosion_ms']=[int.from_bytes(data('explosion_ms')[i*2:i*2+2],'big') for i in range(lanes)]
    if w['source']==2:
        assert w['count']==0 and w['error'] in (1,2)
        return w
    assert 4<=w['count']<=24 and 0<=w['length']<=10 and w['length']==len(w['input'])
    pool=w['pool'][:w['count']]
    assert not (w['used_words']>>w['count']) and w['used_words'].bit_count()<=13
    assert len(set(pool))==len(pool) and all((1<=len(x)<=3 and all(33<=ord(ch)<=126 for ch in x)) if w['source']==3 else (2<=len(x)<=10 and x.isascii() and x.isalpha() and x.islower()) for x in pool)
    live=[e for e in w['enemies'] if e['active']]
    assert all(e['active'] in (1,2) and e['word']<w['count'] and e['column']<=(26 if lanes==4 else 33) for e in live)
    assert all(w['used_words']&(1<<e['word']) for e in live)
    live_words=[pool[e['word']] for e in live]
    assert len(set(live_words))==len(live_words)
    assert all(not a.startswith(b) for a in live_words for b in live_words if a!=b)
    assert all((e['active']==2 and 0<w['explosion_ms'][i]<=320)or(e['active']!=2 and w['explosion_ms'][i]==0) for i,e in enumerate(w['enemies']))
    return w


def checks(thesaurus=False,as3000=False):
    up,down,left,right,esc=('Cursor Up','Cursor Down','Cursor Left','Cursor Right','Esc') if as3000 else ('Up','Down','Left','Right','Escape')
    def keys(name,seq,expect,**kw):return dict(name=name,keys=seq,expect=expect,**kw)
    enter=['Enter'] if not as3000 else []
    text={'text':'\r'} if as3000 else {}
    result=[
        keys('Math Defender menu',[],dict(mode=0,activity=0,topic=0)),
        keys('Number Hunter menu',[up,right],dict(mode=0,activity=1,menu_row=0)),
        keys('word menu only offers Thesaurus',[right,down],dict(mode=0,activity=2,topic=1)),
        keys('no built-in source',[left],dict(mode=0,activity=2,topic=1)),
        keys('start Word Defense',enter,dict(mode=1 if thesaurus else 3,activity=2,lives=3,hits=0),**text,seed=7,word_expect=dict(source=1 if thesaurus else 2)),
    ]
    if thesaurus:
        result += [
            keys('highlight typed prefix',[],dict(mode=1,hits=0),word_prefix=True,word_expect=dict(length=1,error=0)),
            keys('ignore typo and flash target',[],dict(mode=1,misses=1),word_typo=True,word_flash=True,word_expect=dict(length=1)),
            keys('flash expires with prefix intact',[],dict(mode=1,lock=0),word_expect=dict(length=1,error=0)),
            keys('complete word auto fires',[],dict(mode=1,hits=1,score=10),word_finish=True,word_beam=not as3000,word_burst=as3000),
            keys('pause Word Defense',[esc],dict(mode=2)),
            keys('word refresh',[],dict(mode=2,hits=1),refresh=True),
            *([] if as3000 else [keys('word focus round trip',['Applets','Home','Enter','Applets','Home','Down','Enter'],dict(mode=2,activity=2,hits=1))]),
            *([
                keys('controlled three-word boss',[],dict(mode=1,boss=1,hits=10,score=100),text=' ',word_boss_fixture=True,word_expect=dict(boss_words_total=3,boss_words_left=3)),
                keys('first boss word explosion',[],dict(mode=1,boss=2,hits=11,score=110),word_finish=True,word_burst=True,word_expect=dict(boss_words_left=3)),
                keys('second boss word explosion',[],dict(mode=1,boss=2,hits=12,score=120),word_finish=True,word_burst=True,word_expect=dict(boss_words_left=2)),
                keys('final boss word bonus',[],dict(mode=1,boss=2,hits=13,score=230),word_finish=True,word_burst=True,word_expect=dict(boss_words_left=1)),
                keys('pause completed boss',[esc],dict(mode=2)),
            ] if as3000 else []),
            keys('Word Defense menu',[esc],dict(mode=0,topic=1)),
        ]
    else:
        result += [
            keys('unavailable refresh',[],dict(mode=3),refresh=True,word_expect=dict(count=0,error=1)),
            keys('unavailable retry',enter,dict(mode=3),**text,word_expect=dict(count=0,error=1)),
            keys('unavailable menu',[esc],dict(mode=0)),
        ]
    result += [
        keys('choose Word Hunter',[up,right,down],dict(mode=0,activity=3,topic=1)),
        keys('start Word Hunter',enter,dict(mode=1 if thesaurus else 3,activity=3,hits=0),**text,seed=21,word_expect=dict(source=1 if thesaurus else 2)),
    ]
    if thesaurus:
        result += [
            *([keys('Hunter fourth-row cursor',[down,down,down,right],dict(mode=1),word_expect=dict(cursor=7)),
               keys('Hunter corner bounds',[right,down],dict(mode=1),word_expect=dict(cursor=7))] if as3000 else []),
            keys('collect synonym',[],dict(mode=1,hits=1,score=10),word_pick=True),
            keys('reject non-synonym',[],dict(mode=1,misses=1,lives=2),word_wrong=True,word_expect=dict(error=1)),
            keys('pause Word Hunter',[esc],dict(mode=2)),
            keys('hunter refresh',[],dict(mode=2,hits=1,lives=2),refresh=True),
            keys('resume Hunter',['Space'] if not as3000 else [],dict(mode=1),**({'text':' '} if as3000 else {})),
            keys('second synonym',[],dict(mode=1,hits=2),word_pick=True),
            keys('complete synonym round',[],dict(mode=1,hits=3),word_pick=True,word_expect=dict(round=2,eaten=0,source=1)),
            keys('hunter menu',[esc,esc],dict(mode=0)),
        ]
    else:result += [keys('Hunter unavailable menu',[esc],dict(mode=0),word_expect=dict(count=0,error=1))]
    result += [
        keys('choose numeric key drill',[up,left,down,right,right,right],dict(mode=0,activity=2,topic=4)),
        keys('start numeric key drill',enter,dict(mode=1,activity=2,hits=0),**text,seed=31,word_expect=dict(source=3)),
        *([keys('four simultaneous key lanes',[],dict(mode=1,lanes=4,hits=0),min_word_active=4)] if as3000 else []),
        keys('type numeric key',[],dict(mode=1,hits=1,score=10),word_finish=True),
    ]
    return result
