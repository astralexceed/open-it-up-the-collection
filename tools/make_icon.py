# The icon of Open It UP Collection: "TC" in blocks on a green to pink gradient. Own artwork.
# Run from assets/icons: python3 ../../tools/make_icon.py
import struct, io, math
from PIL import Image, ImageDraw
SILVER_TOP, SILVER_BOTTOM = (0x2e, 0xd5, 0x73), (0xff, 0x4f, 0xa8)   # green at the top, pink at the bottom
AQUA = '#2ed573'                                                      # the launchers' "It UP" (top of the icon)
# The gradient is mixed in OKLab/OKLCH, so it stays bright instead of turning grey in the middle.
def _lin(c): c /= 255; return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
def _srgb(c): c = min(1, max(0, c)); return round(255 * (12.92 * c if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055))
def _to_ok(rgb):
    r, g, b = (_lin(x) for x in rgb)
    l = (0.4122214708*r + 0.5363325363*g + 0.0514459929*b) ** (1/3)
    m = (0.2119034982*r + 0.6806995451*g + 0.1073969566*b) ** (1/3)
    s = (0.0883024619*r + 0.2817188376*g + 0.6299787005*b) ** (1/3)
    return (0.2104542553*l + 0.7936177850*m - 0.0040720468*s, 1.9779984951*l - 2.4285922050*m + 0.4505937099*s,
            0.0259040371*l + 0.7827717662*m - 0.8086757660*s)
def _from_ok(L, a, b):
    l = (L + 0.3963377774*a + 0.2158037573*b) ** 3
    m = (L - 0.1055613458*a - 0.0638541728*b) ** 3
    s = (L - 0.0894841775*a - 1.2914855480*b) ** 3
    return (_srgb(4.0767416621*l - 3.3077115913*m + 0.2309699292*s), _srgb(-1.2684380046*l + 2.6097574011*m - 0.3413193965*s),
            _srgb(-0.0041960863*l - 0.7034186147*m + 1.7076147010*s))
def mix(t):
    # Lightness, chroma and hue (OKLCH), the hue turning from green through blue and purple to pink.
    a, b = _to_ok(SILVER_TOP), _to_ok(SILVER_BOTTOM)
    ca, cb = math.hypot(a[1], a[2]), math.hypot(b[1], b[2])
    ha, hb = math.atan2(a[2], a[1]), math.atan2(b[2], b[1])
    while hb < ha: hb += 2 * math.pi
    L, C, H = a[0] + (b[0] - a[0]) * t, ca + (cb - ca) * t, ha + (hb - ha) * t
    # Colors out of the screen's range lose chroma (not clipped per channel, which leaves bands).
    lo, hi = 0.0, 1.0
    for _ in range(30):
        k = (lo + hi) / 2
        if _in_gamut(L, C * k * math.cos(H), C * k * math.sin(H)): lo = k
        else: hi = k
    return _from_ok(L, C * lo * math.cos(H), C * lo * math.sin(H))
def _in_gamut(L, a, b):
    l = (L + 0.3963377774*a + 0.2158037573*b) ** 3
    m = (L - 0.1055613458*a - 0.0638541728*b) ** 3
    s = (L - 0.0894841775*a - 1.2914855480*b) ** 3
    rgb = (4.0767416621*l - 3.3077115913*m + 0.2309699292*s, -1.2684380046*l + 2.6097574011*m - 0.3413193965*s,
           -0.0041960863*l - 0.7034186147*m + 1.7076147010*s)
    return all(-1e-4 <= c <= 1 + 1e-4 for c in rgb)
# "T" en blanco; "C" en negro. Letras de 250 x 480 con trazo de 100.
WHITE = [(190,260,250,100),(265,260,100,480)]                                                      # T
BLACK = [(560,260,250,100),(560,260,100,480),(560,640,250,100)]                                    # C
def svg():
    r = lambda c,f: ''.join('<rect x="%d" y="%d" width="%d" height="%d" fill="%s"/>' % (x,y,w,h,f) for x,y,w,h in c)
    hexc = lambda c: '#%02x%02x%02x' % c
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 1000"><defs><linearGradient id="s" x1="0" y1="0" x2="0" y2="1">'
            + ''.join('<stop offset="%g" stop-color="%s"/>' % (i / 8, hexc(mix(i / 8))) for i in range(9)) + '</linearGradient></defs>'
            '<rect width="1000" height="1000" rx="140" fill="url(#s)"/>'
            + r(WHITE,'#fff') + r(BLACK,'#000') + '</svg>')
def render(size):
    s = 4; big = size * s; k = big / 1000
    grad = Image.new('RGBA', (big, big))
    gd = ImageDraw.Draw(grad)
    for y in range(big):
        t = y / max(1, big - 1)
        gd.line((0, y, big, y), fill=mix(t) + (255,))
    mask = Image.new('L', (big, big), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0,0,big-1,big-1), radius=int(140*k), fill=255)
    im = Image.new('RGBA', (big, big), (0,0,0,0)); im.paste(grad, (0,0), mask)
    d = ImageDraw.Draw(im)
    for c,f in ((WHITE,'#ffffff'),(BLACK,'#000000')):
        for x,y,w,h in c: d.rectangle((x*k, y*k, (x+w)*k-1, (y+h)*k-1), fill=f)
    return im.resize((size,size), Image.LANCZOS)
def png(size):
    b = io.BytesIO(); render(size).save(b, 'PNG'); return b.getvalue()
open('icon.svg','w').write(svg())
render(1024).save('icon.png')
# .ico con PNG dentro, 6 tamanos
sizes = [16,32,48,64,128,256]; data = [png(z) for z in sizes]
out = struct.pack('<HHH',0,1,len(sizes)); off = 6 + 16*len(sizes)
for z,b in zip(sizes,data):
    out += struct.pack('<BBBBHHII', z%256, z%256, 0, 0, 1, 32, len(b), off); off += len(b)
open('icon.ico','wb').write(out + b''.join(data))
# .icns con PNG dentro
ents = [(b'icp4',16),(b'icp5',32),(b'icp6',64),(b'ic07',128),(b'ic08',256),(b'ic09',512),(b'ic10',1024),
        (b'ic11',32),(b'ic12',64),(b'ic13',256),(b'ic14',512)]
body = b''.join(t + struct.pack('>I', 8+len(p)) + p for t,p in ((t,png(z)) for t,z in ents))
open('icon.icns','wb').write(b'icns' + struct.pack('>I', 8+len(body)) + body)
print(svg())
