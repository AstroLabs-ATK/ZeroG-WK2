# Draws a 128x128 icon0.png for each app into vita/<app>/sce_sys/icon0.png (simple glyphs on the haze palette). Run: python3 tools/make_icons.py
import math, os
try:
    import cairo
except ImportError:
    import cairocffi as cairo
APPS = {  # folder: (glyph, accent rgb)
 'system': ('flux', (0.66,0.33,0.97)), 'fx': ('wave', (0.31,0.85,0.94)), 'hud': ('bars', (0.37,0.95,0.76)), 'summer': ('sun', (0.95,0.91,0.42)),
 'kitbuilder': ('pads', (0.37,0.95,0.76)), 'player': ('play', (0.54,0.71,1.0)), 'texgen': ('grain', (0.66,0.33,0.97)), 'prism': ('prism', (0.31,0.85,0.94)),
 'space': ('orbit', (0.54,0.71,1.0)), 'lab': ('flask', (0.37,0.95,0.76)), 'ccremote': ('knobs', (0.95,0.91,0.42)), 'suite': ('gauge', (0.54,0.71,1.0)),
 'combos_probe': ('dots', (0.54,0.71,1.0)), 'calib': ('cross', (0.31,0.85,0.94)),
}
def icon(path, glyph, c):
    s = cairo.ImageSurface(cairo.FORMAT_ARGB32, 128, 128); x = cairo.Context(s)
    g = cairo.LinearGradient(0,0,0,128); g.add_color_stop_rgb(0,0.16,0.06,0.32); g.add_color_stop_rgb(1,0.04,0.02,0.10); x.set_source(g); x.paint()
    x.set_source_rgba(*c, 0.9); x.set_line_width(7); x.set_line_cap(cairo.LINE_CAP_ROUND); x.set_line_join(cairo.LINE_JOIN_ROUND)
    if glyph == 'flux':   # flux capacitor: a Y of three conduits into a glowing core
        x.move_to(24,28); x.line_to(64,70); x.line_to(104,28); x.move_to(64,70); x.line_to(64,112); x.stroke()
        for p in ((24,28),(104,28),(64,112)): x.arc(*p,9,0,6.3); x.fill()
        x.set_source_rgba(1,1,1,.95); x.arc(64,70,13,0,6.3); x.fill(); x.set_source_rgba(*c,.35); x.arc(64,70,24,0,6.3); x.fill()
    elif glyph == 'wave': x.move_to(14,64); [x.line_to(14+i*2, 64-34*math.sin(i/6.0)*math.exp(-i/80.0)) for i in range(1,56)]; x.stroke()
    elif glyph == 'bars':
        for i,h in enumerate((40,70,55,90)): x.rectangle(22+i*22,108-h,14,h); x.fill()
    elif glyph == 'sun':
        x.arc(64,64,20,0,6.3); x.fill()
        for k in range(8): a=k*math.pi/4; x.move_to(64+32*math.cos(a),64+32*math.sin(a)); x.line_to(64+48*math.cos(a),64+48*math.sin(a)); x.stroke()
    elif glyph == 'pads':
        for i in range(3):
            for j in range(3): x.rectangle(20+i*34,20+j*34,28,28); x.fill()
    elif glyph == 'play': x.move_to(42,26); x.line_to(100,64); x.line_to(42,102); x.close_path(); x.fill()
    elif glyph == 'grain':
        import random; r=random.Random(3)
        for _ in range(60): x.arc(r.uniform(16,112),r.uniform(16,112),r.uniform(2,6),0,6.3); x.fill()
    elif glyph == 'prism':
        x.move_to(64,20); x.line_to(106,100); x.line_to(22,100); x.close_path(); x.stroke()
        for i,col in enumerate(((1,.4,.4),(1,.9,.4),(.4,1,.7),(.5,.7,1))): x.set_source_rgba(*col,.9); x.move_to(80,60+i*9); x.line_to(120,52+i*14); x.stroke()
    elif glyph == 'orbit':
        x.save(); x.translate(64,64); x.rotate(-0.5); x.scale(1,.42); x.arc(0,0,50,0,6.3); x.restore(); x.stroke(); x.arc(64,64,14,0,6.3); x.fill()
    elif glyph == 'flask':
        x.move_to(52,20); x.line_to(52,54); x.line_to(24,104); x.line_to(104,104); x.line_to(76,54); x.line_to(76,20); x.stroke(); x.move_to(46,20); x.line_to(82,20); x.stroke()
    elif glyph == 'knobs':
        for cx,cy in ((38,40),(90,40),(38,92),(90,92)): x.arc(cx,cy,17,0,6.3); x.stroke(); x.move_to(cx,cy); x.line_to(cx+9,cy-9); x.stroke()
    elif glyph == 'gauge':
        x.arc(64,80,46,math.pi,2*math.pi); x.stroke(); x.move_to(64,80); x.line_to(92,50); x.stroke()
    elif glyph == 'dots':
        for i in range(3):
            for j in range(3): x.arc(30+i*34,30+j*34,8,0,6.3); x.fill()
    else: x.move_to(64,20); x.line_to(64,108); x.move_to(20,64); x.line_to(108,64); x.stroke(); x.arc(64,64,26,0,6.3); x.stroke()
    os.makedirs(os.path.dirname(path), exist_ok=True); s.write_to_png(path)
for a,(g,c) in APPS.items(): icon(f'vita/{a}/sce_sys/icon0.png', g, c)
print(len(APPS), 'icons')
