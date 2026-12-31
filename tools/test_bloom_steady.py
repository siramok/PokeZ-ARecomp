#!/usr/bin/env python3
"""The bloom's first image averaged over the frames (bloom_steady.frag in runtime/nvn/vulkan/shaders.c). No game files, no GPU.

The shader's own text is compiled as C++ (clang's vectors have GLSL's swizzles). Checked: the glow of a lamp the jitter
draws in one frame and misses in the next stays, at its average; a flash over a wider area shows at once, all of it; with
the camera turning, a lamp's glow goes along and leaves nothing behind; a broken value in the history doesn't stay.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = open(os.path.join(HERE, '..', 'runtime', 'nvn', 'vulkan', 'shaders.c'), encoding='utf-8').read()


def shader():
    at = SRC.index('if (!strcmp(name, "bloom_steady.frag"))')
    text = ''
    for line in SRC[at:SRC.index('";\n    }', at) + 2].split('\n'):
        m = re.match(r'\s*(?:return )?"((?:[^"\\]|\\.)*)"', line)
        if m:
            text += m.group(1).replace('\\n', '\n')
    text = '\n'.join(x for x in text.split('\n') if not x.startswith(('#version', 'layout(')))
    text = re.sub(r'(?<![\w.])(\d+\.\d*(?:e-?\d+)?|\d+e-?\d+)(?![\w.])', r'\1f', text)
    return re.sub(r'\b(i?vec[234])\(', r'mk_\1(', text).replace('void main()', 'void frag()')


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
static ivec2 mk_ivec2(vec2 a) { return (ivec2){(int)a.x, (int)a.y}; }
static float max(float a, float b) { return b > a ? b : a; }
static float min(float a, float b) { return b < a ? b : a; }
static float clamp(float x, float a, float b) { return min(max(x, a), b); }
static vec2 clamp(vec2 x, vec2 a, vec2 b) { return mk_vec2(clamp(x.x, a.x, b.x), clamp(x.y, a.y, b.y)); }
static float mix(float a, float b, float k) { return a * (1 - k) + b * k; }
static vec4 mix(vec4 a, vec4 b, float k) { return a * (1 - k) + b * k; }
static float smoothstep(float a, float b, float x) { x = clamp((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }
static float dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
using std::abs;
static int lessThan(vec2 a, vec2 b) { return (a.x < b.x) | (a.y < b.y) << 1; }
static int greaterThan(vec2 a, vec2 b) { return lessThan(b, a); }
static int bits(vec4 a, vec4 b, bool eq) { int r = 0; for (int i = 0; i < 4; i++) r |= (eq ? a[i] >= b[i] : a[i] < b[i]) << i; return r; }
static int greaterThanEqual(vec4 a, vec4 b) { return bits(a, b, true); }
static int lessThan(vec4 a, vec4 b) { return bits(a, b, false); }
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
static Img hist(W, H), depth(640, 360);
static int bad;
static void check(bool ok, const char *what, float got) { printf("%s %s (%.3f)\n", ok ? "ok  " : "FAIL", what, got); bad += !ok; }
static float sum(const Img &i, int x0, int y0, int x1, int y1) { float s = 0; for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) s += i.at(x, y).x; return s; }
// A frame: now averaged into hist. shift: how far the camera's turn moved the picture, in its pixels
static void frame(const Img &in, float share, float shift = 0) {
    Img out(W, H);
    now = &in, old = &hist, dep = &depth;
    for (int i = 0; i < 4; i++) { p.to_prev.c[i] = mk_vec4(0); p.to_prev.c[i][i] = 1; }
    p.to_prev.c[3].x = -2 * shift / W;
    p.n = mk_vec4(W, H, 0, 0), p.k = mk_vec4(share, 640, 360, 0);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { gl_FragCoord = mk_vec4(x + 0.5f, y + 0.5f, 0, 1); frag(); out.p[(size_t)(y * W + x)] = o; }
    hist = out;
}
static Img dot_at(int x, int y, int size, float v) {
    Img i(W, H);
    for (auto &q : i.p) q = mk_vec4(0.05f);
    for (int b = 0; b < size; b++) for (int a = 0; a < size; a++) i.p[(size_t)((y + b) * W + x + a)] = mk_vec4(v);
    return i;
}
int main() {
    const Img none = dot_at(0, 0, 0, 0), lamp = dot_at(80, 40, 1, 500);
    frame(none, 1);
    // drawn in about 6 frames of 10, on an uneven beat
    float lo = 1e9f, hi = 0, mean = 0;
    for (int f = 0; f < 400; f++) {
        frame(fmodf(f * 0.618034f, 1) < 0.6f ? lamp : none, 0.08f);
        if (f < 100) continue;
        float s = sum(hist, 70, 30, 91, 51) - 21 * 21 * 0.05f;
        lo = min(lo, s), hi = max(hi, s), mean += s / 300 / 500;
    }
    check(fabsf(mean - 0.6f) < 0.03f, "a lamp drawn in 6 frames of 10 glows at 60 %", mean);
    check(hi / lo < 1.3f, "and hardly changes from frame to frame", hi / lo);  // (as drawn: from nothing to all of it)
    // a flash
    frame(none, 1);
    const Img flash = dot_at(60, 30, 24, 80);
    frame(flash, 0.08f);
    check(sum(hist, 60, 30, 84, 54) > 0.98f * sum(flash, 60, 30, 84, 54), "a flash is there in its first frame", sum(hist, 60, 30, 84, 54) / sum(flash, 60, 30, 84, 54));
    frame(none, 0.08f);
const float left = (sum(hist, 56, 26, 88, 58) - sum(none, 56, 26, 88, 58)) / sum(flash, 60, 30, 84, 54);
    check(fabsf(left) < 0.01f, "and gone in the frame after it", left);
    // the camera turns: the lamp crosses the picture, two pixels a frame
    frame(dot_at(20, 40, 1, 500), 1);
    for (int f = 1; f <= 40; f++) frame(dot_at(20 + 2 * f, 40, 1, 500), 0.08f, 2);
    float on = hist.at(100, 40).x, behind = sum(hist, 0, 30, 96, 51) - 96 * 21 * 0.05f;
    check(on > 490, "a turning camera: the lamp's glow goes along", on);
    check(fabsf(behind) < 5, "and leaves nothing behind", behind);
    // values that never leave by themselves
    for (float v : {NAN, INFINITY, -1.0f}) {
        frame(lamp, 1);
        hist.p[40 * W + 80] = hist.p[10 * W + 10] = mk_vec4(v);
        for (int f = 0; f < 3; f++) frame(lamp, 0.08f);
        float s = 0;
        for (auto &q : hist.p) s += q.x;
        check(std::isfinite(s) && fabsf(hist.at(80, 40).x - 500) < 5 && hist.at(10, 10).x >= 0, "a broken value doesn't stay", hist.at(80, 40).x);
    }
    // nothing changes where nothing changes
    frame(lamp, 1);
    for (int f = 0; f < 50; f++) frame(lamp, 0.08f);
    float d = 0;
    for (size_t i = 0; i < hist.p.size(); i++) d = max(d, fabsf(hist.p[i].x - lamp.p[i].x));
    check(d < 0.01f, "a picture that stands still stays as it is", d);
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
    print(r.stdout, end='')
    print('test_bloom_steady:', 'FAILED' if r.returncode else 'passed')
    return 1 if r.returncode else 0


if __name__ == '__main__':
    sys.exit(main())
