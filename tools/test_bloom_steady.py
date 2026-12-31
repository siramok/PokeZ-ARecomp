#!/usr/bin/env python3
"""The bloom's first image averaged over the frames (bloom_steady.frag in runtime/nvn/vulkan/shaders.c). No game files, no GPU.

The shader's own text is compiled as C++ (clang's vectors have GLSL's swizzles), and as GLSL where a compiler is there.
A scene of 640x360 with the jitter goes through both passes. Checked: a lamp smaller than a pixel, drawn in one frame and
missed in the next, glows steadily, as bright as on average, also with the camera turning; lights that are switched on or
off, flash or move by themselves and a wall of blocks look as they were drawn; a broken value in the history doesn't stay.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = open(os.path.join(HERE, '..', 'runtime', 'nvn', 'vulkan', 'shaders.c'), encoding='utf-8').read()


def glsl():
    at = SRC.index('if (!strcmp(name, "bloom_steady.frag"))')
    lines = (re.match(r'\s*(?:return )?"((?:[^"\\]|\\.)*)"', x) for x in SRC[at:SRC.index('";\n    }', at) + 2].split('\n'))
    return ''.join(m.group(1).replace('\\n', '\n') for m in lines if m)


def shader():
    text = '\n'.join(x for x in glsl().split('\n') if not x.startswith(('#version', 'layout(')))
    text = re.sub(r'(?<![\w.])(\d+\.\d*(?:e-?\d+)?|\d+e-?\d+)(?![\w.])', r'\1f', text)
    return re.sub(r'\b(i?vec[234])\(', r'mk_\1(', text).replace('void main()', 'void frag()')


def compiles(d):
    tool = shutil.which('glslc') or shutil.which('glslangValidator')
    if not tool:
        print('     no GLSL compiler: only as C++')
        return not os.environ.get('CI')
    src = os.path.join(d, 'bloom.frag')
    with open(src, 'w', encoding='utf-8', newline='\n') as f:
        f.write(glsl())
    ok = not subprocess.run([tool] + ([] if 'glslc' in tool else ['-V']) + [src, '-o', os.path.join(d, 'bloom.spv')]).returncode
    print('ok   compiles as GLSL' if ok else 'FAIL compiles as GLSL')
    return ok


CPP = r'''
#include <cmath>
#include <cstdio>
#include <vector>
typedef float vec2 __attribute__((ext_vector_type(2)));
typedef float vec3 __attribute__((ext_vector_type(3)));
typedef float vec4 __attribute__((ext_vector_type(4)));
typedef int ivec2 __attribute__((ext_vector_type(2)));
struct mat4 { vec4 c[4]; };
static vec4 operator*(const mat4 &m, vec4 v) { return m.c[0] * v.x + m.c[1] * v.y + m.c[2] * v.z + m.c[3] * v.w; }
static vec2 mk_vec2(float a) { return (vec2){a, a}; }
static vec2 mk_vec2(float a, float b) { return (vec2){a, b}; }
static vec2 mk_vec2(ivec2 a) { return (vec2){(float)a.x, (float)a.y}; }
static vec3 mk_vec3(float a, float b, float c) { return (vec3){a, b, c}; }
static vec4 mk_vec4(float a) { return (vec4){a, a, a, a}; }
static vec4 mk_vec4(float a, float b, float c, float d) { return (vec4){a, b, c, d}; }
static vec4 mk_vec4(vec3 a, float d) { return (vec4){a.x, a.y, a.z, d}; }
static vec4 mk_vec4(vec2 a, float c, float d) { return (vec4){a.x, a.y, c, d}; }
static ivec2 mk_ivec2(vec2 a) { return (ivec2){(int)a.x, (int)a.y}; }
static float max(float a, float b) { return b > a ? b : a; }
static float min(float a, float b) { return b < a ? b : a; }
static float clamp(float x, float a, float b) { return min(max(x, a), b); }
static vec2 fract(vec2 a) { return mk_vec2(a.x - floorf(a.x), a.y - floorf(a.y)); }
static vec2 floor(vec2 a) { return mk_vec2(floorf(a.x), floorf(a.y)); }
static vec2 mix(vec2 a, vec2 b, vec2 k) { return a * (1 - k) + b * k; }
static vec2 clamp(vec2 x, vec2 a, vec2 b) { return mk_vec2(clamp(x.x, a.x, b.x), clamp(x.y, a.y, b.y)); }
static float mix(float a, float b, float k) { return a * (1 - k) + b * k; }
static vec4 mix(vec4 a, vec4 b, float k) { return a * (1 - k) + b * k; }
static float smoothstep(float a, float b, float x) { x = clamp((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }
static float dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
using std::abs;
static vec3 mix(vec3 a, vec3 b, float k) { return a * (1 - k) + b * k; }
static vec4 abs(vec4 a) { return mk_vec4(fabsf(a.x), fabsf(a.y), fabsf(a.z), fabsf(a.w)); }
static int lessThan(vec2 a, vec2 b) { return (a.x < b.x) | (a.y < b.y) << 1; }
static int greaterThan(vec2 a, vec2 b) { return lessThan(b, a); }
static int bits(vec4 a, vec4 b, bool eq) { int r = 0; for (int i = 0; i < 4; i++) r |= (eq ? a[i] >= b[i] : a[i] < b[i]) << i; return r; }
static int greaterThanEqual(vec4 a, vec4 b) { return bits(a, b, true); }
static int lessThan(vec4 a, vec4 b) { return bits(a, b, false); }
static int lessThanEqual(vec4 a, vec4 b) { return greaterThanEqual(b, a); }
static bool any(int m) { return m != 0; }
static bool all(int m) { return m == 15; }
struct Img { int w, h; std::vector<vec4> p; Img(int w, int h) : w(w), h(h), p((size_t)(w * h), mk_vec4(0)) {}
    vec4 at(int x, int y) const { x = x < 0 ? 0 : x >= w ? w - 1 : x, y = y < 0 ? 0 : y >= h ? h - 1 : y; return p[(size_t)(y * w + x)]; } };
typedef const Img *sampler2D;
static ivec2 textureSize(sampler2D s, int) { return (ivec2){s->w, s->h}; }
static vec4 texelFetch(sampler2D s, ivec2 q, int) { return s->at(q.x, q.y); }
static vec4 textureLod(sampler2D s, vec2 uv, float) {
    float x = uv.x * s->w - 0.5f, y = uv.y * s->h - 0.5f, fx = x - floorf(x), fy = y - floorf(y);
    int i = (int)floorf(x), j = (int)floorf(y);
    return mix(mix(s->at(i, j), s->at(i + 1, j), fx), mix(s->at(i, j + 1), s->at(i + 1, j + 1), fx), fy);
}
static sampler2D now, old, dep;
static struct { mat4 to_prev; vec4 n, k; } p;
static vec4 gl_FragCoord, o;
@SHADER@
enum { W = 160, H = 90 };
static Img hist(W, H), shown(W, H), depth(640, 360);
static int bad, Y0 = 0, Y1 = H;  // (the rows gone through: only where the light is, for time)
static void check(bool ok, const char *what, float got) { printf("%s %s (%.3f)\n", ok ? "ok  " : "FAIL", what, got); bad += !ok; }
static const float BACK = 0.05f;
// what a light adds to the picture around x, y
static float glow(const Img &i, float x, float y, int r = 8) {
    float s = 0;
    for (int b = (int)y - r; b <= (int)y + r; b++) for (int a = (int)x - r; a <= (int)x + r; a++) if (a >= 0 && b >= 0 && a < W && b < H) s += i.at(a, b).x - BACK;
    return s;
}
// The jitter: 0 to 1 pixel of the scene, Halton's sequence over 32 frames
static float halton(int i, int base) { float f = 1, r = 0; for (i = i % 32 + 1; i; i /= base) f /= base, r += f * (i % base); return r; }
static float jx(int f) { return halton(f, 2); }
static float jy(int f) { return halton(f, 3); }
// The scene as the game draws it, 640x360 with one light of size pixels at x, y (its pixels): a pixel has it or not. Its bloom's
// first image: the mean of 4x4
static Img none(W, H);
static Img light(float x, float y, float size, float v, int f) {
    Img i = none;
    x += jx(f), y += jy(f);
    for (int b = max(0, floorf(y)); b < y + size && b < H * 4; b++) for (int a = max(0, floorf(x)); a < x + size && a < W * 4; a++)
        if (a + 0.5f >= x && a + 0.5f < x + size && b + 0.5f >= y && b + 0.5f < y + size) i.p[(size_t)(b / 4 * W + a / 4)] += mk_vec4(v / 16);
    return i;
}
// A frame: into hist, and what the game goes on with into shown. shift: how far the camera's turn moved the picture, in pixels
// of the scene
static void frame(const Img &in, float share, int f = 0, float shift = 0) {
    Img out = none;
    now = &in, old = &hist, dep = &depth;
    for (int i = 0; i < 4; i++) { p.to_prev.c[i] = mk_vec4(0); p.to_prev.c[i][i] = 1; }
    p.to_prev.c[3].x = -2 * shift / (4 * W);
    p.n = mk_vec4(W, H, jx(f) / (4 * W), jy(f) / (4 * H)), p.k = mk_vec4(share, 640, 360, 0);
    for (int y = Y0; y < Y1; y++) for (int x = 0; x < W; x++) { gl_FragCoord = mk_vec4(x + 0.5f, y + 0.5f, 0, 1); frag(); out.p[(size_t)(y * W + x)] = o; }
    hist = out, now = &hist, p.k.w = 1;
    for (int y = Y0; y < Y1; y++) for (int x = 0; x < W; x++) {
        gl_FragCoord = mk_vec4(x + 0.5f, y + 0.5f, 0, 1), frag();
        shown.p[(size_t)(y * W + x)] = mix(in.at(x, y), o, o.w);
    }
}
static float away(const Img &a, const Img &b) { float d = 0; for (size_t i = (size_t)(Y0 * W); i < (size_t)(Y1 * W); i++) d = max(d, fabsf(a.p[i].x - b.p[i].x) / max(a.p[i].x, b.p[i].x)); return d; }
int main() {
    const float K = 0.08f, V = 8000;
    for (auto &q : none.p) q = mk_vec4(BACK);
    char what[160];
    // a lamp smaller than a pixel, the camera still or turning (pixels a frame)
    Y0 = 28, Y1 = 52;
    for (float size : {0.8f, 0.6f, 0.5f}) for (float turn : {0.0f, 0.3f, 1.2f, 5.6f}) {
        frame(none, 1);
        float lo = 1e9f, hi = 0, mean = 0, drawn = 0, dlo = 1e9f, dhi = 0;
        const int from = turn > 5 ? 50 : 160, to = turn > 5 ? 95 : 400;
        for (int f = 0; f < to; f++) {
            const float x = 60.3f + turn * f;
            const Img in = light(x, 160.7f, size, V, f);
            frame(in, K, f, turn);
            if (f < from) continue;
            const float s = glow(shown, x / 4, 40), d = glow(in, x / 4, 40);
            lo = min(lo, s), hi = max(hi, s), mean += s / (to - from), dlo = min(dlo, d), dhi = max(dhi, d), drawn += d / (to - from);
        }
        snprintf(what, sizeof what, "a lamp of %.1f pixels, the camera turning %.1f a frame: as bright as drawn", size, turn);
        check(fabsf(mean / drawn - 1) < 0.15f, what, mean / drawn);
        snprintf(what, sizeof what, "  and steadier: %.2f of its mean, as drawn", (dhi - dlo) / drawn);
        check((hi - lo) / mean < 0.4f * (dhi - dlo) / drawn, what, (hi - lo) / mean);
    }
    Y0 = 0, Y1 = H;
    // a flash over a lamp that is known to blink: all of it at once, and gone at once
    frame(none, 1);
    int n = 0;
    for (; n < 200; n++) frame(light(320, 160, 0.7f, V, n), K, n);
    Img in = light(240, 80, 160, 200, n);
    frame(in, K, n++);
    check(away(shown, in) < 0.05f, "a flash over such a lamp isn't late", away(shown, in));
    for (int i = 0; i < 3; i++, n++) frame(light(240, 80, 160, 200, n), K, n);
    frame(none, K, n);
    check(away(shown, none) < 0.05f, "and leaves nothing behind", away(shown, none));
    Y0 = 16, Y1 = 64;
    // lights that are there, and are switched on and off, now and then or all the time
    for (float size : {1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 96.0f}) for (int every : {60, 5}) {
        if (every == 5 && size < 12) continue;  // (as small as what the jitter hits and misses: averaged too)
        frame(none, 1);
        float worst = 0;
        for (int f = 0; f < 240; f++) {
            in = f / every % 2 ? none : light(240.4f, 120.6f, size, 80, f);
            frame(in, K, f);
            worst = max(worst, away(shown, in));
        }
        snprintf(what, sizeof what, "a light of %.0f pixels, %d frames on and off, looks as drawn", size, every);
        check(worst < 0.02f, what, worst);
    }
    // one that moves by itself: as drawn, no trail
    for (float size : {1.0f, 4.0f, 8.0f, 16.0f}) for (float by : {0.3f, 1.0f, 2.0f, 5.0f}) {
        frame(none, 1);
        float worst = 0;
        for (int f = 0; f < 100; f++) {
            in = light(40 + by * f, 160.3f, size, 80, f);
            frame(in, K, f);
            worst = max(worst, away(shown, in));
        }
        snprintf(what, sizeof what, "a light of %.0f pixels moving %.1f a frame looks as drawn", size, by);
        check(worst < 0.02f, what, worst);
    }
    Y0 = 0, Y1 = H;
    // a wall of bright and dark blocks: nothing on it blinks
    frame(none, 1);
    int taken = 0;
    for (int f = 0; f < 120; f++) {
        in = none;
        for (int y = 0; y < H * 4; y++) for (int x = 0; x < W * 4; x++) {
            const unsigned a = (unsigned)max(0, x - jx(f) + 0.5f) / 7, b = (unsigned)max(0, y - jy(f) + 0.5f) / 5;
            in.p[(size_t)(y / 4 * W + x / 4)] += mk_vec4((a * 2654435761u ^ b * 2246822519u) >> 16 & 7) / 16;
        }
        frame(in, K, f);
    }
    for (auto &q : hist.p) taken += fabsf(q.w) > 0.5f;
    check(taken < W * H / 50, "a still wall of blocks stays as drawn: pixels taken for blinking", taken);
    // the camera turns past a light that is always drawn: the average goes along with it, the jitter taken out
    frame(light(80, 160, 8, 500, 0), 1);
    float off = 0;
    for (int f = 1; f <= 100; f++) {
        const float x = 80 + 4 * f;
        frame(light(x, 160, 8, 500, f), K, f, 4);
        float m = 0, at = 0;
        for (int a = (int)x / 4 - 6; a < (int)x / 4 + 8; a++) { float v = hist.at(a, 40).x - BACK; m += v, at += v * (a + 0.5f); }
        off = max(off, fabsf(at / m - (x + 4) / 4));
    }
    check(off < 0.2f, "a turning camera: the average stays on the light", off);
    check(fabsf(glow(hist, 60, 40, 30)) < 5, "and leaves nothing behind", glow(hist, 60, 40, 30));
    // values that never leave by themselves
    for (float v : {NAN, INFINITY}) for (int c = 0; c < 4; c += 3) {
        frame(light(320, 160, 8, 500, 0), 1);
        hist.p[40 * W + 80][c] = hist.p[10 * W + 10][c] = v;
        for (int f = 0; f < 3; f++) frame(light(320, 160, 8, 500, f), K, f);
        float s = 0;
        for (auto &q : hist.p) s += q.x + q.w;
        for (auto &q : shown.p) s += q.x;
        check(std::isfinite(s) && away(shown, light(320, 160, 8, 500, 2)) < 0.02f, "a broken value doesn't stay", s / (W * H));
    }
    return bad != 0;
}
'''


def main():
    cxx = next((c for c in (os.environ.get('CXX'), 'clang++') if c and 'clang' in c and shutil.which(c.split()[-1])), None)
    if not cxx:
        print('test_bloom_steady: skipped (needs clang++)')
        return 1 if os.environ.get('CI') else 0
    with tempfile.TemporaryDirectory() as d:
        src, exe = os.path.join(d, 'bloom.cpp'), os.path.join(d, 'bloom')
        with open(src, 'w', encoding='utf-8', newline='\n') as f:
            f.write(CPP.replace('@SHADER@', shader()))
        subprocess.run(cxx.split() + ['-std=c++17', '-O2', '-Wno-everything', src, '-o', exe], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
        good = compiles(d) and not r.returncode
    print(r.stdout, end='')
    print('test_bloom_steady:', 'passed' if good else 'FAILED')
    return 0 if good else 1


if __name__ == '__main__':
    sys.exit(main())
