# Renders a canvas dump (dump.h) to a 960x544 PNG, close to what vita2d draws: 1 px lines, filled rects and discs,
# and text at about 17 px per 1.0 of vita2d_pgf scale (DejaVu/Open Sans stands in for the Vita system font).
import sys, cairocffi as cairo
def col(u): u=int(u); return ((u)&255)/255,((u>>8)&255)/255,((u>>16)&255)/255,((u>>24)&255)/255
def render(src, dst, scale=1):
    s=cairo.ImageSurface(cairo.FORMAT_ARGB32,960*scale,544*scale); c=cairo.Context(s); c.scale(scale,scale)
    c.select_font_face("Open Sans"); 
    for ln in open(src, encoding='utf-8', errors='replace'):
        if ln.startswith('P '):
            _,k,x0,y0,x1,y1,u=ln.split(); k=int(k); x0,y0,x1,y1=map(float,(x0,y0,x1,y1)); c.set_source_rgba(*col(u))
            if k==0: c.set_line_width(1); c.move_to(x0+.5,y0+.5); c.line_to(x1+.5,y1+.5); c.stroke()
            elif k==1: c.rectangle(x0,y0,x1-x0,y1-y0); c.fill()
            elif k==2: c.arc(x0,y0,x1,0,6.2832); c.fill()
            else: c.set_line_width(max(1,y1)); c.arc(x0,y0,x1,0,6.2832); c.stroke()
        elif ln.startswith('T '):
            parts=ln.rstrip('\n').split(' ',6); _,x,y,sz,u,al=parts[:6]; t=parts[6] if len(parts)>6 else ''
            x,y,sz=float(x),float(y),float(sz); c.set_font_size(17*sz); c.set_source_rgba(*col(u))
            w=c.text_extents(t)[4]; al=int(al); c.move_to(x-(w/2 if al==1 else (w if al==2 else 0)),y); c.show_text(t)
    s.write_to_png(dst)
if __name__=='__main__': render(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv)>3 else 1)
