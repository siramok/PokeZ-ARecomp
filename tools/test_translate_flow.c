// Control flow test for the Maxwell shader translator (runtime/nvn/maxwell/translate.c): are a shader's branches, written
// as nested blocks (nest_emit), as straight-line code or as the state machine, still the program they came from?
//
// Random programs of the shapes a compiler writes (if, if / else by branches and by SSY / SYNC, loops with BRK, `continue`
// and a test at either end, early EXIT) and of ones it rarely does (a branch out of several blocks at once). Each one is
// run here, instruction by instruction, for a few inputs. Its fragment GLSL's main() goes into a C++ file as a function,
// and that gets the same inputs. The registers have to agree. tools/test_translate_flow.sh does it for both settings of
// LARECOMP_SHADER_FLAT.
//
// usage: test_translate_flow <out.cpp> [programs] [seed]
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../runtime/nvn/maxwell/shader.h"

enum { MAX_OPS = 900, INPUTS = 12, STEPS = 3000 };
typedef enum { ADD, SHL1, MOVI, SETLT, BRA, SSY, SYNC, PBK, BRK, EXIT } Kind;
typedef struct { Kind k; int guard; bool neg; int d, a; uint32_t imm; int label; } Op;  // guard < 0: none; SETLT: p<d> = r<a> < imm
static Op ops[MAX_OPS];
static int nops, labels[MAX_OPS], nlabels;
static uint32_t rs;
static uint32_t rnd(uint32_t n) { rs ^= rs << 13, rs ^= rs >> 17, rs ^= rs << 5; return (rs >> 8) % n; }

static Op *op(Kind k) {
    if (nops >= MAX_OPS - 1) return &ops[MAX_OPS - 1];
    ops[nops] = (Op){.k = k, .guard = -1};
    return &ops[nops++];
}
static int new_label(void) { return nlabels++; }
static void place(int l) { labels[l] = nops; }
static void jump(Kind k, int guard, bool neg, int label) { Op *o = op(k); o->guard = guard, o->neg = neg, o->label = label; }
static void work(void) {  // (r0..r3: what ran, and in which order)
    const int r = (int)rnd(4);
    Op *o = op(SHL1); o->d = r, o->a = r;
    o = op(ADD); o->d = r, o->a = rnd(3) ? r : (int)rnd(4), o->imm = 1 + rnd(1000);
}
static int cond(void) {  // -> a predicate from an input (r4..r7: 0..15)
    const int p = (int)rnd(3);
    Op *o = op(SETLT); o->d = p, o->a = 4 + (int)rnd(4), o->imm = 1 + rnd(15);
    return p;
}
typedef struct { int end[8], n; int brk; int next; } Around;  // the ends of the blocks around; the innermost loop's PBK, `continue`
static void block(int depth, Around ar) {
    for (int i = 0, n = 1 + (int)rnd(3); i < n && nops < 160; i++) {
        const uint32_t what = depth >= 4 ? rnd(3) : rnd(13);
        Around in = ar;
        const int end = new_label();
        if (in.n < 8) in.end[in.n++] = end;
        switch (what) {
        case 0: case 1: work(); break;
        case 2: {  // away: out of blocks, on with the loop, out of it, the shader's end
            const int p = cond(), how = (int)rnd(6);
            if (how == 0) op(EXIT)->guard = p;
            else if (how == 1 && ar.brk) jump(BRK, p, rnd(2), 0);
            else if (how == 2 && ar.next >= 0) jump(BRA, p, rnd(2), ar.next);
            else if (ar.n) jump(BRA, p, rnd(2), ar.end[rnd((uint32_t)ar.n)]);
            break;
        }
        case 3: case 4: case 5: {  // if
            const int p = cond();
            jump(BRA, p, rnd(2), end);
            block(depth + 1, in);
            break;
        }
        case 6: case 7: {  // if / else by branches
            const int p = cond(), other = new_label();
            jump(BRA, p, rnd(2), other);
            block(depth + 1, in);
            jump(BRA, -1, false, end);
            place(other);
            block(depth + 1, in);
            break;
        }
        case 8: case 9: {  // if / else by SSY / SYNC (a branch out of it would leave its entry on the stack: none)
            const int p = cond(), other = new_label();
            jump(SSY, -1, false, end);
            jump(BRA, p, rnd(2), other);
            block(depth + 1, (Around){.next = -1});
            op(SYNC);
            place(other);
            block(depth + 1, (Around){.next = -1});
            op(SYNC);
            break;
        }
        default: {  // a loop: counted (r8 + depth), left by its test, a BRK or a branch
            const int c = 8 + depth, head = new_label(), next = new_label(), p = 3 + depth % 3;
            const bool pbk = what == 10, top = what == 11;
            Op *o = op(MOVI); o->d = c, o->imm = 0;
            if (pbk) jump(PBK, -1, false, end);
            place(head);
            if (top) { o = op(SETLT); o->d = p, o->a = c, o->imm = 1 + rnd(3); jump(BRA, p, true, end); }
            // (a PBK's own entry goes with BRK alone: no branch past its end from inside)
            Around body = {.brk = pbk, .next = next};
            if (!pbk) body = in, body.next = next, body.brk = 0;
            block(depth + 1, body);
            place(next);
            o = op(ADD); o->d = c, o->a = c, o->imm = 1;
            if (top) jump(BRA, -1, false, head);
            else {
                o = op(SETLT); o->d = p, o->a = c, o->imm = 1 + rnd(3);
                jump(BRA, p, false, head);
                if (pbk) op(BRK);
            }
        }
        }
        place(end);
        work();
    }
}

static size_t word_of(int i) { return (size_t)(i + i / 3 + 1); }  // (a scheduling word before every three)
static size_t encode(uint64_t *w) {
    memset(w, 0, 8 * (MAX_OPS * 2));
    for (int i = 0; i < nops; i++) {
        const Op *o = &ops[i];
        const uint64_t g = (uint64_t)(o->guard < 0 ? 7 : o->guard | (o->neg ? 8 : 0)) << 16, d = (uint64_t)o->d, a = (uint64_t)o->a << 8;
        uint64_t rel = 0;
        if (o->k == BRA || o->k == SSY || o->k == PBK)
            rel = (uint64_t)(((int64_t)word_of(labels[o->label]) - (int64_t)word_of(i) - 1) * 8 & 0xFFFFFF) << 20;
        uint64_t x = 0;
        switch (o->k) {
        case ADD: x = 0x1c00000000000000ull | g | d | a | (uint64_t)o->imm << 20; break;
        case SHL1: x = 0x3848000000000000ull | g | d | a | 1ull << 20; break;
        case MOVI: x = 0x0100000000000000ull | g | d | 0xFull << 12 | (uint64_t)o->imm << 20; break;
        case SETLT: x = 0x3660000000000000ull | g | 1ull << 49 | 7ull << 39 | d << 3 | 7 | a | (uint64_t)o->imm << 20; break;
        case BRA: x = 0xe24000000000000full | g | rel; break;
        case SSY: x = 0xe290000000000000ull | rel; break;
        case PBK: x = 0xe2a0000000000000ull | rel; break;
        case SYNC: x = 0xf0f800000000000full | g; break;
        case BRK: x = 0xe34000000000000full | g; break;
        case EXIT: x = 0xe30000000000000full | g; break;
        }
        w[word_of(i)] = x;
    }
    size_t n = word_of(nops - 1) + 1;
    while (n % 4) w[n++] = 0x50b0000000070f00ull;  // (NOP)
    return n;
}

// the program as it is: false, it ran too long
static bool run(uint32_t r[16]) {
    bool p[8] = {[7] = true};
    int ssy[64], pbk[64], ns = 0, np = 0;
    for (int pc = 0, steps = 0; pc < nops; steps++) {
        if (steps > STEPS || ns > 60 || np > 60) return false;
        const Op *o = &ops[pc++];
        if (o->guard >= 0 && p[o->guard] == o->neg) continue;
        switch (o->k) {
        case ADD: r[o->d] = r[o->a] + o->imm; break;
        case SHL1: r[o->d] = r[o->a] << 1; break;
        case MOVI: r[o->d] = o->imm; break;
        case SETLT: p[o->d] = r[o->a] < o->imm; break;
        case BRA: pc = labels[o->label]; break;
        case SSY: ssy[ns++] = labels[o->label]; break;
        case PBK: pbk[np++] = labels[o->label]; break;
        case SYNC: pc = ssy[--ns]; break;
        case BRK: pc = pbk[--np]; break;
        case EXIT: return true;
        }
    }
    return true;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <out.cpp> [programs] [seed]\n", argv[0]); return 2; }
    const int count = argc > 2 ? atoi(argv[2]) : 1500;
    const uint32_t seed = argc > 3 ? (uint32_t)atoi(argv[3]) : 1;
    FILE *f = fopen(argv[1], "w");
    if (!f) { perror(argv[1]); return 2; }
    fprintf(f, "#include <stdint.h>\n#include <stdio.h>\ntypedef uint32_t uint;\nstatic int fails;\n"
               "static void check(int program, const uint *in, const uint *got, const uint *want) {\n"
               "  for (int i = 0; i < 4; i++) if (got[i] != want[i]) {\n"
               "    if (fails++ < 10) printf(\"program %%d (%%u %%u %%u %%u): r%%d = %%u, not %%u\\n\", program, in[0], in[1], in[2], in[3], i, got[i], want[i]);\n"
               "    return; }\n}\n");
    static uint64_t words[MAX_OPS * 2 + 16];
    int machine = 0, loops = 0, written = 0, bad = 0;
    for (int n = 0; n < count; n++) {
        rs = (seed * 1000003u + (uint32_t)n) * 2654435761u | 1;
        for (int i = 0; i < 8; i++) rnd(2);
        nops = nlabels = 0;
        for (int r = 0; r < 4; r++) { Op *o = op(ADD); o->d = r, o->a = 4 + r, o->imm = 1; }  // (every input and output is used)
        block(0, (Around){.next = -1});
        block(0, (Around){.next = -1});
        op(EXIT);
        uint32_t in[INPUTS][4], out[INPUTS][4];
        bool ok = nops < MAX_OPS - 1;
        for (int k = 0; k < INPUTS && ok; k++) {
            uint32_t r[16] = {0};
            for (int i = 0; i < 4; i++) in[k][i] = r[4 + i] = rnd(16);
            ok = run(r);
            memcpy(out[k], r, sizeof out[k]);
        }
        if (!ok) continue;
        static uint8_t buf[0x80 + sizeof words];
        memset(buf, 0, 0x80);
        buf[0x30 + 0x48] = 0xF;  // (colour 0: r0..r3)
        const size_t nw = encode(words);
        memcpy(buf + 0x80, words, nw * 8);
        ShaderKey key = {0};
        key.glsl = 1;
        ShaderInfo *s = maxwell_translate(buf, 0x80 + nw * 8, STAGE_FRAGMENT, &key);
        char *b = s->msl ? strstr(s->msl, "void main() {\n") : NULL, *e = b ? strstr(b, "  c0[0] = ") : NULL;
        if (!e) { printf("program %d: %s\n", n, s->msl ? "unexpected layout" : s->error); bad++; maxwell_free(s); continue; }
        *e = 0;
        machine += strstr(b, "switch (pc)") != NULL, loops += strstr(b, "for (uint g_") != NULL, written++;
        fprintf(f, "static void p%d(const uint *in, uint *out) {\n", n);
        for (char *l = strchr(b, '\n') + 1, *nl; *l; l = nl) {
            int r = -1, used = 0;
            nl = strchr(l, '\n'), nl = nl ? nl + 1 : l + strlen(l);
            if (sscanf(l, "  uint r%d = 0u;%n", &r, &used) == 1 && used && r >= 4 && r < 8) fprintf(f, "  uint r%d = in[%d];\n", r, r - 4);
            else fwrite(l, 1, (size_t)(nl - l), f);
        }
        fprintf(f, "  out[0] = r0, out[1] = r1, out[2] = r2, out[3] = r3;\n}\nstatic void t%d() {\n  static const uint v[%d][8] = {", n, INPUTS);
        for (int k = 0; k < INPUTS; k++)
            fprintf(f, "{%uu,%uu,%uu,%uu,%uu,%uu,%uu,%uu},", in[k][0], in[k][1], in[k][2], in[k][3], out[k][0], out[k][1], out[k][2], out[k][3]);
        fprintf(f, "};\n  for (auto &x : v) { uint got[4]; p%d(x, got); check(%d, x, got, x + 4); }\n}\nstatic const int d%d = (t%d(), 0);\n", n, n, n, n);
        maxwell_free(s);
    }
    fprintf(f, "int main() { printf(\"%d programs run, %%d wrong\\n\", fails); return fails != 0; }\n", written);
    fclose(f);
    printf("%d programs, %d as the state machine, %d with loops as loops, %d not translated\n", written, machine, loops, bad);
    return bad != 0;
}
