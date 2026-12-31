from pathlib import Path
from docx import Document
from docx.shared import Cm,Pt,RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.oxml.ns import qn
base=Path(__file__).resolve().parents[1];doc=Document();sec=doc.sections[0];sec.top_margin=Cm(1.8);sec.bottom_margin=Cm(1.6);sec.left_margin=Cm(2.25);sec.right_margin=Cm(2.25)
styles=doc.styles
for name,sz,color in [('Normal',10,'303D34'),('Title',24,'395747'),('Heading 1',15,'395747'),('Heading 2',12,'577563')]:
 s=styles[name];s.font.name='DejaVu Sans';s.font.size=Pt(sz);s.font.color.rgb=RGBColor.from_string(color);s.paragraph_format.space_after=Pt(5)
styles['Normal'].paragraph_format.space_after=Pt(6)
for style in ('Heading 1','Heading 2'):
 styles[style].paragraph_format.space_before=Pt(10);styles[style].paragraph_format.space_after=Pt(3)
h=sec.header.paragraphs[0];h.text='YUANXIANG OS   /   SONG VISUAL SYSTEM 0.4';h.style='Caption'
f=sec.footer.paragraphs[0];f.text='Design concept · 2026-12-30 · Server First / GUI Optional';f.alignment=WD_ALIGN_PARAGRAPH.CENTER

def para(t):doc.add_paragraph(t)
def heading(t,level=1):doc.add_heading(t,level)
def img(n,w=14.8):
 p=doc.add_paragraph();p.alignment=WD_ALIGN_PARAGRAPH.CENTER;p.add_run().add_picture(str(base/'previews'/n),width=Cm(w))
def table(rows, widths=None):
 t=doc.add_table(rows=1,cols=len(rows[0]));t.style='Light Shading Accent 1';t.alignment=WD_TABLE_ALIGNMENT.CENTER
 for j,x in enumerate(rows[0]):t.rows[0].cells[j].text=x
 for row in rows[1:]:
  cells=t.add_row().cells
  for j,x in enumerate(row):cells[j].text=x
 return t

doc.add_heading('Yuanxiang OS',0)
para('v0.4  /  Jade Awakening & Song-inspired user experience')
para('One Origin, All Things in Motion.')
para('ENGLISH-ONLY UI    •    JADE BI MARK    •    RICE PAPER / INK NIGHT    •    OPTIONAL DESKTOP')
img('boot-final.png',13.5)
para('Scope: new brand presentation and desktop/boot visuals only. The underlying GraphOS operating system has NOT been modified.')
heading('01  What changes')
para('The v0.2 Chinese “Yuan” glyph is replaced by a jade bi emblem, modelled on the ancient Chinese annular jade shape. All current on-screen language is English only (`en-US`); the Chinese foundational philosophy is kept in design documentation, translated for runtime UI as “One Origin, All Things in Motion.”. Rice Paper and Ink Night remain, but the wallpaper becomes a restrained Song-style landscape in motion.')
heading('02  Jade Bi — one form, one opening')
para('The emblem is a single jade disc with one central opening and a few asymmetric carved incisions. Its silhouette expresses a coherent foundation with open space for services. It is not a multi-ring target, spinner, or Chinese character. The primary symbol has no adjacent lettering; the rounded-square application tile is a separate asset.')
p=doc.add_paragraph();p.alignment=WD_ALIGN_PARAGRAPH.CENTER
for name in ['bi-jade.png','bi-ivory.png','bi-ink.png']:p.add_run().add_picture(str(base/'previews'/name),width=Cm(4.25))
heading('03  Boot animation — Jade Awakening')
para('From full black, the screen gently brightens to Ink Night. One already-complete jade bi rises 70px and fades in; its shape and carvings never change. After a quiet stillness, the English motto appears below the mark. Only thereafter does the complete bi rotate clockwise once per 30 seconds. A bottom-aligned English status region receives actual boot and service events: it must never invent progress or delay startup. Error diagnostics always override decorative animation.')
img('boot-storyboard.png',16)
para('Visual reference: 0–500ms black; 500–1500ms Ink Night awakening; 1000–2800ms complete bi rises/fades; 2800–3200ms stillness; 3200–4000ms English slogan fades in; from 4000ms constant 30s/turn rotation and real status updates. Readiness may occur at any time, and interrupts art for immediate Desktop handoff. Headless uses existing English TTY/serial status with no GUI.')
heading('04  Song-style animated wallpaper')
para('Distant ink-wash mountains drift imperceptibly, river/mist layers shift slowly in the opposite direction, and a single bamboo cluster remains mostly still. No particles, nebulae, glossy gradients or target rings. One independent wallpaper prototype demonstrates the motion; the Desktop theme can disable it completely. Motion must pause in reduced-motion, locked, high-load, remote and low-power cases.')
img('wallpaper-ink-night.png',13.8)
heading('05  Desktop: Ink Night')
para('44px top bar, 76px left Dock, celadon highlights, quiet panels, English labels, readable service management cards. Counts and process names are mock values: production implementations must use existing authorized service APIs.')
img('desktop-ink-night.png',14.5)
heading('06  Desktop: Rice Paper')
para('Pale paper surfaces and dark ink lettering preserve the same structure and controls. UI strings are English only. The theme is presentation state, not a new system locale or a change to service semantics.')
img('desktop-rice-paper.png',12.0)
heading('07  Headless & invariant architecture')
para('Headless output remains English and ASCII-safe. No GUI, wallpaper, new listener or graphics dependency is required to boot, serve Web workloads or recover from failure. Internal stable identifiers, CLI flags, JSON keys, application packages and persisted data are not translated or renamed.')
img('headless-english.png',10.5)
table([('Layer','Protection'),('L0 Hardware','Keep devices, HAL and drivers unchanged'),('L1 Kernel','Keep scheduler, memory, syscall ABI and boot contracts unchanged'),('L2 Services','Keep Service Manager, network/HTTP/TLS, storage and logs unchanged'),('L3 Ring3','Keep process isolation, runtime and loaders unchanged'),('L4 Apps','Keep .gapp packaging/loading and application compatibility unchanged'),('L5 Optional UI','Only branding, English presentation, wallpaper, Boot splash and Desktop theme')])
heading('08  Implementation & acceptance')
para('AntCode stages: A audit source read-only → B English-only visible strings → C existing jade-bi static boot → D optional Jade Awakening full-disc animation with event-driven status → E existing Song wallpaper/two themes → F Desktop & Headless regression. Verify status/ready/error source in the real repository, never substitute a mock native API. Preserve L0–L4, ABI, Service Manager and .gapp completely.')
para('Acceptance requires: verified black first frame; single intact jade throughout rise, stillness, slogan and 30s rotation; actual event source for bottom status and immediate early-ready Desktop; fatal diagnostic priority; reduced-motion/static and Headless without GUI. Existing theme focus/contrast, wallpaper pause, Ring3 HTTP/TLS, Service Manager, network, kernel, .gapp and CLI behavior require real repo testing. Record exact Pass/Fail/Not Run; this package makes no native execution or performance claims.')
heading('09  Deliverable map')
para('Full design spec: docs/YUANXIANG_OS_DESIGN_v0.4.md; AntCode tasks: docs/ANTCODE_TASKS_v0.4.md; event adapter contract: docs/BOOT_STATUS_EVENT_CONTRACT_v0.4.md; brand SVG and tokens: assets/; Boot, Desktop, Wallpaper demos: prototype/; storyboard and stage previews: previews/. Source v0.3 remains archived separately. HTML prototypes are not native OS components.')
heading('10  Version isolation & implementation state')
para('v0.4 is a separate complete design package based on v0.3. Logo SVGs, Rice Paper / Ink Night palette, wallpaper, Desktop, Dock, English Headless and L0–L4 architecture constraints remain unchanged. Only Boot animation references, preview images, design parameters, documentation and AntCode instructions are revised. Real native boot integration and performance/architecture tests are NOT RUN.')
doc.save(base/'Yuanxiang_OS_Song_Design_v0.4.docx')
print('Wrote Word design guide v0.4')
