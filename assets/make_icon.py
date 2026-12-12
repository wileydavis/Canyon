# EchoT8pe's icon: a dark module face; on it a strike and its echoes, each quieter, in the desk's tape colours.
import cairocffi as cairo, math, sys
S = 1024
surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, S, S)
c = cairo.Context(surf)

def rrect(x, y, w, h, r):
    c.new_sub_path()
    c.arc(x + w - r, y + r, r, -math.pi / 2, 0); c.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
    c.arc(x + r, y + h - r, r, math.pi / 2, math.pi); c.arc(x + r, y + r, r, math.pi, 1.5 * math.pi)
    c.close_path()

# the body (Apple's grid: 824 of 1024, corner 185), a soft shadow under it
m, w, r = 100, 824, 185
for i in range(18):
    rrect(m - i * 0.5, m + 10 + i * 0.9, w + i, w + i * 0.6, r + i * 0.5); c.set_source_rgba(0, 0, 0, 0.022); c.fill()
rrect(m, m, w, w, r)
g = cairo.LinearGradient(0, m, 0, m + w); g.add_color_stop_rgb(0, 0.205, 0.21, 0.205); g.add_color_stop_rgb(1, 0.085, 0.088, 0.085)
c.set_source(g); c.fill()
# a faceplate set into it
p = 64
rrect(m + p, m + p, w - 2 * p, w - 2 * p, r - p * 0.75)
g = cairo.LinearGradient(0, m + p, 0, m + w - p); g.add_color_stop_rgb(0, 0.15, 0.155, 0.15); g.add_color_stop_rgb(1, 0.105, 0.108, 0.105)
c.set_source(g); c.fill_preserve(); c.set_line_width(3); c.set_source_rgba(1, 1, 1, 0.07); c.stroke()

# the strike and its echoes: tall slices, each quieter, along a line of tape
base = 640
cols = [(1.0, 0.165, 0.11), (1.0, 0.55, 0.07), (0.23, 0.88, 0.31), (0.18, 0.45, 1.0), (0.18, 0.45, 1.0)]
xs = [300, 425, 540, 642, 728]
for k, (x, col) in enumerate(zip(xs, cols)):
    h = 372 * (0.70 ** k)
    wbar = 80 - k * 10
    a = 1.0 - k * 0.14
    # its glow
    for j in range(10, 0, -1):
        rrect(x - wbar / 2 - j * 3, base - h - j * 3, wbar + j * 6, h + j * 6, wbar / 2 + j * 3)
        c.set_source_rgba(col[0], col[1], col[2], 0.012 * a); c.fill()
    rrect(x - wbar / 2, base - h, wbar, h, wbar / 2)
    g = cairo.LinearGradient(0, base - h, 0, base)
    g.add_color_stop_rgba(0, min(1, col[0] * 1.15 + 0.1), min(1, col[1] * 1.15 + 0.1), min(1, col[2] * 1.15 + 0.1), a)
    g.add_color_stop_rgba(1, col[0] * 0.75, col[1] * 0.75, col[2] * 0.75, a)
    c.set_source(g); c.fill()
# the tape it lies on, and the head
c.set_source_rgba(0.91, 0.9, 0.885, 0.85); c.rectangle(232, base + 30, 560, 8); c.fill()
c.set_source_rgba(0.91, 0.9, 0.885, 0.95); rrect(294, base + 12, 14, 44, 7); c.fill()
surf.write_to_png(sys.argv[1])
