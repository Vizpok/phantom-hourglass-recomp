"""calibra.py: calcula las tablas ET/EB de reloj.glsl (el borde de la arena para que su AREA sea proporcional a uLevel)
midiendo pixeles del propio shader (RELOJ_CAL + RELOJ_MEDIR) por biseccion, y las escribe entre //TABLAS y //FIN.
uso: py calibra.py   (despues: py render.py medir)"""
import os, re, io, math
import render as R
D = os.path.dirname(os.path.abspath(__file__))
H = 900; W = 600
E_LLENO = 30.0  # el borde de la arena con el bulbo de arriba lleno
DEFS = 'RELOJ_CAL RELOJ_MEDIR'

def area(level, e, canal):
    cal = (e, 140.0) if canal == 0 else (10.0, e)
    level = min(max(level, 0.004), 0.996)  # (en 0 y 1 el shader apaga la arena de ese lado)
    return float(R.rgba(level, 0.0, 0.0, W, H, defs=DEFS, cal=cal)[:, :, canal].sum())

A0 = area(1.0, E_LLENO, 0)
print('area llena: %.1f u2' % (A0 / (H / 150.0) ** 2))

def busca(level, canal, obj, lo, hi):
    """el borde e con area = obj (el area crece cuando e baja)."""
    for _ in range(24):
        m = (lo + hi) / 2
        if area(level, m, canal) > obj: lo = m
        else: hi = m
    return (lo + hi) / 2

CERO = 0.0002 * A0
ET = [busca(i / 20.0, 0, max(i / 20.0 * A0, CERO), 15.0, 80.0) for i in range(21)]; ET[20] = E_LLENO
EB = [busca(1 - i / 20.0, 1, max(i / 20.0 * A0, CERO), 76.0, 145.0) for i in range(21)]
def expo(e0, em, e1):  # mix(e0, e1, 0.5 ** g) = em
    r = (em - e0) / (e1 - e0)
    return math.log(min(max(r, 0.02), 0.98)) / math.log(0.5)
EG = [expo(ET[0], busca(0.025, 0, 0.025 * A0, 15.0, 80.0), ET[1]),
      expo(ET[20], busca(0.975, 0, 0.975 * A0, 15.0, 80.0), ET[19]),
      expo(EB[0], busca(0.975, 1, 0.025 * A0, 76.0, 145.0), EB[1]),
      expo(EB[20], busca(0.025, 1, 0.975 * A0, 76.0, 145.0), EB[19])]
fmt = lambda n, v: 'const float %s[21] = float[21](%s);' % (n, ', '.join('%.3f' % x for x in v))
txt = fmt('ET', ET) + '\n' + fmt('EB', EB) + '\nconst vec4 EG = vec4(%s);' % ', '.join('%.3f' % x for x in EG)
p = os.path.join(D, 'reloj.glsl')
s = io.open(p, encoding='utf-8').read()
s = re.sub(r'//TABLAS\n.*?//FIN', lambda m: '//TABLAS\n' + txt + '\n//FIN', s, flags=re.S)
io.open(p, 'w', encoding='utf-8', newline='\n').write(s)
print(txt)
