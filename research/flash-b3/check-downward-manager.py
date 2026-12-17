"""Static transfer call checks on two private Windows Manager executables."""
from pathlib import Path
import subprocess, hashlib, re
here=Path(__file__).resolve().parent
ws=here.parents[2]
host=ws/'Ghidra/NEOManager3_9_3USPC-extracted/payload/Program Files/AlphaSmart/AlphaSmart Manager 2'
for name,read,send in [('NEOManager',0x431d19,0x431da5),('AlphaSmartManager2',0x433de4,0x433e5b)]:
    exe=host/(name+'.exe')
    text=subprocess.check_output(['objdump','-d','-Mintel',f'--start-address={read}',f'--stop-address={send+5}',exe],text=True)
    assert re.search(f'{read:x}:.*call',text) and re.search(f'{send:x}:.*call',text)
    assert 'movzx  bp,BYTE PTR [ecx]' in text and 'push   0x2' in text
    print(name,hashlib.sha256(exe.read_bytes()).hexdigest(),hex(read),hex(send),'block read, byte sum, transfer call')
