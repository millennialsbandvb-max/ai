# The LOOPS tab for two loops with round track displays (ours, Dec 2026, the user's ask: "only 2 ... the round
# RC-600-looking looper"; our own drawing, no Roland name or art). Pasted by port.py into upstream's
# tools/make_skin.py in place of its four-column LOOPS tab, so it uses that file's helpers (panel, btn, image, label,
# entry, ui, O, text, font, condition, definitions, card colours). Each track: a ring (L1 Ring / L2 Ring: 6 colour
# groups x 12 segments, one filmstrip per track with its number) that is also the Rec/Play button, Stop, Overdub,
# Undo, Clear, the level fader, Sync / Warp, quantize and length.
RING_D=230;RING_SEG=12
RING_COL=[('#3a434e','#3a434e','EMPTY',MUTED),('#6b2a2e','#6b2a2e','ARMED',RED),('#ff4b55','#3a2326','REC',RED),
          ('#5ee07a','#21352a','PLAY',GREEN),('#9aa6b2','#9aa6b2','STOP',WHITE),('#ffbf3a','#3b3020','DUB',AMBER)]
def ring_strip(n):
 W=RING_D;im=Image.new('RGB',(W,W*72),CARD);dr=ImageDraw.Draw(im)
 for g,(lit,dark,word,ink) in enumerate(RING_COL):
  for seg in range(RING_SEG):
   y=(g*RING_SEG+seg)*W;cx=W/2;cy=y+W/2;R=W/2-6
   for k in range(RING_SEG):   # segments clockwise from the top; lit up to the play position
    on=(g in (1,4)) or (g in (2,3,5) and k<=seg)
    a0=-90+k*30+3;a1=a0+24
    dr.arc((cx-R,cy-R,cx+R,cy+R),a0,a1,fill=lit if on else ('#262d36' if g==0 else dark),width=22)
   dr.ellipse((cx-R+34,cy-R+34,cx+R-34,cy+R-34),fill='#0d1116',outline=BORDER,width=2)
   dr.text((cx,cy-14),str(n+1),font=font(64),fill=WHITE,anchor='mm')
   dr.text((cx,cy+38),word,font=font(22),fill=ink,anchor='mm')
 file=f'ring{n}.png';im.save(S/file);return file
blank=Image.new('RGBA',(RING_D,RING_D),(0,0,0,0));blank.save(S/'ring_touch.png')
for on in (False,True):   # a round stop button on the card's colour
 im=Image.new('RGB',(180,180),CARD);q=ImageDraw.Draw(im)
 q.ellipse((10,10,170,170),fill='#232a33',outline=WHITE if on else BORDER,width=4)
 q.rectangle((66,66,114,114),fill=RED if on else WHITE)
 im=im.resize((90,90),Image.Resampling.LANCZOS);file='mtstop_'+('on' if on else 'off')+'.png';im.save(S/file);assets[file]=im
main,d=panel('2 LOOPS')
children=[image('main.png','0 0 1280 628')]
text(d,(470,27),'BPM',15,MUTED);children.append(label('tempo',9,'390 11 85 37',25))
children.append(label('disk state',64,'840 14 160 31',19))
children.append(btn('save','COLLECT SESSION','1015 11 245 43',7))
for n in range(2):
 x=20+n*630
 d.rounded_rectangle((x,76,x+609,540),radius=16,fill=CARD,outline=BORDER,width=1)
 selection=btn('select'+str(n),'TRACK '+str(n+1),'0 0 200 40',None,n,4)
 actions=[ui.action('Mouse Down','Q-Link','Bank','')]
 definitions.append(('loop selector '+str(n),ui.component_definition(actions,[selection],'00000000')))
 selector=entry('loop selector '+str(n),'loop selector '+str(n),O(('version',1),('handleName','Data')),f'{x+20} 90 200 40',51)
 for key,value in selector:
  if key=='handle remapping':
   for k,v in value:
    if k=='map':v.append(O(('key','Bank'),('value',f'Parameter {90+n}')))
 children.append(selector)
 children.append(label('length '+str(n),idx(n,7),f'{x+240} 95 150 30',20))
 children.append(image(ring_strip(n),f'{x+20} 142 {RING_D} {RING_D}',123+n,72))
 children.append(entry('rec'+str(n),'Button',ui.button_data('ring_touch.png','ring_touch.png',1,2),f'{x+20} 142 {RING_D} {RING_D}',idx(n,0)))
 children.append(entry('stop'+str(n),'Button',ui.button_data('mtstop_on.png','mtstop_off.png',1,2),f'{x+275} 142 90 90',idx(n,2)))
 children.append(btn('dub'+str(n),'OVERDUB',f'{x+375} 162 135 50',idx(n,1)))
 children.append(btn('undo'+str(n),'UNDO',f'{x+275} 250 115 46',idx(n,3)))
 children.append(btn('clear'+str(n),'CLEAR',f'{x+398} 250 112 46',idx(n,4),danger=True))
 children.append(btn('mtsync'+str(n),'SYNC',f'{x+275} 312 115 44',102+n,total=1))
 children.append(btn('mtwarp'+str(n),'WARP',f'{x+398} 312 112 44',106+n,total=1))
 children.append(entry('level '+str(n),'looper fader',O(('version',1),('handleName','Data')),f'{x+530} 142 60 150',90+n,focus='Yes'))
 gain=label('gain '+str(n),idx(n,6),f'{x+515} 300 85 25',20)
 children.append(gain)
 text(d,(x+20,402),'GRID',16,MUTED)
 for q,title in enumerate(('OFF','BEAT','BAR')):children.append(btn(f'mtquant{n}_{q}',title,f'{x+75+q*85} 390 78 40',110+n,q,3))
 text(d,(x+20,462),'LENGTH',16,MUTED)
 for c,title in enumerate(('FREE','1','2','4','8','16','32')):children.append(btn(f'mtlen{n}_{c}',title,f'{x+90+c*72} 450 66 40',idx(n,7),c,7))
 text(d,(x+20,510),'Tap the ring: record / overdub / play.  Bars per take.',16,MUTED)
children.append(btn('allplay','ALL PLAY','20 555 220 50',4,accent=True))
children.append(btn('allstop','ALL STOP','250 555 220 50',5))
children.append(btn('mpcbuttons','MPC BUTTONS',f'480 555 240 50',123-1,total=1))
text(d,(740,580),'MPC BUTTONS: REC / OVERDUB / PLAY / STOP drive the selected loop.',15,MUTED)
main.save(S/'main.png');mainchildren=children
