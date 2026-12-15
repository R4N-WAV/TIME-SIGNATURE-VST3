"""Check the interactive bounds used by the editor using the 4 UI KIT layout tests."""
import sys
from pathlib import Path
sys.path.insert(0,str(Path('../4-UI-KIT/tools').resolve()))
import face_check
els=[]
def item(name,x,y,w,h,kind='section'):
    els.append(dict(name=name,kind=kind,box=[x,y,w,h]))
item('Print and top fasteners',12,48,936,28)
item('Console',44,76,872,236)
item('Glass',132,104,696,132,'display')
item('Mix',652,104,172,32,'control')
for x,n in [(84,'In'),(876,'Out')]:
    item(n+' meter',x-16,108,32,132,'display')
    item(n+' click',x-24,252,48,44,'control')
for x,n in zip([136,312,488,664],['Regenerate','Lock','Evolve','Sync']):
    item(n,x-8,252,172,44,'control')
item('Signature row',40,324,880,96)
item('Wordmark',48,336,136,76,'wordmark')
for x,n in [(216,'Input'),(540,'Output')]:
    item(n,x,344,172,56,'control')
item('Clock mode',400,344,128,56,'control')
item('Bank switches',748,324,172,96)
for y,n in [(328,'Rhythm'),(376,'Character')]:
    item(n,748,y,172,40,'control')
item('Knob row',44,428,872,152)
for i,x in enumerate([220,392,564,736]):
    item('Rotary '+str(i),x-64,436,128,144,'control')
    item('Legend '+str(i),x-64,552,128,24,'label')
item('Notes and lower fasteners',12,584,936,28)
results=face_check.check('assets/studio/face1.png',dict(inkMode='dark',elements=els))
for key,ok,reason in results:
    if key.startswith(('F8 ','F9 ')):
        print(key,ok,reason)
        assert ok
