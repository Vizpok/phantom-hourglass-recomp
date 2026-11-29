"""icono_rom.py: el icono con el sprite del Reloj del propio juego, leido de la ROM de quien compila. Escribe un .ico que
NO se comparte (va en extracted/, que git ignora); si esta, CMake lo usa en lugar de res/app.ico.
uso: py icono_rom.py <rom.nds> [salida.ico]     (por omision ../../extracted/icon.ico)"""
import os, sys
import numpy as np
from PIL import Image
import nitro
import icono as I

D = os.path.dirname(os.path.abspath(__file__))
# 16, 24 y 32 px: el dibujo a pixel de icono.py con los colores del sprite (reducido a esas medidas no se lee)
I.C.update(tinta='#002041', m1='#FFFFFF', m2='#CDD5DE', m3='#7FA3AE', v1='#5C9A7C', v2='#417B62', v3='#206A4A', a1='#F0D84A', a2='#D8B81C', a3='#A97A08')


def sprite(rom):
    fs = nitro.nitrofs(rom)
    im = nitro.narc_sprites(nitro.lz10(fs['/English/Menu/UI_main/cltItemU.bin']))[19].convert('RGBA')
    return im.crop(im.getchannel(3).getbbox())


def medida(sp, n):
    if n in I.CHICOS:
        return I.a_img(I.hacer(n, False))
    k = (n - (2 if n <= 64 else 8)) / sp.height
    if k >= 2: k = int(k)                                   # pixeles enteros
    elif k > 1: k = int(k * 2) / 2
    grande = sp.resize((sp.width * 8, sp.height * 8), Image.NEAREST)
    w, h = max(1, round(sp.width * k)), max(1, round(sp.height * k))
    a = np.asarray(grande.convert('RGBa').resize((w, h), Image.BOX).convert('RGBA'))
    out = Image.new('RGBA', (n, n))
    out.paste(Image.fromarray(a), ((n - w) // 2, (n - h) // 2))
    return out


if __name__ == '__main__':
    sp = sprite(open(sys.argv[1], 'rb').read())
    salida = sys.argv[2] if len(sys.argv) > 2 else os.path.join(D, '..', '..', 'extracted', 'icon.ico')
    os.makedirs(os.path.dirname(os.path.abspath(salida)), exist_ok=True)
    ims = [medida(sp, n) for n in I.ICO]
    I.ico(salida, ims)
    if len(sys.argv) > 3:
        hoja = Image.new('RGB', (1240, 560), (31, 32, 35)); hoja.paste((238, 241, 246), (0, 280, 1240, 560))
        for y in (0, 280):
            x = 10
            for im in ims:
                hoja.paste(im, (x, y + 10), im); x += im.width + 14
            x = 640
            for im in ims[:5]:
                z = im.resize((im.width * 2, im.height * 2), 0); hoja.paste(z, (x, y + 10), z); x += z.width + 8
        hoja.save(sys.argv[3])
    print('ok', salida)
