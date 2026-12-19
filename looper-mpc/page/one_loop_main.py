# The LOOPS tab for ONE looper, always synced (ours, Dec 2026, the user: "make it one single looper ... always synced to
# the loop length"; the ring = "1/4 notes of the loop ... sub divide based on loop length"). Pasted by port.py into
# upstream's tools/make_skin.py in place of its four-column LOOPS tab (it uses that file's helpers). The ring is a base
# picture plus one overlay picture per segment (RGBA, 6 frames: dark / armed / rec / play / stop / dub, our params
# Seg 1..32); four sets (4, 8, 16, 32 segments), the one shown chosen by our Ring Layout param. Centre: our Looper
# state and Position (bar.beat) readouts. The ring is also the Rec/Play button.
RING=380;LAYOUT_P=123;STATE_P=124;POS_P=125;SEG_P=126
SEG_COL=['#262d36','#7a2c31','#ff4b55','#5ee07a','#9aa6b2','#ffbf3a']
def clabel(name,p,bounds,size,color='ffeef2f6'):
 lab=label(name,p,bounds,size,color)
 for key,value in lab:
  if key=='componentData':
   for k,v in value:
    if k=='data':
     for a,b in v:
      if a=='textStyle':
       for j,(c,e) in enumerate(b):
        if c=='justification':b[j]=(c,'centred')
 return lab
def seg_strip(segs,k):   # cropped to the segment (full-ring layers came to ~208 MB decoded: crashes)
 R=RING/2-8;W=24;cx=cy=RING/2
 step=360/segs;gap=max(1.5,step*0.14)
 a0=-90+k*step+gap/2;a1=-90+(k+1)*step-gap/2
 frames=[]
 for col in SEG_COL:
  f=Image.new('RGBA',(RING,RING),(0,0,0,0));ImageDraw.Draw(f).arc((cx-R,cy-R,cx+R,cy+R),a0,a1,fill=col,width=W);frames.append(f)
 x0,y0,x1,y1=frames[0].getchannel('A').getbbox();w,h=x1-x0,y1-y0
 im=Image.new('RGBA',(w,h*6),(0,0,0,0))
 for i,f in enumerate(frames):im.paste(f.crop((x0,y0,x1,y1)),(0,i*h))
 file=f'seg{segs}_{k}.png';im.save(S/file);return file,(x0,y0,w,h)
blank=Image.new('RGBA',(RING,RING),(0,0,0,0));blank.save(S/'ring_touch.png')
for on in (False,True):   # a round stop button on the card's colour
 im=Image.new('RGB',(180,180),CARD);q=ImageDraw.Draw(im)
 q.ellipse((10,10,170,170),fill='#232a33',outline=WHITE if on else BORDER,width=4)
 q.rectangle((66,66,114,114),fill=RED if on else WHITE)
 im=im.resize((90,90),Image.Resampling.LANCZOS);file='mtstop_'+('on' if on else 'off')+'.png';im.save(S/file);assets[file]=im
main,d=panel('LOOPER')
children=[image('main.png','0 0 1280 628')]
text(d,(470,27),'BPM',15,MUTED);children.append(label('tempo',9,'390 11 85 37',25))
children.append(label('disk state',64,'840 14 160 31',19))
children.append(btn('save','COLLECT SESSION','1015 11 245 43',7))
d.rounded_rectangle((20,76,1259,540),radius=16,fill=CARD,outline=BORDER,width=1)
RX,RY=50,96
d.ellipse((RX+60,RY+60,RX+RING-60,RY+RING-60),fill='#0d1116',outline=BORDER,width=2)   # the centre disc
seg_box={}
for li,segs in enumerate((4,8,16,32)):
 for k in range(segs):
  f,(bx,by,bw,bh)=seg_box[(segs,k)]=seg_strip(segs,k)
  data=O(('version',2),('imageType','FilmStrip'),('colour','00000000'),('image',f),('numFrames',6),('handleName','Data'),('animated',False))
  children.append(entry(f'seg {segs} {k}','Image',data,f'{RX+bx} {RY+by} {bw} {bh}',SEG_P+k,conds=[f'IndexedEnabling/{li}/4/Parameter {LAYOUT_P}']))
children.append(clabel('looper state',STATE_P,f'{RX+90} {RY+130} {RING-180} 60',44))
children.append(clabel('looper position',POS_P,f'{RX+80} {RY+200} {RING-160} 40',24,'ffa1aebb'))
children.append(entry('rec0','Button',ui.button_data('ring_touch.png','ring_touch.png',1,2),f'{RX} {RY} {RING} {RING}',idx(0,0)))
text(d,(RX+RING/2,505),'Tap the ring: record / overdub / play',17,MUTED,'mm')
X=480
text(d,(X,112),'LOOP LENGTH (BARS)',17,MUTED)
for c,title in enumerate(('1','2','4','8','16','32')):children.append(btn(f'oln_{c}',title,f'{X+c*110} 132 100 56',idx(0,7),c+1,7))
children.append(btn('oldub','OVERDUB',f'{X} 222 300 80',idx(0,1)))
children.append(entry('stop0','Button',ui.button_data('mtstop_on.png','mtstop_off.png',1,2),f'{X+320} 217 90 90',idx(0,2)))
children.append(btn('olundo','UNDO / REDO',f'{X} 330 250 60',idx(0,3)))
children.append(btn('olclear','CLEAR',f'{X+270} 330 200 60',idx(0,4),danger=True))
children.append(btn('olwarp','WARP',f'{X} 420 200 52',106,total=1))
children.append(btn('mpcbuttons','MPC BUTTONS',f'{X+220} 420 250 52',122,total=1))
text(d,(X,492),'Always synced: tempo, bar start, takes and overdubs exactly the loop length.',16,MUTED)
text(d,(X,516),'MPC REC / OVERDUB records into it; when the MPC stops recording it bounces to a WAV.',16,MUTED)
children.append(entry('level 0','looper fader',O(('version',1),('handleName','Data')),'1170 222 60 150',90,focus='Yes'))
children.append(label('gain 0',idx(0,6),'1155 380 85 25',20))
text(d,(20,568),'Runs with the MPC\'s transport: MPC PLAY starts it, STOP pauses it.  Footswitch: Play, Record, Stop, Undo, Redo, Clear.',16,MUTED)
text(d,(20,596),'Bounced WAVs: Internal storage > other-things > mpc-looper > Content > Exports (load one onto your audio track).',16,MUTED)
main.save(S/'main.png');mainchildren=children
