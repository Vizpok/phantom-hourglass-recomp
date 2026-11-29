"""icono.py: el icono del programa a partir de reloj.glsl (48 px en adelante) y de un dibujo simplificado a pixel
(16, 24 y 32 px: menos detalle, contornos sobre la rejilla). Escribe icono_N.png, icono.ico y lamina_icono.png.
uso: py icono.py            (todo)
     py icono.py prueba     (solo la lamina con las dos variantes: loseta y silueta)"""
import os, sys, struct, io
import numpy as np
from PIL import Image, ImageFilter, ImageDraw
import render as R
D = os.path.dirname(os.path.abspath(__file__))
TAM = (16, 24, 32, 48, 64, 128, 256, 512)
ICO = (16, 24, 32, 48, 64, 128, 256)
CHICOS = (16, 24, 32)
NIVEL = 0.75
GIRO = -6.0   # grados (cabeza a la izquierda, como en el titulo)

def hexa(h): return np.array([int(h[i:i + 2], 16) for i in (1, 3, 5)], float) / 255
NOCHE, NOCHE2 = hexa('#0A1224'), hexa('#14274E')
ORO1, ORO2 = hexa('#E6C77C'), hexa('#96783C')

def sobre(dst, col, a):
    """pinta col (3,) o (h,w,3) con cobertura a (h,w) sobre dst RGBA sin premultiplicar."""
    a = np.clip(a, 0, 1)[..., None]
    col = np.broadcast_to(np.asarray(col, float), dst[..., :3].shape)
    o = a + dst[..., 3:] * (1 - a)
    dst[..., :3] = (col * a + dst[..., :3] * dst[..., 3:] * (1 - a)) / np.maximum(o, 1e-6)
    dst[..., 3:] = o

def baja(a, s):
    """de s x s muestras por pixel a 1 (premultiplicando para no manchar los bordes)."""
    h, w = a.shape[0] // s, a.shape[1] // s
    pm = a.copy(); pm[..., :3] *= pm[..., 3:]
    pm = pm.reshape(h, s, w, s, 4).mean((1, 3))
    pm[..., :3] /= np.maximum(pm[..., 3:], 1e-6)
    return pm

def a_img(a): return Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype('u1'), 'RGBA')

def loseta(n, s, fina=True):
    """la loseta redondeada azul noche con filo dorado; con fina, mar y estrellas muy sutiles. n px, s muestras."""
    N = n * s
    y, x = (np.mgrid[0:N, 0:N] + 0.5) / s   # en pixeles
    r = n * 0.215
    q = np.abs(np.stack([x, y], -1) - n / 2) - (n / 2 - r)
    d = np.hypot(np.maximum(q[..., 0], 0), np.maximum(q[..., 1], 0)) + np.minimum(np.maximum(q[..., 0], q[..., 1]), 0) - r
    aa = (lambda dd: np.clip(0.5 - dd * s, 0, 1)) if fina else (lambda dd: (dd < 0).astype(float))
    out = np.zeros((N, N, 4))
    filo = max(1.0, round(n * 0.035)) if n < 64 else n * 0.032
    g = np.clip((x * 0.55 + y) / (n * 1.55), 0, 1)[..., None]
    sobre(out, ORO1 * (1 - g) + ORO2 * g, aa(d))
    v = (y / n)[..., None]
    cen = np.clip(1 - np.hypot(x - n * 0.5, y - n * 0.42) / (n * 0.62), 0, 1)[..., None]
    fondo = NOCHE * (1 - 0.55 * cen) + NOCHE2 * 0.55 * cen + np.array([0.0, 0.02, 0.05]) * v
    sobre(out, fondo, aa(d + filo))
    if n >= 48:
        din = d + filo
        sobre(out, hexa('#050A16'), aa(np.abs(din + n * 0.004) - n * 0.004) * 0.6)   # la sombra fina bajo el filo
        # el mar: tres ondas tenues abajo
        for k, (yy, amp, al) in enumerate(((0.80, 0.012, 0.16), (0.86, 0.010, 0.12), (0.915, 0.008, 0.09))):
            w = yy * n + amp * n * np.sin(x / n * (11.0 + 3 * k) + 1.7 * k)
            sobre(out, hexa('#5FB3D9'), aa(np.maximum(np.abs(y - w) - n * 0.0045, din + n * 0.03)) * al)
        sobre(out, hexa('#2A6FB0'), aa(din) * 0.20 * np.clip((y / n - 0.72) / 0.28, 0, 1))
        # estrellas
        for (sx, sy, sr, al) in ((0.17, 0.20, 0.010, 0.75), (0.30, 0.11, 0.006, 0.5), (0.80, 0.17, 0.009, 0.7), (0.87, 0.36, 0.006, 0.5),
                                 (0.12, 0.47, 0.006, 0.45), (0.70, 0.09, 0.005, 0.45), (0.90, 0.58, 0.005, 0.35), (0.10, 0.68, 0.005, 0.3)):
            sobre(out, hexa('#DCEBFF'), aa(np.hypot(x - sx * n, y - sy * n) - max(sr * n, 0.45)) * al * (1.0 if n >= 96 else 0.7))
    return out

def reloj_gl(n, s, alto, giro=GIRO, cy=0.5):
    """el reloj del shader, de alto*n px de alto, centrado en un lienzo de n px (s muestras por pixel)."""
    N = n * s
    k = alto * N / 150.0
    return R.rgba(NIVEL, 1.0, 0.9, N, N, k=k, ox=N / 2 - 50 * k, oy=N * cy - 75 * k, rot=giro).astype(float)

def grande(n, con_loseta=True):
    s = 4 if n >= 128 else 8
    if con_loseta:
        out = loseta(n, s)
        r = reloj_gl(n, s, 0.84)
        # sombra suave del reloj sobre la loseta
        sm = np.asarray(a_img(np.dstack([r[..., 3]] * 4)).getchannel(3).filter(ImageFilter.GaussianBlur(n * s * 0.018)), float) / 255
        sm = np.roll(sm, (int(n * s * 0.012), int(n * s * 0.008)), (0, 1))
        sobre(out, hexa('#02050C'), sm * 0.45 * (out[..., 3] > 0.99))
    else:
        out = np.zeros((n * s, n * s, 4))
        r = reloj_gl(n, s, 0.965 if n >= 128 else 0.94, giro=0.0)
        # sin loseta el cristal no puede transparentar la barra: fondo azul noche bajo toda la silueta, y un contorno
        # de tinta que a 48 y 64 px engorda hasta 1 px para que se lea sobre barra clara
        cuerpo = np.clip(r[..., 3] / 0.5, 0, 1)
        g = max(1.0, n / 64.0) * s * (1.0 if n <= 64 else 0.6)
        borde = np.asarray(Image.fromarray((cuerpo * 255).astype('u1')).filter(ImageFilter.MaxFilter(2 * int(round(g)) + 1)).filter(ImageFilter.GaussianBlur(s * 0.35)), float) / 255
        sobre(out, hexa('#06142B'), borde)
        sobre(out, NOCHE, cuerpo)
    sobre(out, r[..., :3], r[..., 3])
    out = baja(out, s)
    if n <= 64:   # a 48 y 64 el dibujo fino se ablanda al reducir: un poco de filo
        im = a_img(out); rgb = im.convert('RGB').filter(ImageFilter.UnsharpMask(radius=0.7, percent=90 if n < 64 else 50, threshold=0))
        out = np.dstack([np.asarray(rgb, float) / 255, out[..., 3]])
    return out

# ---------- el dibujo chico: a pixel
C = dict(tinta='#06142B', m1='#BFEDEA', m2='#58B4C8', m3='#22688E', v1='#8FD3F2', v2='#2F7FB8', v3='#1D5A93', a1='#FFE06A', a2='#F5B325', a3='#C98314')

def chico(n, con_loseta=True):
    s = 8
    N = n * s
    out = loseta(n, s, fina=True) if con_loseta else np.zeros((N, N, 4))
    y, x = (np.mgrid[0:N, 0:N] + 0.5) / s
    m = {16: 2, 24: 3, 32: 4}[n] if con_loseta else 1   # margen arriba y abajo (la silueta deja 1 px para el contorno)
    Hh = n - 2 * m
    cx = n / 2
    tc = {12: 2, 14: 2, 18: 3, 22: 3, 24: 3, 30: 4}[Hh]            # grosor de la tapa
    wc = {12: 4, 14: 5, 18: 6, 22: 8, 24: 8, 30: 11}[Hh]           # media tapa
    wb = wc - (1 if Hh < 18 else 2)                                # medio bulbo
    nk = 1.0                                                      # medio cuello (el centro cae entre dos pixeles)
    ya, yb = m + tc, n - m - tc
    ym = n / 2
    hb = ym - ya
    ax = np.abs(x - cx); t = np.abs(y - ym) / hb                   # 0 en el cuello, 1 en la tapa
    perfil = nk + (wb - nk) * np.sin(np.clip(t / 0.72, 0, 1) * np.pi / 2) ** 1.15
    vidrio = (ax < perfil) & (y >= ya) & (y < yb)
    dentro = (ax < perfil - 1) & (y >= ya) & (y < yb)
    tapa = (ax < wc) & (((y >= m) & (y < ya)) | ((y >= yb) & (y < n - m)))
    # volutas: a 16 un pixel de alero; a 24, un punto; a 32, un rizo
    rizo = np.zeros_like(tapa); hueco = np.zeros_like(tapa)
    for sy in (ya, yb):
        d = 1 if sy == ya else -1
        if Hh < 18:
            rizo |= (ax >= wc - 1) & (ax < wc) & (y >= min(sy, sy + d)) & (y < max(sy, sy + d))
        elif Hh < 24:
            rizo |= (ax >= wb) & (ax < wc + 1) & (y >= min(sy, sy + 2 * d)) & (y < max(sy, sy + 2 * d))
            rizo |= (ax >= wb - 2) & (ax < wc) & (y >= min(sy, sy + d)) & (y < max(sy, sy + d))
        else:
            c0 = (wc - 0.5, sy + 2.0 * d)
            rr = np.hypot(ax - c0[0], y - c0[1])
            rizo |= rr < 2.5
            hueco |= (np.abs(ax - c0[0]) < 0.5) & (np.abs(y - c0[1]) < 0.5) if Hh < 30 else rr < 0.9
            rizo |= (ax < wc) & (y >= min(sy, sy + d)) & (y < max(sy, sy + d))
    metal = tapa | rizo
    todo = vidrio | metal
    if not con_loseta or True:
        im = Image.fromarray((todo * 255).astype('u1')).filter(ImageFilter.MaxFilter(2 * s + 1))
        sobre(out, hexa(C['tinta']), (np.asarray(im) > 0) * (1.0 if not con_loseta else 0.85))
    # cristal
    sobre(out, hexa(C['v1']), vidrio)
    sobre(out, np.where((x < cx + wb * 0.35)[..., None], hexa(C['v2']), hexa(C['v3'])), dentro)
    # arena: arriba 3/4, abajo 1/4
    ysup = ya + max(1, round(hb * 0.30))
    arriba = dentro & (y >= ysup) & (y < ym)
    yinf = yb - max(2, round(hb * 0.42))
    monte = yinf - (1.0 if Hh >= 18 else 0.0) * np.clip(1 - ax / (wb * 0.6), 0, 1) * (1 if Hh < 24 else 2)
    abajo = dentro & (y >= np.floor(monte)) & (y < yb)
    chorro = (ax < (1 if Hh >= 18 else 0)) & (y >= ym) & (y < yb) & dentro
    arena = arriba | abajo
    sobre(out, np.where((x < cx + max(1, round(wb * 0.35)))[..., None], hexa(C['a2']), hexa(C['a3'])), arena)
    sobre(out, hexa(C['a1']), (arriba & (y < ysup + 1)) | (abajo & (y < np.floor(monte) + 1)) | chorro)
    if Hh >= 18:   # un brillo en el cristal
        sobre(out, hexa('#D9F3FF'), 0.8 * (dentro & (ax > perfil - 2 - (1 if Hh >= 24 else 0)) & (ax < perfil - 1.0 - (0 if Hh < 24 else 1)) & (x < cx) & (y >= ya + 1) & (y < ya + 1 + max(2, round(hb * 0.3)))))
    # metal: fila clara arriba, media, honda abajo
    sobre(out, hexa(C['m2']), metal)
    for (y0, y1) in ((m, ya), (yb, n - m)):
        sobre(out, hexa(C['m1']), tapa & (y >= y0) & (y < y0 + 1))
        if tc >= 3: sobre(out, hexa(C['m3']), tapa & (y >= y1 - 1) & (y < y1))
        sobre(out, hexa(C['m3']), tapa & (y >= y0) & (y < y1) & (x >= cx + wc - max(1, wc // 4)))
    sobre(out, hexa(C['m3']), rizo & ~tapa & (x > cx) & (ax >= wc - 0.01))
    sobre(out, hexa(C['tinta']), hueco & ~tapa)
    return baja(out, s)

def hacer(n, con_loseta=True):
    return chico(n, con_loseta) if n in CHICOS else grande(n, con_loseta)

def ico(path, ims):
    """ICO con una entrada PNG por medida (32 bpp)."""
    datos = []
    for im in ims:
        b = io.BytesIO(); im.save(b, 'PNG', optimize=True); datos.append(b.getvalue())
    cab = struct.pack('<HHH', 0, 1, len(ims)); off = 6 + 16 * len(ims); ent = b''
    for im, d in zip(ims, datos):
        ent += struct.pack('<BBBBHHII', im.width % 256, im.height % 256, 0, 0, 1, 32, len(d), off); off += len(d)
    open(path, 'wb').write(cab + ent + b''.join(datos))

def lamina(vars_, nombre='lamina_icono.png'):
    """cada variante en cada medida sobre barra clara, barra oscura y escritorio; y los chicos ampliados x8."""
    fondos = [('barra clara', hexa('#EEF1F6')), ('barra oscura', hexa('#1F2023')), ('escritorio', None)]
    med = (16, 24, 32, 48, 64, 128, 256)
    anchos = [max(n, 40) + 22 for n in med]
    fw = sum(anchos) + 20; fh = 256 + 36
    W = fw * len(fondos); filas = len(vars_)
    amp = [n * 8 for n in CHICOS] + [48 * 5]
    H = filas * fh + filas * (max(amp) + 24) + 10
    s = Image.new('RGB', (W, H), (40, 42, 48))
    for vi, (tit, f) in enumerate(vars_):
        ims = {n: a_img(f(n)) for n in med}
        for fi, (fn, col) in enumerate(fondos):
            if col is None:
                yy, xx = np.mgrid[0:fh, 0:fw] / float(fh)
                g = np.stack([0.10 + 0.25 * yy + 0.1 * xx, 0.32 + 0.25 * yy, 0.55 + 0.2 * yy - 0.1 * xx], -1)
                bg = Image.fromarray((np.clip(g, 0, 1) * 255).astype('u1'))
            else:
                bg = Image.new('RGB', (fw, fh), tuple(int(c * 255) for c in col))
            xo = 10
            for n, an in zip(med, anchos):
                bg.paste(ims[n], (xo + (an - n) // 2, fh - 18 - n), ims[n]); xo += an
            ImageDraw.Draw(bg).text((6, 4), '%s - %s' % (tit, fn), fill=(128, 128, 128))
            s.paste(bg, (fi * fw, vi * fh))
        xo = 10; y0 = filas * fh + vi * (max(amp) + 24) + 12
        for n in (16, 24, 32, 48):
            k = 8 if n < 48 else 5
            for col in ((0xEE, 0xF1, 0xF6), (0x1F, 0x20, 0x23)):
                b = Image.new('RGB', (n * k + 16, n * k + 16), col)
                z = ims[n].resize((n * k, n * k), Image.NEAREST); b.paste(z, (8, 8), z)
                s.paste(b, (xo, y0)); xo += n * k + 24
    s.save(os.path.join(D, nombre)); print('ok', nombre, s.size)

if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] == 'prueba':
        lamina([('loseta', lambda n: hacer(n, True)), ('silueta', lambda n: hacer(n, False))], '_prueba_icono.png')
    else:
        ims = {}; los = {}
        for n in TAM:
            ims[n] = a_img(hacer(n, False)); ims[n].save(os.path.join(D, 'icono_%d.png' % n), optimize=True)
        ico(os.path.join(D, 'icono.ico'), [ims[n] for n in ICO])
        for n in (48, 72, 96, 144, 192, 512):   # la loseta: Android (mipmap-*) y tiendas
            los[n] = a_img(hacer(n, True)); los[n].save(os.path.join(D, 'icono_loseta_%d.png' % n), optimize=True)
        lamina([('ELEGIDO: silueta', lambda n: np.asarray(ims[n], float) / 255), ('alternativa: loseta', lambda n: hacer(n, True))])
        print('ok icono.ico', os.path.getsize(os.path.join(D, 'icono.ico')), 'bytes')
