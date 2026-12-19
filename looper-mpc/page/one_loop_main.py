# The LOOPS tab for ONE looper, always synced (ours, Dec 2026, the user: "make it one single looper ... always synced to
# the loop length"; the ring = "1/4 notes of the loop ... sub divide based on loop length"). Pasted by port.py into
# upstream's tools/make_skin.py in place of its four-column LOOPS tab (it uses that file's helpers). The ring is a base
# picture plus 128 fixed pieces (2.8125 degrees each; RC-600 style: the circle is the whole loop, one segment per
# quarter note, each bar its own colour), each an RGBA filmstrip of 26 frames: 0/1 dark, then
# 2 + (bar colour*3 + level)*2 + end (level 0 dim = not played yet, 1 lit = played, 2 flash = the current beat's first
# half; end 1 = the piece ends its beat: a gap). The plugin groups 128/beats pieces per beat (1 bar: 32 .. 32 bars: 1),
# so the count follows the length with no show/hide rule. Centre: our Looper state and Position (bar.beat) readouts.
# The ring is also the Rec/Play button.
RING=380;LAYOUT_P=123;STATE_P=124;POS_P=125;SEG_P=126
DARK='#262d36';BAR_COL=['#ff5a5f','#3fa9ff','#5ee07a','#ffbf3a']   # bars 1, 2, 3, 4 (then again)
def _mix(a,b,t):
 a=[int(a[i:i+2],16) for i in (1,3,5)];b=[int(b[i:i+2],16) for i in (1,3,5)]
 return '#'+''.join(f'{round(x+(y-x)*t):02x}' for x,y in zip(a,b))
SEG_COL=[DARK]+[c for b in BAR_COL for c in (_mix('#161b22',b,0.32),b,_mix(b,'#ffffff',0.6))]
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
NP=128
def seg_strip(k):   # piece k: its 26 frames, cropped to the piece
 R=RING/2-8;W=26;cx=cy=RING/2;step=360/NP;gap=1.6
 a0=-90+k*step
 frames=[]
 for col in SEG_COL:
  for end in (0,1):
   f=Image.new('RGBA',(RING,RING),(0,0,0,0))
   ImageDraw.Draw(f).arc((cx-R,cy-R,cx+R,cy+R),a0,a0+step+(0 if end else 0.6)-(gap if end else 0),fill=col,width=W);frames.append(f)
 box=None
 for f in frames:
  bb=f.getchannel('A').getbbox()
  if bb:box=bb if not box else (min(box[0],bb[0]),min(box[1],bb[1]),max(box[2],bb[2]),max(box[3],bb[3]))
 x0,y0,x1,y1=box;w,h=x1-x0,y1-y0
 im=Image.new('RGBA',(w,h*len(frames)),(0,0,0,0))
 for i,f in enumerate(frames):im.paste(f.crop((x0,y0,x1,y1)),(0,i*h))
 file=f'seg_{k}.png';im.save(S/file);return file,(x0,y0,w,h)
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
for k in range(NP):
 f,(bx,by,bw,bh)=seg_box[k]=seg_strip(k)
 data=O(('version',2),('imageType','FilmStrip'),('colour','00000000'),('image',f),('numFrames',26),('handleName','Data'),('animated',False))
 children.append(entry(f'seg {k}','Image',data,f'{RX+bx} {RY+by} {bw} {bh}',SEG_P+k))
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
children.append(btn('olwarp','WARP',f'{X} 420 140 52',106,total=1))
children.append(btn('mpcbuttons','MPC BUTTONS',f'{X+155} 420 215 52',122,total=1))
text(d,(X+385,402),'COUNT IN',15,MUTED)   # (ours: wait out the count-in bar; MPC = the MPC's own Count-In setting)
for c,title in enumerate(('MPC','ON','OFF')):children.append(btn(f'cnt_{c}',title,f'{X+385+c*95} 420 88 52',254,c,3))
text(d,(X,492),'Always synced: tempo, bar start, takes and overdubs exactly the loop length.',16,MUTED)
text(d,(X,516),'MPC REC / OVERDUB records into it; when the MPC stops recording it bounces to a WAV.',16,MUTED)
children.append(entry('level 0','looper fader',O(('version',1),('handleName','Data')),'1170 222 60 150',90,focus='Yes'))
children.append(label('gain 0',idx(0,6),'1155 380 85 25',20))
text(d,(20,568),'Runs with the MPC\'s transport: MPC PLAY starts it, STOP pauses it.  Footswitch: Play, Record, Stop, Undo, Redo, Clear.',16,MUTED)
text(d,(20,596),'Bounced WAVs: Internal storage > other-things > mpc-looper > Content > Exports (load one onto your audio track).',16,MUTED)
main.save(S/'main.png');mainchildren=children
