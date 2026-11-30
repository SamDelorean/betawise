import sys,json,subprocess,concurrent.futures
from pathlib import Path
p=Path(__file__).resolve().parent;sys.path.insert(0,str(p));import prepare
jobs=[]
for opt in ['Os','O2']:
 vs=prepare.VARIANTS[1:]
 jobs.append((opt,['huffman']))
 for i in range(0,len(vs),2):jobs.append((opt,vs[i:i+2]))
def run(job):
 opt,vs=job;out=p/'build/neo'/(opt+'-'+vs[0]);cmd=['python3',str(p/'neo.py'),'--variant',*vs,'--opt',opt,'--output',str(out)]
 if (out/'results.json').exists():return str(out)
 subprocess.run(cmd,check=True);return str(out)
with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:list(pool.map(run,jobs))
