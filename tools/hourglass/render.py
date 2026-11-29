"""render.py: dibuja reloj.glsl con moderngl sin ventana (GLSL 330 core) y arma las laminas.
como modulo: rgba(level, flow, seconds, w, h, ...) -> numpy RGBA 0..1 ; sobre(a, fondo) -> PIL
uso: py render.py lamina            -> lamina_reloj.png (niveles, tamanos, momentos)
     py render.py una salida.png [--level L] [--flow F] [--seconds S] [--h H] [--zoom x0,y0,x1,y1]
     py render.py medir             -> areas de arena por pixeles (arriba / abajo) contra uLevel
     py render.py es                -> compila y dibuja en GLSL ES 3.00 (Edge sin ventana, WebGL2)"""
import os, sys, io, argparse
import numpy as np
import moderngl
from PIL import Image, ImageDraw
D = os.path.dirname(os.path.abspath(__file__))
NOCHE = (0x0A, 0x12, 0x24)
_ctx = None; _prog = {}
VS = ('#version 330 core\nlayout(location=0) in vec2 a; out vec2 vP; uniform vec4 uMap; uniform vec2 uView; uniform float uRot;\n'
      'void main(){ vP = a; vec2 c = a - vec2(50., 75.); float s = sin(uRot), k = cos(uRot); c = vec2(c.x * k - c.y * s, c.x * s + c.y * k) + vec2(50., 75.);\n'
      ' vec2 q = c * uMap.x + uMap.yz; gl_Position = vec4(q.x / uView.x * 2. - 1., 1. - q.y / uView.y * 2., 0, 1); }')

def fuente():
    src = io.open(os.path.join(D, 'reloj.glsl'), encoding='utf-8').read()
    assert all(ord(c) < 127 for c in src), 'solo ASCII'
    assert ')"' not in src
    return src

def prog(defs=''):
    global _ctx
    if _ctx is None: _ctx = moderngl.create_standalone_context(require=330)
    if defs not in _prog:
        _prog[defs] = _ctx.program(vertex_shader=VS, fragment_shader='#version 330 core\n' + ''.join('#define %s\n' % d for d in defs.split()) + '#line 1\n' + fuente())
    return _prog[defs]

def rgba(level=0.75, flow=1.0, seconds=0.0, w=280, h=420, k=None, ox=None, oy=None, rot=0.0, defs='', cal=None, zoom=None):
    """k: pixeles por unidad (por omision, el reloj llena el alto); rot en grados."""
    p = prog(defs)
    if zoom:
        x0, y0, x1, y1 = zoom
        k = min(w / (x1 - x0), h / (y1 - y0)); ox, oy = -x0 * k, -y0 * k
    if k is None: k = h / 150.0
    if ox is None: ox = (w - 100 * k) / 2
    if oy is None: oy = (h - 150 * k) / 2
    fbo = _ctx.simple_framebuffer((w, h), components=4, dtype='f4')
    fbo.use(); fbo.clear(0, 0, 0, 0)
    vbo = _ctx.buffer(np.array([-20, -20, 120, -20, -20, 170, 120, 170], 'f4').tobytes())
    vao = _ctx.vertex_array(p, [(vbo, '2f', 'a')])
    p['uMap'].value = (k, ox, oy, 0); p['uView'].value = (w, h)
    if 'uRot' in p: p['uRot'].value = np.radians(rot)
    for n, v in (('uLevel', level), ('uFlow', flow), ('uSeconds', seconds)):
        if n in p: p[n].value = v
    if cal:
        for n, v in zip(('uCalT', 'uCalB'), cal):
            if n in p: p[n].value = v
    _ctx.disable(moderngl.BLEND)
    vao.render(moderngl.TRIANGLE_STRIP)
    a = np.frombuffer(fbo.read(components=4, dtype='f4'), 'f4').reshape(h, w, 4)[::-1].copy()
    fbo.release(); vao.release(); vbo.release()
    return np.clip(a, 0, 1)

def sobre(a, fondo=NOCHE):
    f = np.array(fondo, float) / 255 if not isinstance(fondo, np.ndarray) else fondo
    out = f * (1 - a[:, :, 3:]) + a[:, :, :3] * a[:, :, 3:]
    return Image.fromarray((out * 255 + 0.5).astype('u1'))

def hoja(ims, cols, pad=6, fondo=NOCHE):
    rows = (len(ims) + cols - 1) // cols
    cw = max(i.width for i in ims); ch = max(i.height for i in ims)
    s = Image.new('RGB', (cols * (cw + pad) + pad, rows * (ch + pad) + pad), fondo)
    for n, im in enumerate(ims): s.paste(im, (pad + (n % cols) * (cw + pad) + (cw - im.width) // 2, pad + (n // cols) * (ch + pad) + (ch - im.height)))
    return s

def uno(level, flow, seconds, h, **kw):
    w = int(round(h * 100 / 150))
    return sobre(rgba(level, flow, seconds, w, h, **kw))

def lamina():
    f1 = [uno(l, 1.0 if 0 < l else 0.0, 1.3, 420) for l in (1.0, 0.75, 0.5, 0.25, 0.0)]
    f2 = [uno(0.6, 1.0, s, 420) for s in (0.0, 0.4, 2.1, 6.9)] + [uno(0.6, 0.0, 0.0, 420)]
    chicos = []
    for h in (240, 120, 60):
        chicos += [uno(l, 1.0, 0.8, h) for l in (1.0, 0.75, 0.5, 0.25, 0.0)]
    a = hoja(f1, 5); b = hoja(f2, 5); c = hoja(chicos[:5], 5); d = hoja(chicos[5:10], 5); e = hoja(chicos[10:], 5)
    W = a.width
    H = a.height + b.height + c.height + max(d.height, e.height)
    s = Image.new('RGB', (W, H), NOCHE)
    s.paste(a, (0, 0)); s.paste(b, (0, a.height)); s.paste(c, ((W - c.width) // 2, a.height + b.height))
    y = a.height + b.height + c.height
    s.paste(d, (W // 2 - d.width - 20, y)); s.paste(e, (W // 2 + 20, y + d.height - e.height))
    s.save(os.path.join(D, 'lamina_reloj.png')); print('ok lamina_reloj.png', s.size)

def medir(h=1200, verb=True):
    """areas por pixeles con la mascara del propio shader (RELOJ_MEDIR): arriba/abajo contra uLevel."""
    w = h * 100 // 150
    lleno = rgba(1.0, 0.0, 0.0, w, h, defs='RELOJ_MEDIR')[:, :, 0].sum()
    peor = 0
    for l in (0, .1, .25, .5, .75, .9, 1, .03, .125, .33, .475, .62, .875, .97):
        m = rgba(l, 0.0, 0.0, w, h, defs='RELOJ_MEDIR')
        at, ab = m[:, :, 0].sum() / lleno, m[:, :, 1].sum() / lleno
        peor = max(peor, abs(at - l), abs(ab - (1 - l)))
        if verb: print('nivel %.3f  arriba %.4f (%+.2f %%)  abajo %.4f (%+.2f %%)  suma %.4f' % (l, at, (at - l) * 100, ab, (ab - (1 - l)) * 100, at + ab))
    print('peor error: %.2f %% del total' % (peor * 100))
    return peor

def es(out='es300.png'):
    """compila y dibuja en ES 3.00 con Edge sin ventana (WebGL2)."""
    import json, pathlib, subprocess, tempfile, shutil, time
    EDGE = r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe'
    w, h = 4 * 200, 300
    html = '''<!doctype html><meta charset=utf-8><style>body{margin:0;overflow:hidden;background:#0A1224}canvas{position:absolute;left:0;top:0}</style>
<canvas id=c width=%(w)d height=%(h)d></canvas><pre id=e style="color:#f88;position:absolute"></pre><script>
const src=%(src)s;const gl=c.getContext('webgl2',{alpha:true,premultipliedAlpha:false,preserveDrawingBuffer:true,antialias:false});
function sh(t,s){const o=gl.createShader(t);gl.shaderSource(o,s);gl.compileShader(o);
 if(!gl.getShaderParameter(o,gl.COMPILE_STATUS)){e.textContent+='COMPILA: '+gl.getShaderInfoLog(o);}return o;}
const head='#version 300 es\\nprecision highp float;\\nprecision highp int;\\n';
const vs=head+'layout(location=0) in vec2 a;out vec2 vP;uniform vec4 uMap;uniform vec2 uView;void main(){vP=a;vec2 q=a*uMap.x+uMap.yz;gl_Position=vec4(q.x/uView.x*2.-1.,1.-q.y/uView.y*2.,0,1);}';
const p=gl.createProgram();gl.attachShader(p,sh(gl.VERTEX_SHADER,vs));gl.attachShader(p,sh(gl.FRAGMENT_SHADER,head+src));gl.linkProgram(p);
if(!gl.getProgramParameter(p,gl.LINK_STATUS))e.textContent+='ENLAZA: '+gl.getProgramInfoLog(p);
gl.useProgram(p);gl.viewport(0,0,c.width,c.height);gl.clearColor(0,0,0,0);gl.clear(gl.COLOR_BUFFER_BIT);
gl.bindBuffer(gl.ARRAY_BUFFER,gl.createBuffer());gl.bufferData(gl.ARRAY_BUFFER,new Float32Array([-20,-20,120,-20,-20,170,120,170]),gl.STATIC_DRAW);
gl.enableVertexAttribArray(0);gl.vertexAttribPointer(0,2,gl.FLOAT,false,0,0);const U=n=>gl.getUniformLocation(p,n);
gl.enable(gl.BLEND);gl.blendFuncSeparate(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA,gl.ONE,gl.ONE_MINUS_SRC_ALPHA);
[1,0.75,0.4,0].forEach((l,i)=>{gl.uniform4f(U('uMap'),2,i*200,0,0);gl.uniform2f(U('uView'),c.width,c.height);
gl.uniform1f(U('uLevel'),l);gl.uniform1f(U('uFlow'),1);gl.uniform1f(U('uSeconds'),1.3);gl.drawArrays(gl.TRIANGLE_STRIP,0,4);});
if(!e.textContent)e.textContent='BIEN '+gl.getParameter(gl.SHADING_LANGUAGE_VERSION);
</script>''' % dict(w=w, h=h, src=json.dumps(fuente()))
    out = os.path.join(D, out)
    if os.path.exists(out): os.remove(out)
    d = tempfile.mkdtemp(prefix='reloj_')
    page = os.path.join(d, 'p.html'); open(page, 'w', encoding='utf-8').write(html)
    uri = pathlib.Path(page).as_uri()
    base = [EDGE, '--headless=new', '--disable-extensions', '--no-first-run', '--hide-scrollbars', '--force-device-scale-factor=1',
            '--user-data-dir=' + os.path.join(d, 'u'), '--window-size=%d,%d' % (w, h), '--virtual-time-budget=3000']
    subprocess.run(base + ['--screenshot=' + out, uri], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=90)
    dom = subprocess.run(base + ['--dump-dom', uri], capture_output=True, timeout=90).stdout.decode('utf-8', 'replace')
    for _ in range(20):
        shutil.rmtree(d, ignore_errors=True)
        if not os.path.exists(d): break
        time.sleep(0.1)
    print('ES 3.00:', dom.split('<pre id="e"', 1)[-1].split('>', 1)[-1].split('</pre>')[0].strip() if '<pre id="e"' in dom else 'sin respuesta', '|', out if os.path.exists(out) else 'sin imagen')

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('que'); ap.add_argument('out', nargs='?')
    ap.add_argument('--level', type=float, default=0.75); ap.add_argument('--flow', type=float, default=1.0)
    ap.add_argument('--seconds', type=float, default=1.3); ap.add_argument('--h', type=int, default=420); ap.add_argument('--zoom')
    a = ap.parse_args()
    try:
        prog()
    except Exception as e:
        print('SHADER:', e); sys.exit(1)
    if a.que == 'lamina': lamina()
    elif a.que == 'medir': medir()
    elif a.que == 'es': es()
    else:
        if a.zoom:
            z = tuple(map(float, a.zoom.split(',')))
            im = sobre(rgba(a.level, a.flow, a.seconds, int(a.h * (z[2] - z[0]) / (z[3] - z[1])), a.h, zoom=z))
        else: im = uno(a.level, a.flow, a.seconds, a.h)
        im.save(os.path.join(D, a.out)); print('ok', a.out)
