import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from CompareNative import match
# ms, epoch, position, row, mode, playing, highlighted, drawn
good=[100,2,35000,6,4,1,1,1]
assert match([good],2,6,95)==good
assert match([good+[8]],2,6,95)==good+[8]
for col,value in [(1,1),(4,5),(5,0),(6,0),(7,0)]:
    bad=good.copy()
    bad[col]=value
    assert match([bad],2,6,95) is None
other=good.copy()
other[3]=7
assert match([other,good],2,6,95)!=good
# A hidden native window cannot establish a timing reference.
import CompareNative as reference
samples=[[i*40,40+i//25,2,60,180] for i in range(160)]
assert reference.has_reference(samples)
for i in range(60,95):
    samples[i][2:]=[-1,-1,-1]
assert not reference.has_reference(samples)
assert not reference.has_reference([])
assert not reference.has_reference([[0,0,2,60,180],[8000,8,3,60,180]])
# During a crossfade an isolated bright frame can be followed by several
# dim samples of the same or another row. Do not bridge that dim interval.
def native(t, row=1, value=180):
    return [t, 35+t//1000, row, 60, value]
before = [native(t) for t in range(0, 2500, 50)]
flicker = [native(2500,2),native(2570,1,55),native(2660,1,50)]
after = [native(t,2) for t in range(2800,3700,50)]
assert reference.bright(before+flicker+after) == [after[0]]
assert reference.bright(before+after) == [after[0]]
# An actually short steady phrase must still be counted.
third = [native(t,3) for t in range(3150,4000,50)]
assert reference.bright(before+flicker+after[:7]+[native(3120,2)]+third) == [after[0],third[0]]

# A visible player's UI timer may change phase during uninterrupted playback.
# Only correct a demonstrable timer discontinuity in one visible replay.
normal={k:k*1025 for k in range(1,25)}
mini={k:v+90000 for k,v in normal.items()}
restore={k:v+180000+(500 if k>=13 else 0) for k,v in normal.items()}
restore[12]-=400
def project(time=198020,visible=restore,hidden=mini):
    return reference.hidden_time(18000,time,normal,hidden,visible,0,180000)
assert project()==108010
assert project(198160) is None
assert project(198020, {k:v+180000+(k-1)*20 for k,v in normal.items()}) is None
assert project(hidden={k:v for k,v in mini.items() if k<10}) is None
assert project(hidden={k:v+500 if k>=15 else v for k,v in mini.items()}) is None
assert project(hidden={k:v for k,v in mini.items() if k>10}) is None
