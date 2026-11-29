// reloj.glsl: el reloj de arena (dibujo propio, sin texturas). Valido en GLSL ES 3.00 y en 330 core.
// Lienzo: x 0..100, y 0..150 (y hacia abajo). Color y alfa SIN premultiplicar; fuera de la silueta, alfa 0.
// uLevel: fraccion de arena ARRIBA (por AREA, no por altura: tablas ET/EB, las calcula calibra.py).
// Marcas doradas en el cristal: cada 1/5 de la arena (5 x 5 min de los 25).
in vec2 vP;
out vec4 oColor;
uniform float uLevel;
uniform float uFlow;
uniform float uSeconds;
#ifdef RELOJ_CAL
uniform float uCalT; // (solo calibra.py) el borde de la arena de arriba y el de la de abajo, a mano
uniform float uCalB;
#endif

// y del borde de la arena (donde toca el cristal) para 0, 0.05, ... 1 de la arena: arriba (ET) y abajo (EB).
//TABLAS
const float ET[21] = float[21](70.574, 61.606, 59.164, 57.069, 55.137, 53.313, 51.563, 49.866, 48.208, 46.577, 44.963, 43.358, 41.755, 40.146, 38.524, 36.879, 35.201, 33.777, 32.681, 31.557, 30.000);
const float EB[21] = float[21](137.351, 131.626, 128.292, 125.557, 123.155, 120.973, 118.944, 117.024, 115.184, 113.400, 111.654, 109.935, 108.232, 106.535, 104.836, 103.125, 101.393, 99.628, 97.815, 95.935, 93.966);
const vec4 EG = vec4(0.399, 0.854, 0.677, 0.985);
//FIN

const vec3 M_CLARO = vec3(0.74, 0.92, 0.92);
const vec3 M_MEDIO = vec3(0.30, 0.63, 0.73);
const vec3 M_HONDO = vec3(0.11, 0.33, 0.50);
const vec3 TINTA = vec3(0.03, 0.085, 0.18);
const vec3 A_CLARA = vec3(1.00, 0.86, 0.36);
const vec3 A_MEDIA = vec3(0.95, 0.70, 0.17);
const vec3 A_HONDA = vec3(0.74, 0.47, 0.10);
const vec3 ORO = vec3(0.91, 0.77, 0.42);

float suave(float a, float b, float k) { float h = max(k - abs(a - b), 0.0) / k; return min(a, b) - h * h * k * 0.25; }
float cub(float d, float px) { return clamp(0.5 - d / px, 0.0, 1.0); }
float cajaR(vec2 b, float r) { b += r; return length(max(b, 0.0)) + min(max(b.x, b.y), 0.0) - r; }
void capa(inout vec4 acc, vec3 c, float a)
{
    float o = a + acc.a * (1.0 - a);
    acc.rgb = (c * a + acc.rgb * acc.a * (1.0 - a)) / max(o, 0.0001);
    acc.a = o;
}
vec3 metal(float k)
{
    k = clamp(k, 0.0, 1.0);
    return mix(mix(M_HONDO, M_MEDIO, smoothstep(0.0, 0.50, k)), M_CLARO, smoothstep(0.55, 1.0, k));
}
float tablaT(float v)
{
    float t = clamp(v, 0.0, 1.0) * 20.0; int i = int(min(floor(t), 19.0)); float f = t - float(i);
    if (i == 0) f = pow(max(f, 0.00001), EG.x); // los extremos no son rectos: el cuello y el bulbo lleno
    if (i == 19) f = 1.0 - pow(max(1.0 - f, 0.00001), EG.y);
    return mix(ET[i], ET[i + 1], f);
}
float tablaB(float v)
{
    float t = clamp(v, 0.0, 1.0) * 20.0; int i = int(min(floor(t), 19.0)); float f = t - float(i);
    if (i == 0) f = pow(max(f, 0.00001), EG.z);
    if (i == 19) f = 1.0 - pow(max(1.0 - f, 0.00001), EG.w);
    return mix(EB[i], EB[i + 1], f);
}
float campana(float u) { return 1.0 - smoothstep(0.0, 1.0, u); }
float raya(float y, float d, float px) // una marca: una rayita pegada a la pared del cristal
{
    return cub(abs(y) - max(0.32, 0.55 * px), px) * cub(max(d + 0.2, -d - 4.6), px);
}

void main()
{
    vec2 p = vP - vec2(50.0, 75.0);
    vec2 q = abs(p);
    float px = max(0.5 * (length(dFdx(vP)) + length(dFdy(vP))), 0.0001);
    float lado = p.y < 0.0 ? 1.0 : -1.0; // +1 en la mitad de arriba
    float L = clamp(uLevel, 0.0, 1.0), B = 1.0 - L;
    float t = uSeconds;
    vec4 acc = vec4(0.0);

    // ---------- cristal: dos bulbos y el cuello
    float dc = length(q - vec2(0.0, 32.0)) - 25.0;
    float dn = max(q.x - 3.4, q.y - 14.0);
    float dg = suave(dc, dn, 9.0);
    float di = dg + 1.5; // el interior
    capa(acc, TINTA, cub(dg - 0.9, px));
    float cuerpo = cub(dg, px);
    vec2 rb = vec2(p.x, mix(p.y * 0.5, p.y + 32.0 * lado, smoothstep(3.0, 20.0, q.y))) / 25.0; // respecto al centro de su bulbo
    float luzc = clamp(0.5 - 0.42 * (rb.x * 0.6 + rb.y * 0.8), 0.0, 1.0);
    vec3 cvid = mix(vec3(0.10, 0.36, 0.66), vec3(0.40, 0.80, 0.96), luzc);
    capa(acc, cvid, cuerpo * 0.55);

    // ---------- arena
#ifdef RELOJ_CAL
    float eT = uCalT, eB = uCalB;
#else
    float eT = tablaT(L), eB = tablaB(B);
#endif
    float hoyo = 4.6 * smoothstep(1.0, 0.80, L);
    float sT = eT + hoyo * campana(q.x / 18.0);
    float monte = 7.0 * (1.0 - 0.6 * B);
    float sB = eB - monte * campana(q.x / 21.0);
    float pico = eB - monte;
    float mT = cub(max(di, max(sT - vP.y, vP.y - 75.2)), px) * smoothstep(0.0, 0.003, L);
    float mB = cub(max(di, max(sB - vP.y, 75.2 - vP.y)), px) * smoothstep(0.0, 0.003, B);
    float cae = clamp(uFlow, 0.0, 1.0) * smoothstep(0.0, 0.012, L);
    float anc = max(0.78 + 0.07 * sin(vP.y * 1.3 - t * 9.0), 0.55 * px);
    float mC = cub(max(di, max(q.x - anc, max(74.0 - vP.y, vP.y - pico - 1.0))), px) * cae;
#ifdef RELOJ_MEDIR
    oColor = vec4(mT, mB, mC, 1.0);
    return;
#endif
    float sup = p.y < 0.0 ? vP.y - sT : vP.y - sB; // hondura bajo la superficie
    float sombra = smoothstep(-6.0, 16.0, p.x + 0.35 * sup);
    vec3 ca = mix(A_MEDIA, A_HONDA, 0.80 * sombra);
    ca = mix(ca, A_CLARA, (1.0 - smoothstep(0.3, 2.6, sup)) * (0.85 - 0.45 * sombra));
    // ondas: granos que ruedan por el monte (abajo) y hacia el hoyo (arriba) mientras cae
    float onda = 0.5 + 0.5 * sin(q.x * 1.25 - lado * -1.0 * t * 3.2 - 1.4 * sup);
    ca = mix(ca, A_CLARA, cae * 0.22 * onda * (1.0 - smoothstep(0.5, 4.0, sup)) * campana(q.x / 15.0));
    // granitos: motas claras y quietas, apenas
    vec2 gp = vP * 1.25 + vec2(0.0, 0.5 * floor(vP.x * 1.25));
    float azar = fract(sin(dot(floor(gp), vec2(41.31, 17.77))) * 9631.7);
    float mota = step(0.80, azar) * cub((length(fract(gp) - 0.5) - 0.24) / 1.25, px) * (1.0 - clamp(px * 1.6, 0.0, 1.0));
    ca = mix(ca, mix(A_CLARA, A_HONDA, step(0.93, azar)), 0.40 * mota);
    float mA = max(mT, mB);
    capa(acc, ca, mA);
    // el chorro y sus granitos
    vec2 gc = vec2(p.x * 1.9 + 0.5, (vP.y - t * 21.0) * 0.95);
    gc.x += 0.5 * floor(gc.y);
    float grano = step(0.42, fract(sin(dot(floor(gc), vec2(12.9898, 78.233))) * 43758.5453)) * cub((length(fract(gc) - 0.5) - 0.36) / 1.4, px);
    grano = mix(grano, 0.45, clamp(px * 1.3, 0.0, 1.0));
    capa(acc, mix(A_MEDIA, A_CLARA, 0.85 * grano), mC);
    // polvo fino donde pega el chorro
    float polvo = 0.0;
    for (int i = 0; i < 5; i++)
    {
        float fi = float(i);
        float f = fract(t * 0.55 + fi * 0.2 + 0.37 * sin(fi * 12.9));
        float dir = (mod(fi, 2.0) * 2.0 - 1.0) * (0.55 + 0.45 * fract(fi * 0.618));
        vec2 c = vec2(dir * (1.2 + 6.5 * f), pico + 0.6 - 4.2 * sin(f * 3.1416) * (0.6 + 0.4 * fract(fi * 0.37)) + 2.6 * f * f);
        polvo = max(polvo, cub(length(p - (c - vec2(0.0, 75.0))) - 0.44 * (1.0 - 0.6 * f), px) * (1.0 - f * f));
    }
    capa(acc, A_CLARA, polvo * cae * 0.85 * cub(di, px) * (1.0 - mB));

    // ---------- marcas: cada quinto de la arena
    float mk = raya(vP.y - ET[4], di, px) + raya(vP.y - ET[8], di, px) + raya(vP.y - ET[12], di, px) + raya(vP.y - ET[16], di, px)
             + raya(vP.y - EB[4], di, px) + raya(vP.y - EB[8], di, px) + raya(vP.y - EB[12], di, px) + raya(vP.y - EB[16], di, px);
    capa(acc, mix(ORO, vec3(0.55, 0.33, 0.07), mA), min(mk, 1.0) * mix(0.85, 0.50, mA) * clamp(1.45 - 0.5 * px, 0.40, 1.0));

    // ---------- brillo satinado del cristal (sobre la arena)
    float borde = cub(di, px); // 1 dentro, 0 en la pared
    capa(acc, mix(vec3(0.30, 0.62, 0.84), vec3(0.72, 0.93, 0.98), luzc), cuerpo * (1.0 - borde) * 0.80);
    float arco = smoothstep(1.2, 3.2, -di) * (1.0 - smoothstep(4.6, 7.4, -di));
    float haz = arco * smoothstep(0.55, 0.92, dot(normalize(rb + vec2(0.0001)), vec2(-0.74, -0.67 * lado + 0.0 * rb.y)));
    haz *= smoothstep(18.0, 26.0, q.y);
    capa(acc, vec3(0.86, 0.97, 1.0), haz * 0.34 * (1.0 - 0.6 * mA));
    capa(acc, vec3(0.02, 0.10, 0.30), cuerpo * 0.20 * smoothstep(-4.0, 22.0, p.x) * smoothstep(9.0, 0.0, -di));
    // destello que recorre el cristal cada pocos segundos
    float fase = fract(t / 6.5) * 4.0;
    float pos = mix(-95.0, 95.0, fase);
    float u = p.x * 0.62 + p.y * 0.78 - pos;
    capa(acc, vec3(0.90, 0.98, 1.0), cuerpo * 0.20 * exp(-u * u / 30.0) * step(fase, 1.0));

    // ---------- tapas: plato, labio y collar (escalonados)
    float ty = q.y;
    float hw = mix(27.0, 30.5, clamp((ty - 62.5) / 9.0, 0.0, 1.0)) + (lado < 0.0 ? 1.5 : 0.0);
    float dp = cajaR(vec2(q.x - hw, abs(ty - 67.0) - 4.5), 1.6);
    float dl = cajaR(vec2(q.x - 21.0, abs(ty - 61.0) - 1.9), 1.3);
    float dk = cajaR(vec2(q.x - 13.5, abs(ty - 57.0) - 2.6), 1.0);
    float dt = min(dp, min(dl, dk));
    capa(acc, TINTA, cub(dt - 0.9, px));
    float cil = 1.0 - (p.x + 9.0) * (p.x + 9.0) / 1500.0; // son discos: la luz cae a un lado
    float arriba = (vP.y - (75.0 - lado * 67.0)) / 4.5; // -1 el canto de arriba, +1 el de abajo
    float kp = 0.06 + 0.50 * cil * cil - 0.12 * arriba + 0.34 * (1.0 - smoothstep(-1.0, -0.42, arriba));
    float kl = 0.16 + 0.52 * cil * cil + 0.08 * lado;
    float kk = 0.02 + 0.40 * cil * cil - 0.05 * lado;
    capa(acc, metal(dp < min(dl, dk) ? kp : (dl < dk ? kl : kk)), cub(dt, px));
    capa(acc, TINTA, 0.50 * cub(abs(ty - 62.6) - 0.28, px) * cub(q.x - 20.6, px)); // las juntas
    capa(acc, TINTA, 0.50 * cub(abs(ty - 59.4) - 0.28, px) * cub(q.x - 13.1, px));

    // ---------- brazos con volutas
    vec2 a = vec2(q.x, q.y);
    float sa = 31.0 / 50.0, co = sqrt(1.0 - sa * sa);
    float ra = length(a - vec2(0.0, 4.0)) - 50.0;
    float ha = mix(2.7, 2.1, clamp(q.x / 31.0, 0.0, 1.0));
    vec2 fin = vec2(31.0, 4.0 + 50.0 * co);
    float da = max(abs(ra) - ha, dot(a - fin, vec2(co, -sa)) - 0.4);
    vec2 na = (a - vec2(0.0, 4.0)) / 50.0;
    const vec2 LUZ = vec2(-0.45, -0.89);
    float ka = 0.52 + 0.42 * (ra / ha) * dot(vec2(na.x * sign(p.x), -na.y * lado), LUZ);
    const float R0 = 7.4, PASO = 4.1, VUELTAS = 1.2;
    vec2 cv = fin + R0 * vec2(sa, co);
    vec2 v = a - cv;
    float rho = length(v);
    float a0 = atan(-co, -sa);
    float s0 = fract((atan(v.y, v.x) - a0) / 6.28319);
    float r1 = R0 - PASO * s0, h1 = mix(2.1, 1.45, s0 / VUELTAS);
    float s1 = s0 + 1.0;
    float r2 = R0 - PASO * s1, h2 = mix(2.1, 1.45, s1 / VUELTAS);
    float d1 = abs(rho - r1) - h1;
    float d2 = s1 <= VUELTAS ? abs(rho - r2) - h2 : 99.0;
    float ds = min(d1, d2);
    float uv = d1 < d2 ? (rho - r1) / h1 : (rho - r2) / h2;
    vec2 nv = v / max(rho, 0.001);
    float kv = 0.52 + 0.42 * uv * dot(vec2(nv.x * sign(p.x), -nv.y * lado), LUZ);
    float ang = a0 + 6.28319 * VUELTAS;
    vec2 ojo = cv + (R0 - PASO * VUELTAS) * vec2(cos(ang), sin(ang));
    float dj = length(a - ojo) - 2.35;
    float db = min(min(da, ds), dj);
    capa(acc, TINTA, cub(db - 0.9, px));
    float kb = da < min(ds, dj) ? ka : (ds < dj ? kv : 0.82 - 0.36 * smoothstep(0.2, 1.0, length((a - ojo) * vec2(sign(p.x), -lado) - 0.7 * LUZ) / 2.35));
    capa(acc, metal(kb + 0.10 * (-p.x / 45.0)), cub(db, px));

    // ---------- la perla del centro
    vec2 e = vec2(p.x, q.y - 50.5) / vec2(3.5, 4.7);
    float de = (length(e) - 1.0) * 3.5;
    capa(acc, TINTA, cub(de - 0.9, px));
    vec2 el = vec2(e.x, e.y * -lado);
    float kpe = 0.86 - 0.42 * smoothstep(-0.5, 1.1, el.x * 0.6 + el.y * 0.8);
    capa(acc, mix(metal(kpe), vec3(0.97, 0.99, 1.0), 0.55 * (1.0 - smoothstep(0.0, 0.75, length(el - vec2(-0.25, -0.30))))), cub(de, px));

    oColor = acc;
}
