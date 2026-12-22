import csv, pathlib, argparse
from itertools import groupby
from statistics import median

# Use only native contrast to choose reference events. The overlay log is used
# after event selection. If two reference projections differ by >150 ms,
# the timing comparison is unverified. Inspect raw samples for occlusions.
base=pathlib.Path('work/qa')
stages=('normal','minimized','restored')
def read(fn):
 with fn.open() as handle:return [list(map(int,x)) for x in csv.reader(handle) if x and x[0]!='ms']
def has_reference(rows):
 # A continuously obscured panel can hide an entire line.
 if not rows or rows[-1][0]-rows[0][0]<2000:return False
 visible=[r[0] for r in rows if r[2]>=0 and r[4]>=70]
 if not visible:return False
 times=[rows[0][0],*visible,rows[-1][0]]
 return max(b-a for a,b in zip(times,times[1:]))<750

def bright(rows):
 # Infer a reference from persistent contrast, ignoring dim transitional noise.
 # This intentionally does not read the overlay trace or use an anchor coordinate.
 result=[]
 # A solitary flash followed by multiple dim frames is not the start of
 # a sustained highlight. Keep every previously detected event. Move its
 # onset only if the subsequent continuous highlight independently qualifies.
 visible=((i,x) for i,x in enumerate(rows) if x[4]>=70)
 for idx, g in groupby(visible,lambda pair:pair[1][2]):
  indexed=list(g)
  block=[x for _,x in indexed]
  if len(block)>2 and indexed[1][0]-indexed[0][0]>=3:
   start=indexed[1][0]
   for j,x in indexed[1:]:
    if j!=start and rows[j-1][4]<70:break
    if x[0]-rows[start][0]>=320:
     block=block[1:]
     break
  if block[-1][0]-block[0][0]<320:continue
  if result and result[-1][2]==idx:continue
  result.append(block[0])
 return [x for x in result if x[0]-rows[0][0]>=2000]
def ticks(rows):
 m={}
 for a,b in zip(rows,rows[1:]):
  if b[1]==a[1]+1 and b[0]-a[0]<140:m[b[1]]=(a[0]+b[0])//2
 return m
def align(t,src,dst):
 offsets=[dst[k]-src[k] for k in src if k in dst and abs(src[k]-t)<3200]
 if len(offsets)<3:return None
 return t+round(median(offsets))
def phase_break(anchors,start,t):
 # Require an anomalous interval between consecutive slider readings.
 return any(k-1 in anchors and start+6500<v<t+3200 and
            not 800<=v-anchors[k-1]<=1300 for k,v in anchors.items())
def hidden_time(t,u,normal,hidden,restored,start,restart):
 # This calibration has no access to the app trace. Both local estimates
 # require at least three shared anchors. If a visible timer changed phase,
 # independently project each visible highlight from its own initial anchors.
 # The other visible replay must corroborate both projections locally.
 a=align(t,normal,hidden)
 b=align(u,restored,hidden)
 if a is None or b is None:return None
 if abs(a-b)<=150:return (a+b)//2
 bad_a=phase_break(normal,start,t)
 bad_b=phase_break(restored,restart,u)
 if bad_a==bad_b:return None
 x=align(start+3500,normal,hidden)
 y=align(restart+3500,restored,hidden)
 if x is None or y is None:return None
 x+=t-start-3500
 y+=u-restart-3500
 check=b if bad_a else a
 if max(x,y,check)-min(x,y,check)>150:return None
 return (x+y)//2
def match(log,epoch,row,expected):
 for v in log:
  if v[1]!=epoch or v[4]!=4 or v[5]!=1 or v[3]<0:continue
  if len(v)>=8 and v[6:8]!=[1,1]:continue
  if v[0] < expected-1200 or v[0]>=expected+1500:continue
  if v[3]==row or v[0]>=expected:return v
 return None
def instrument(song):
 logs={};native={};anchors={};refs={}
 for stage in stages:
  prefix=base/f'{song}-{stage}'
  overlay=pathlib.Path(str(prefix)+'-overlay.csv')
  if not overlay.exists():continue
  logs[stage]=read(overlay)
  native[stage]=read(pathlib.Path(str(prefix)+'-native.csv'))
  anchors[stage]=ticks(native[stage])
  refs[stage]=bright(native[stage])
 if not logs:return []
 if len(logs)!=3:return [[s,song,0,'','','','','false'] for s in stages]

 events=[]
 print("Song",song)
 if not has_reference(native['normal']) or not has_reference(native['restored']):
  print("Reference coverage incomplete, repeat this whole triplet")
  return [[s,song,0,'','','','','false'] for s in stages]
 if not refs['normal']:
  print("NO REFERENCE")
  return [[s,song,0,'','','','','false'] for s in stages]
 for stage in stages:
  offsets=[]
  records=[]
  dist=[]
  for number, (t,pos,row,y,contrast) in enumerate(refs['normal']):
   expected=t
   valid=True
   if stage!='normal':
    restored=align(t,anchors['normal'],anchors['restored'])
    actual=min((r[0] for r in refs['restored'] if r[2]==row),key=lambda x:abs(x-restored),default=None) if restored else None
    if actual is None:
     valid=False
    elif stage=='restored':
     expected=actual
    else:
     a=align(t,anchors['normal'],anchors['minimized'])
     b=align(actual,anchors['restored'],anchors['minimized'])
     mapped=hidden_time(t,actual,anchors['normal'],anchors['minimized'],
                        anchors['restored'],native['normal'][0][0],native['restored'][0][0])
     if mapped is None:
      valid=False
     else:
      expected=mapped
      dist.append(abs(a-b) if abs(a-b)<=150 else 'phase-rechecked')
   log=logs[stage]
   epoch=log[0][1] if log else None
   shown=match(log,epoch,row,expected)
   delay=shown[0]-expected if shown else None
   offsets.append(delay if valid else 'uncertain')
   rec=[stage,song,number,row,shown[3] if shown else '',expected,shown[0] if shown else '',str(valid).lower()]
   records.append(rec)
  print(stage,offsets,'calibration',dist)
  events+=records
 return events
def main():
 global base
 cli=argparse.ArgumentParser()
 cli.add_argument('--dir',type=pathlib.Path,default=base)
 cli.add_argument('--save',action='store_true')
 opt=cli.parse_args()
 base=opt.dir
 allrows=[]
 for i in range(1,10):
  allrows+=instrument(i)
 if opt.save:
  with (base/'sync.csv').open('w',newline='') as fd:
   out=csv.writer(fd)
   out.writerow('state,songId,eventId,expectedRow,shownRow,referenceMs,presentedMs,referenceValid'.split(','))
   out.writerows(allrows)
if __name__=="__main__": main()
