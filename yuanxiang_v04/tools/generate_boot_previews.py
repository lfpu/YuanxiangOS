#!/usr/bin/env python3
"""Generate only v0.4 Boot concept stills; preserve all existing v0.3 graphics assets."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
import cairosvg, io, math
P=Path(__file__).resolve().parents[1]; A=P/'assets'; OUT=P/'previews';OUT.mkdir(exist_ok=True)
SANS='/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf';SERIF='/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf'
FONT=lambda n,serif=False:ImageFont.truetype(SERIF if serif else SANS,n)
bi=Image.open(io.BytesIO(cairosvg.svg2png(url=str(A/'bi-jade.svg'),output_width=700,output_height=700))).convert('RGBA')
def txt(im,xy,s,n=22,c='#EDE8DB',center=False,serif=False):
 ImageDraw.Draw(im).text(xy,s,fill=c,font=FONT(n,serif),anchor='mm' if center else None)
def background(sz=(1440,900),f=.92):
 # Pure black at f=0, subtle ink-night (same final brand background) at f=1.
 if f<=0:return Image.new('RGB',sz,'#000000')
 base=(23,30,27); c=tuple(int(x*f) for x in base); im=Image.new('RGB',sz,c);d=ImageDraw.Draw(im,'RGBA')
 W,H=sz
 for i in range(3):
  pts=[]
  for j in range(0,W+28,28):
   y=int(H*(.72+.04*i) - H*(.09-i*.025)*math.sin((j/W)*math.pi*1.5+i*.3));pts.append((j,y))
  d.line(pts,fill=(116,151,125,int(16*f)),width=2)
 return im
def draw_bi(im,cx,cy,size=220,opacity=1,rotation=0):
 if opacity<=0:return
 v=bi.resize((size,size),Image.Resampling.LANCZOS)
 if rotation:v=v.rotate(-rotation,Image.Resampling.BICUBIC,expand=False)
 if opacity<1:v.putalpha(v.getchannel('A').point(lambda n:int(n*opacity)))
 im.paste(v,(int(cx-size/2),int(cy-size/2)),v)
def frame(size=(1440,900),at=4000,status=None,ready=False):
 W,H=size
 f=min(1,max(0,(at-500)/1000));im=background(size,f)
 cx,cy=W/2,H*.39;sz=int(min(W*.33,245)*min(W/1440,H/900))
 p=min(1,max(0,(at-1000)/1800));ease=1-(1-p)**3
 if at>=1000:draw_bi(im,cx,cy+70*(1-ease)*H/900,sz,p,rotation=(max(0,at-4000)/30000*360)%360)
 slog=min(1,max(0,(at-3200)/800))
 if slog:
  s='One Origin, All Things in Motion.';base=Image.new('RGBA',im.size);d=ImageDraw.Draw(base);d.text((W/2,cy+sz/2+62*H/900),s,font=FONT(int(27*min(W/1440,H/900)),True),fill=(232,227,214,int(255*slog)),anchor='mm');im=Image.alpha_composite(im.convert('RGBA'),base).convert('RGB')
 if status:
  txt(im,(W/2,H*.88),'SYSTEM INITIALIZATION',13,'#839989',True)
  txt(im,(W/2,H*.915),status,17,'#C4CEC0',True)
 if ready:txt(im,(W/2,H*.94),'READY — DESKTOP HANDOFF WHEN AVAILABLE',12,'#8A9C8E',True)
 return im
stages=[('01  SILENCE','0–500 ms',0,None),('02  AWAKENING','500–1500 ms',1100,None),('03  JADE RISING','1000–2800 ms',1900,None),('04  STILLNESS','2800–3200 ms',3020,None),('05  SLOGAN','3200–4000 ms',3900,None),('06  ALL THINGS MOVE','after 4000 ms',5200,'Initializing system services...'),('07  REAL STATUS','event-driven',7000,'Preparing network interfaces...'),('08  HANDOFF','when system is ready',8200,'System ready.')]
for tag,t,ms,st in stages:
 filetag=tag.split('  ')[1].lower().replace(' ','-')
 (Image.open(OUT/'desktop-rice-paper.png').convert('RGB') if tag.startswith('08') else frame(at=ms,status=st)).save(OUT/f'boot-{tag[:2]}-{filetag}.png')
# final full-frame visual is the steady animation stage, including status in lower region
frame(at=4600,status='Initializing system services...').save(OUT/'boot-final.png')
# narrative storyboard: 4 x 2 panels, each readable as an actual sequence
W,H=1680,1000;im=Image.new('RGB',(W,H),'#111714');d=ImageDraw.Draw(im)
txt(im,(44,23),'JADE AWAKENING    /    BOOT MOTION STUDY 0.4',24,'#DADFD6')
txt(im,(44,62),'One whole jade bi. No assembly. Timing is illustrative — the OS never waits for the animation.',15,'#A9B9AA')
for i,(tag,t,ms,st) in enumerate(stages):
 col=i%4;row=i//4;x=26+col*414;y=102+row*441
 d.rounded_rectangle((x,y,x+397,y+423),radius=12,fill='#253029',outline='#445647',width=2)
 thumb=(Image.open(OUT/'desktop-rice-paper.png').convert('RGB').resize((370,265),Image.Resampling.LANCZOS) if tag.startswith('08') else frame((370,265),at=ms))
 im.paste(thumb,(x+14,y+57))
 txt(im,(x+16,y+18),tag,19,'#D3DBCD')
 txt(im,(x+17,y+34),t,12,'#ADBFAF')
 if i==6:sub='Status from real source; text shown is demo'
 elif i==7:sub='Ready signal: switch to Desktop if available'
 elif i==5:sub='30 s / turn · calm clockwise rotation'
 else:sub=['Pure black','Ink wash brightens','Complete bi fades and rises','Logo rests at center','English motto appears'][i] if i<5 else ''
 txt(im,(x+16,y+336),sub,13,'#B3C6B6')
 txt(im,(x+16,y+374),'Yuanxiang OS · Song visual language',12,'#85998B')
txt(im,(38,987),'STORYBOARD  ·  VISUAL TARGET ONLY  ·  HEADLESS USES EXISTING ENGLISH TTY/SERIAL',12,'#A4BBAA')
im.save(OUT/'boot-storyboard.png')
print('Generated',len(stages)+2,'Boot v0.4 preview images')
