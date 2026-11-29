"""Provenance, boundaries, CCR proofs and relocated late folding."""
import os,sys,unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'tools'))
import post_cleanup as post
import relative_calls as adapter

LABEL='__bw_call_0000000000000000_0'
SITE=dict(label=LABEL,kind='address',register='%a0',target='target')

def wrap(code):
    return '.type f,@function\nf:\n'+code+'\n\trts\n.size f,.-f\n'

def lea(base='%pc'):
    return LABEL+':\n\tlea (0:w,'+base+'),%a0\n\t.reloc .-2,R_68K_'+('PC16' if base=='%pc' else '16')+',target'

def transform(text,site=SITE,disabled=()):
    return post.transform(dict(object='test',sites=[site]),text,set(disabled))

class Cleanup(unittest.TestCase):
    def setUp(self):
        self.env=patch.dict(os.environ,OS3K_CLEANUP='1',OS3K_POST_CLEANUP='1',OS3K_FOLD='1',OS3K_TST_CLEANUP='1');self.env.start();self.addCleanup(self.env.stop)

    def test_copy(self):
        for slot,frame in [('%d2',''),('-4(%fp)','\tlink.w %fp,#-8\n'),('4(%sp)','')]:
            for dest in ['%a0','%a1']:
                text=wrap(frame+lea()+'\n\tmove.l %a0,'+slot+'\n\tmove.l '+slot+','+dest)
                result=transform(text)
                self.assertIn('move.l %a0,'+slot,result)
                if slot=='%d2' and dest=='%a1':self.assertEqual(result,text)
                else:self.assertNotIn('move.l '+slot+','+dest,result)

    def test_boundaries(self):
        for gap in ['.Lentry:\n','#APP\n\tnop\n#NO_APP\n','.align 4\n']:
            text=wrap(lea()+'\n\tmove.l %a0,4(%sp)\n'+gap+'\tmove.l 4(%sp),%a0')
            self.assertEqual(transform(text),text)
        for slot in ['(%a2)','-4(%sp)','-4(%fp)']:
            text=wrap(lea()+'\n\tmove.l %a0,'+slot+'\n\tmove.l '+slot+',%a0')
            self.assertEqual(transform(text),text)
        text=wrap(lea()+'\n\tmove.w %a0,4(%sp)\n\tmove.l 4(%sp),%a0')
        self.assertEqual(transform(text),text)

    def test_late_fold_and_fallback(self):
        text=wrap(lea('%a5')+'\n\tmoveq #3,%d1\n\tmove.l 14(%a0),%a0')
        result=transform(text)
        self.assertNotIn('lea ',result)
        self.assertIn('target-0x80000000+14',result)
        self.assertIn('.set '+LABEL+'__ea,.+2',result)
        self.assertEqual(transform(text,disabled={LABEL}),text)
        rom=wrap(lea()+'\n\tmoveq #3,%d1\n\ttst.l 14(%a0)\n\tmove.l #0,%a0')
        self.assertIn('lea ',transform(rom))  # 68000 TST cannot use PC-relative EA.
        live=wrap(lea('%a5')+'\n\tmove.l (%a0),%d0\n\tmove.l %a0,%a1')
        self.assertIn('lea ',transform(live))

    def test_tst_provenance_and_cycle(self):
        header=LABEL+':\n\tpea (0:w,%pc)\n\t.reloc .-2,R_68K_PC16,target\n'
        marker=post.TST_MARK+LABEL+'\n'
        tail='\ttst.l (%sp)\n\tmove.l #0,%d0'
        self.assertIn('tst.l',transform(wrap(header+tail)))
        self.assertNotIn('tst.l',transform(wrap(header+marker+tail)))
        self.assertIn('tst.l',transform(wrap(header+marker+'\ttst.l (%sp)\n\tscs %d1')))
        other='__bw_call_0000000000000000_1'
        cycle=wrap('.Lloop:\n'+header+marker+'\ttst.l (%sp)\n'+other+':\n\tpea (0:w,%pc)\n\t.reloc .-2,R_68K_PC16,target\n'+post.TST_MARK+other+'\n\ttst.l (%sp)\n\tbra .Lloop')
        r=post.transform(dict(object='cycle',sites=[SITE,dict(SITE,label=other)]),cycle,set())
        self.assertEqual(r.count('tst.l'),2)

    def test_only_final_tst_deletion(self):
        source=wrap('\tmove.l target@GOT(%a5),-(%sp)\n\tmoveq #0,%d0')
        record=adapter.make_record(source, Path('/tmp/post-tst-proof.o'))
        with patch('flag_cleanup.removable_sites', side_effect=AssertionError('pre-render query')):
            result=adapter.render(record,set(),{s['label'] for s in record['sites']})
        self.assertNotIn('tst.l',result)
        self.assertNotIn(post.TST_MARK,result)

    def test_disable(self):
        text=wrap(lea()+'\n\tmove.l %a0,%d2\n\tmove.l %d2,%a0')
        for key in ['OS3K_CLEANUP','OS3K_POST_CLEANUP']:
            with patch.dict(os.environ,{key:'0'}):self.assertEqual(transform(text),text)

if __name__=='__main__':unittest.main()
