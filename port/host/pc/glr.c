/* The PC and Android renderer: the recorder's frame (host/port/gxmrec.c's calls, what the Vita's gxm.c gives the GXM)
 * drawn with OpenGL 3.3 core or GLES 3.0.
 *
 * It does what host/vita/gxm.c does, call for call, with these differences:
 *   - nothing is flipped: a target's row 0 is the GS's top row (GL's bottom), as its textures' row 0 is; only the
 *     present turns the picture over.  So KH1_NAT_CULL_CCW (kept: cross >= 0 in y-down pixels) is GL's own CCW;
 *   - indexed textures are looked up through their palette on the CPU and kept as RGBA8 (a texture and its palette's
 *     hash make an entry), so the GL filters colours and not indices;
 *   - a shader that reads its own target (shadergen.h's fetch), DATE's set-up, and a draw that samples the target it
 *     draws to read a copy of it, made just before the draw (a fetch draw of a few primitives is split, as its
 *     primitives may overlap);
 *   - uploads into a target (GS memory's words landing in its pages) are gathered into a picture of the target at the
 *     GS's size and drawn with a mask, so a target may be larger than the GS's (kh1_render_scale). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glapi.h"
#include "common.h"
#include "gsmem.h"
#include "platform/blend.h"
#include "platform/gxmrec.h"
#include "platform/natdraw.h"
#include "platform/palcache.h"
#include "platform/shadergen.h"
#include "platform/texcache.h"
#include "platform/texfmt.h"
#include "cg2glsl.h"
#include "glr.h"

#ifndef KH1_WASM
#define X(n) __typeof__(gl##n) *q##n;
KH1_GL_LIST(X)
#undef X
#endif

const u32 *kh1_pipes_frame_texels(s32 slot);
const u32 *kh1_pipes_frame_pal(s32 slot);
extern f32 kh1_render_scale;

u32 kh1_glr_frames, kh1_glr_draws, kh1_glr_skipped, kh1_glr_programs;
char kh1_glr_why[256];
static int ready, es, clip01;
static u32 max_w, max_h;

static void skip(const char *fmt, ...) {
    char b[256];
    va_list v;
    va_start(v, fmt);
    vsnprintf(b, sizeof b, fmt, v);
    va_end(v);
    kh1_glr_skipped++;
    if (strcmp(b, kh1_glr_why)) {
        static u32 said;
        strcpy(kh1_glr_why, b);
        if (said++ < 64) kh1_pc_log("kh1-gl: frame %u: not drawn: %s\n", kh1_glr_frames, b);
    }
}

/* ---- targets ---- */
typedef struct {
    GLuint tex;
    u32 w, h;
    u8 rt, drawn, pend;
    f32 sc;           /* its pixels a GS pixel */
    u32 fbp, fbw;
} Target;
typedef struct { GLuint tex; u32 w, h; } Depth;
static Target tgt[KH1_CMD_TARGETS];
static Depth depth[3];
static GLuint fbo[KH1_CMD_TARGETS][3], read_fbo;
static u32 fbo_ok[KH1_CMD_TARGETS]; /* bit d: fbo[i][d] holds the textures as they are now */
static s32 display = -1;
static GLuint scratch;              /* a copy of a target */
static u32 scratch_w, scratch_h;
static GLuint shown;                /* the last whole picture */
static u32 shown_w, shown_h;

static void tex_params(GLenum f) {
    qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)f);
    qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)f);
    qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
}
static void rgba(GLuint *t, u32 w, u32 h, const void *px) {
    if (!*t) qGenTextures(1, t);
    qActiveTexture(GL_TEXTURE2);
    qBindTexture(GL_TEXTURE_2D, *t);
    qTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)w, (GLsizei)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    tex_params(GL_NEAREST);
}
static Target *target(u32 i, u32 rt, u32 w, u32 h) {
    Target *t;
    void *z;
    if (i >= KH1_CMD_TARGETS || !w || !h || w > max_w || h > max_h) return 0;
    t = &tgt[i];
    if (t->tex && t->w == w && t->h == h) return t;
    z = calloc(w * h, 4);
    rgba(&t->tex, w, h, z);
    free(z);
    t->w = w;
    t->h = h;
    t->rt = (u8)rt;
    t->drawn = t->pend = 0;
    fbo_ok[i] = 0;
    return t;
}
static int bind_target(u32 i, u32 d, u32 w, u32 h) {
    Depth *z = &depth[d];
    if (!z->tex || z->w < w || z->h < h) {
        u32 j;
        z->w = z->w > w ? z->w : w;
        z->h = z->h > h ? z->h : h;
        if (z->tex) qDeleteTextures(1, &z->tex);
        qGenTextures(1, &z->tex);
        qActiveTexture(GL_TEXTURE2);
        qBindTexture(GL_TEXTURE_2D, z->tex);
        qTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH32F_STENCIL8, (GLsizei)z->w, (GLsizei)z->h, 0, GL_DEPTH_STENCIL,
                    GL_FLOAT_32_UNSIGNED_INT_24_8_REV, 0);
        tex_params(GL_NEAREST);
        for (j = 0; j < KH1_CMD_TARGETS; j++) fbo_ok[j] &= ~(1u << d);
    }
    if (!fbo[i][d]) qGenFramebuffers(1, &fbo[i][d]);
    qBindFramebuffer(GL_FRAMEBUFFER, fbo[i][d]);
    if (!(fbo_ok[i] >> d & 1)) {
        GLenum s;
        qFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tgt[i].tex, 0);
        qFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, z->tex, 0);
        s = qCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (s != GL_FRAMEBUFFER_COMPLETE) {
            skip("target %u %u x %u, depth %u: framebuffer 0x%x", i, w, h, d, s);
            return 0;
        }
        fbo_ok[i] |= 1u << d;
    }
    return 1;
}
static void read_from(GLuint tex) {
    if (!read_fbo) qGenFramebuffers(1, &read_fbo);
    qBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    qFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
}
/* (x0, y0) - (x1, y1) of a target into the scratch texture at the same place */
static void copy_target(const Target *t, s32 x0, s32 y0, s32 x1, s32 y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (s32)t->w) x1 = (s32)t->w;
    if (y1 > (s32)t->h) y1 = (s32)t->h;
    if (!scratch || scratch_w != t->w || scratch_h != t->h) {
        scratch_w = t->w;
        scratch_h = t->h;
        rgba(&scratch, scratch_w, scratch_h, 0);
    }
    if (x1 <= x0 || y1 <= y0) return;
    read_from(t->tex);
    qActiveTexture(GL_TEXTURE2);
    qBindTexture(GL_TEXTURE_2D, scratch);
    qCopyTexSubImage2D(GL_TEXTURE_2D, 0, x0, y0, x0, y0, x1 - x0, y1 - y0);
}

/* ---- programs ---- */
static GLuint compile(GLenum kind, const char *head, const char *text) {
    GLuint s = qCreateShader(kind);
    const char *src[2] = { head, text };
    GLint ok = 0;
    qShaderSource(s, 2, src, 0);
    qCompileShader(s);
    qGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char b[1024] = "";
        qGetShaderInfoLog(s, sizeof b, 0, b);
        kh1_pc_log("kh1-gl: a shader does not compile:\n%s\n%s%s\n", b, head, text);
        qDeleteShader(s);
        return 0;
    }
    return s;
}
static GLuint link(GLuint v, GLuint f, const char *what) {
    GLuint p = qCreateProgram();
    GLint ok = 0;
    qAttachShader(p, v);
    qAttachShader(p, f);
    (void)what;
    return qLinkProgram(p), qGetProgramiv(p, GL_LINK_STATUS, &ok), ok ? p : 0;
}

typedef struct {
    KH1ShaderKey key;
    u32 vi;
    GLuint id;
    GLint u_xf, u[4], gltex;
    u8 made, bad;
} Prog;
#define PROGS 4096 /* a power of two; the table kept under 3/4 full */
static Prog prog[PROGS];
static u32 nprog;
static GLuint vshader[KH1_VERT_VARIANTS], vao[KH1_VERT_VARIANTS];
static GLuint cur_prog;

static GLuint vertex_shader(u32 vi) {
    static char cg[KH1_SHADER_TEXT * 2], gl[KH1_SHADER_TEXT * 4];
    if (!vshader[vi]) {
        if (!kh1_shader_vert_cg(vi, cg, sizeof cg) || !kh1_cg2glsl(cg, 0, es, clip01, gl, sizeof gl)) return 0;
        vshader[vi] = compile(GL_VERTEX_SHADER, "", gl);
    }
    return vshader[vi];
}
static Prog *program(const KH1ShaderKey *k, u32 vi) {
    static char cg[KH1_SHADER_TEXT * 2], gl[KH1_SHADER_TEXT * 4];
    static Prog *last;
    static const char *const un[4] = { "u_a", "u_b", "u_r", "u_c" };
    KH1VtxAttr at[KH1_VTX_ATTRS];
    Prog *p;
    GLuint v, f;
    GLint ok = 0;
    u32 i, n;
    if (last && last->vi == vi && !memcmp(&last->key, k, sizeof *k)) return last->bad ? 0 : last;
    for (i = 0, n = vi * 2654435761u; i < sizeof *k; i++) n = (n ^ ((const u8 *)k)[i]) * 16777619u;
    for (n ^= n >> 15;; n++) {
        p = &prog[n & (PROGS - 1)];
        if (!p->made) break;
        if (p->vi == vi && !memcmp(&p->key, k, sizeof *k)) return (last = p)->bad ? 0 : last;
    }
    if (nprog >= PROGS / 4 * 3) return 0;
    nprog++;
    last = p;
    p->made = 1;
    p->key = *k;
    p->vi = vi;
    p->bad = 1;
    if (vi >= KH1_VERT_VARIANTS || !(v = vertex_shader(vi))) return 0;
    if (!kh1_shader_frag_cg(k, cg, sizeof cg) || !kh1_cg2glsl(cg, 1, es, clip01, gl, sizeof gl)) return 0;
    if (!(f = compile(GL_FRAGMENT_SHADER, "", gl))) return 0;
    p->id = qCreateProgram();
    qAttachShader(p->id, v);
    qAttachShader(p->id, f);
    n = kh1_vertex_attrs(vi, at);
    for (i = 0; i < n; i++) qBindAttribLocation(p->id, i, at[i].name);
    qLinkProgram(p->id);
    qDeleteShader(f);
    qGetProgramiv(p->id, GL_LINK_STATUS, &ok);
    if (!ok) {
        char b[1024] = "";
        qGetProgramInfoLog(p->id, sizeof b, 0, b);
        kh1_pc_log("kh1-gl: vertex variant %u (%s) and a fragment shader do not link: %s\n%s\n", vi, kh1_vertkey_str(vi), b, gl);
        return 0;
    }
    qUseProgram(p->id);
    cur_prog = p->id;
    p->u_xf = qGetUniformLocation(p->id, "u_xf");
    for (i = 0; i < 4; i++) p->u[i] = qGetUniformLocation(p->id, un[i]);
    p->gltex = qGetUniformLocation(p->id, "u_gltex");
    qUniform1i(qGetUniformLocation(p->id, "tex"), 0);
    qUniform1i(qGetUniformLocation(p->id, "kh1_dst"), 1);
    i = qGetUniformBlockIndex(p->id, "KH1Mats");
    if (i != GL_INVALID_INDEX) qUniformBlockBinding(p->id, i, 0);
    kh1_glr_programs++;
    p->bad = 0;
    return p;
}
int kh1_glr_program_ok(const KH1ShaderKey *k, u32 vi);
int kh1_glr_program_ok(const KH1ShaderKey *k, u32 vi) { return program(k, vi) != 0; } /* the test's */

static void use(GLuint id) {
    if (cur_prog != id) qUseProgram(cur_prog = id);
}

/* ---- buffers ---- */
static GLuint vb_ring, vb_loose, ib_loose, ub_mats;
static GLint ub_align = 256;
static void attribs(u32 vi, GLuint buf, u32 base) { /* the variant's vertex array, its stream buf from base */
    KH1VtxAttr at[KH1_VTX_ATTRS];
    u32 i, n = kh1_vertex_attrs(vi, at), st = kh1_vertex_stride(vi);
    if (!vao[vi]) {
        qGenVertexArrays(1, &vao[vi]);
        qBindVertexArray(vao[vi]);
        for (i = 0; i < n; i++) qEnableVertexAttribArray(i);
    } else
        qBindVertexArray(vao[vi]);
    qBindBuffer(GL_ARRAY_BUFFER, buf);
    for (i = 0; i < n; i++)
        qVertexAttribPointer(i, at[i].count, at[i].format == KH1_VFMT_U8N ? GL_UNSIGNED_BYTE : GL_FLOAT,
                             at[i].format == KH1_VFMT_U8N, (GLsizei)st, (const void *)(size_t)(base + at[i].offset));
}

/* ---- textures ---- */
typedef struct {
    u32 lo, hi, w, h, psm, fmt, ver; /* ver: a number of its own for each content */
    u8 *px;
    u32 bytes;
    u32 stamp, frame;
} TexMem;
#define LOOSE 64
static TexMem tex[KH1_TEXCACHE_SLOTS], loose[LOOSE];
static u32 tex_ver;
typedef struct { u32 c[256], hash; } Pal;
static Pal pal[KH1_PALCACHE_SLOTS], pal_rb;
static s32 pal_rb_slot = -1;

static u32 hash32(const u32 *p, u32 n, u32 h) {
    while (n--) {
        h = (h ^ *p++) * 0x9E3779B1u;
        h ^= h >> 15;
    }
    return h;
}
static void tex_dims(u32 *lo, u32 *hi, u32 *w, u32 *h) { /* (TW / TH over 10, 1024 texels: as 10, vitagl.c texclamp) */
    u32 tw = *lo >> 26 & 15, th = (*lo >> 30 | *hi << 2) & 15;
    *w = 1u << (tw > 10 ? 10 : tw);
    *h = 1u << (th > 10 ? 10 : th);
}
static int tex_fill(TexMem *m, const u32 *texels, u32 lo, u32 hi) {
    u32 w, h, psm = lo >> 20 & 63, n;
    tex_dims(&lo, &hi, &w, &h);
    n = kh1_texfmt_stride(psm, w) * h;
    if (!n) return 0;
    if (m->bytes < n) {
        free(m->px);
        m->px = malloc(n);
        m->bytes = m->px ? n : 0;
        if (!m->px) return 0;
    }
    kh1_texfmt_convert(psm, texels, w, h, m->px);
    m->lo = lo;
    m->hi = hi;
    m->w = w;
    m->h = h;
    m->psm = psm;
    m->fmt = kh1_texfmt_of(psm);
    m->ver = ++tex_ver;
    return 1;
}
/* a texture neither cache keeps: read from GS memory as the frame left it (gxm.c tex_loose) */
static TexMem *tex_loose(u32 lo, u32 hi) {
    static u32 buf[1024 * 1024];
    u32 w, h, psm = lo >> 20 & 63, stamp = kh1_gsmem_tex_stamp(lo, hi), i;
    TexMem *e = 0;
    tex_dims(&lo, &hi, &w, &h);
    for (i = 0; i < LOOSE && !e; i++)
        if (loose[i].px && loose[i].lo == lo && loose[i].hi == hi) e = &loose[i];
    if (!e)
        for (e = &loose[0], i = 1; i < LOOSE; i++)
            if (loose[i].frame < e->frame) e = &loose[i];
    if (!e->px || e->lo != lo || e->hi != hi || e->stamp != stamp) {
        if (kh1_gsmem_read_rect(psm, lo & 0x3FFF, lo >> 14 & 63, 0, 0, w, h, buf, w) || !tex_fill(e, buf, lo, hi)) return 0;
        e->stamp = stamp;
    }
    e->frame = kh1_glr_frames;
    return e;
}

/* the GL textures: a content (TexMem.ver), its palette's hash, and the sampler's axis maps (sampler.h tile) */
typedef struct { u32 ver, pal, ku, kv, used, w, h; GLuint id; } GlTex;
#define GLTEX 2048
#define GLHASH 4096
static GlTex gltex[GLTEX];
static s16 glnext[GLTEX], glhead[GLHASH];
static u32 ngltex, glclock;
static u32 gl_slot(u32 ver, u32 p, u32 ku, u32 kv) { return ((ver * 31 ^ p) * 31 ^ ku * 7 ^ kv * 13) * 0x9E3779B1u >> 20; }
static u32 axis_key(const KH1SamplerAxis *a) { return a->tile ? (u32)a->tile << 20 | (u32)a->lo << 10 | a->hi : 0; }

static GLuint gl_texture(const TexMem *m, const Pal *p, const KH1Sampler *sm) {
    static u32 px[1024 * 1024];
    static u16 mx[1024], my[1024];
    u32 idx = m->fmt == KH1_TEXFMT_P8 || m->fmt == KH1_TEXFMT_P4, ph = idx ? p->hash : 0, ku = sm ? axis_key(&sm->u) : 0,
        kv = sm ? axis_key(&sm->v) : 0, b = gl_slot(m->ver, ph, ku, kv), st = kh1_texfmt_stride(m->psm, m->w), x, y;
    s16 i, *q;
    GlTex *g;
    for (i = glhead[b]; i >= 0; i = glnext[i])
        if (gltex[i].ver == m->ver && gltex[i].pal == ph && gltex[i].ku == ku && gltex[i].kv == kv) {
            gltex[i].used = ++glclock;
            return gltex[i].id;
        }
    if (ngltex < GLTEX)
        i = (s16)ngltex++;
    else {
        for (i = 0, x = 1; x < GLTEX; x++)
            if (gltex[x].used < gltex[i].used) i = (s16)x;
        for (q = &glhead[gl_slot(gltex[i].ver, gltex[i].pal, gltex[i].ku, gltex[i].kv)]; *q != i; q = &glnext[*q]) ;
        *q = glnext[i];
    }
    g = &gltex[i];
    for (x = 0; x < m->w; x++) mx[x] = (u16)x;
    for (y = 0; y < m->h; y++) my[y] = (u16)y;
    if (ku) kh1_sampler_axis_map(&sm->u, m->w, mx);
    if (kv) kh1_sampler_axis_map(&sm->v, m->h, my);
    for (y = 0; y < m->h; y++) {
        const u8 *row = m->px + my[y] * st;
        u32 *o = px + y * m->w;
        switch (m->fmt) {
        case KH1_TEXFMT_P8: for (x = 0; x < m->w; x++) o[x] = p->c[row[mx[x]]]; break;
        case KH1_TEXFMT_P4: for (x = 0; x < m->w; x++) o[x] = p->c[row[mx[x] >> 1] >> (mx[x] & 1) * 4 & 15]; break;
        case KH1_TEXFMT_A1B5G5R5: /* each five bits over 0 .. 255: the shader's x 31 + 0.5 gives them back */
            for (x = 0; x < m->w; x++) {
                u32 v = ((const u16 *)(const void *)row)[mx[x]];
                o[x] = ((v & 31) * 255 + 15) / 31 | ((v >> 5 & 31) * 255 + 15) / 31 << 8 | ((v >> 10 & 31) * 255 + 15) / 31 << 16 |
                       (v >> 15 ? 0xFF000000u : 0);
            }
            break;
        default: for (x = 0; x < m->w; x++) o[x] = ((const u32 *)(const void *)row)[mx[x]]; break;
        }
    }
    if (g->id && g->w == m->w && g->h == m->h) {
        qActiveTexture(GL_TEXTURE2);
        qBindTexture(GL_TEXTURE_2D, g->id);
        qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)m->w, (GLsizei)m->h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    } else
        rgba(&g->id, m->w, m->h, px);
    g->w = m->w;
    g->h = m->h;
    g->ver = m->ver;
    g->pal = ph;
    g->ku = ku;
    g->kv = kv;
    g->used = ++glclock;
    glnext[i] = glhead[b];
    glhead[b] = i;
    return g->id;
}

static GLuint samplers[8];
static GLuint sampler_of(int linear, int ru, int rv) {
    u32 i = (linear != 0) | (ru != 0) << 1 | (rv != 0) << 2;
    if (!samplers[i]) {
        qGenSamplers(1, &samplers[i]);
        qSamplerParameteri(samplers[i], GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
        qSamplerParameteri(samplers[i], GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
        qSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_S, ru ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        qSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_T, rv ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    }
    return samplers[i];
}

/* ---- uploads into targets (gxm.c's pend_*: GS memory's words in a target's pages, written when it is next used) ---- */
static u64 pend_mask[KH1_CMD_TARGETS][0x4000];
static u8 pend_24[KH1_CMD_TARGETS][0x4000];
static u16 pend_list[KH1_CMD_TARGETS][0x4000];
static u32 pend_n[KH1_CMD_TARGETS];
static u8 inv_x[2048], inv_y[2048]; /* a CT32 page's word -> its pixel */
static GLuint put_prog, put_tex, put_vao, pres_prog;
static GLint put_scale, pres_rect;

static void pend_add(u32 ti, u32 key, const KH1CmdXfer *x, u32 dx, u32 dy, u32 w, u32 h) {
    Target *t = &tgt[ti];
    u32 psm = x->bb_hi >> 24 & 63, bp = x->bb_hi & 0x3FFF, bw = x->bb_hi >> 16 & 63, bwid, bhgt, sh, bx, by, xx, yy;
    if (kh1_gsmem_addr(psm, 0, 1, 0, 0) == ~0u || !w || !h) return;
    t->fbp = key >> 8 & 0xFFF;
    t->fbw = key >> 20 & 63;
    if (!t->fbw) return;
    bwid = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 || (psm & 0xF) == 2 || (psm & 0xF) == 0xA ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    sh = psm == KH1_PSMT4 ? 3 : psm == KH1_PSMT8 ? 2 : bwid == 16 ? 1 : 0;
    for (by = dy / bhgt; by <= (dy + h - 1) / bhgt; by++)
        for (bx = dx / bwid; bx <= (dx + w - 1) / bwid; bx++) {
            u32 x0 = bx * bwid, y0 = by * bhgt, b = kh1_gsmem_addr(psm, bp, bw, x0, y0) >> sh >> 6 & 0x3FFF,
                pg = ((b - t->fbp * 32) & 0x3FFF) >> 5;
            u64 m = 0;
            if (pg % t->fbw * 64 * t->sc >= t->w || pg / t->fbw * 32 * t->sc >= t->h) continue; /* outside the target */
            if (x0 >= dx && y0 >= dy && x0 + bwid <= dx + w && y0 + bhgt <= dy + h) m = ~0ull;
            else
                for (yy = y0 < dy ? dy : y0; yy < y0 + bhgt && yy < dy + h; yy++)
                    for (xx = x0 < dx ? dx : x0; xx < x0 + bwid && xx < dx + w; xx++)
                        m |= 1ull << (kh1_gsmem_addr(psm, bp, bw, xx, yy) >> sh & 63);
            if (!pend_mask[ti][b]) pend_list[ti][pend_n[ti]++] = (u16)b;
            pend_mask[ti][b] |= m;
            pend_24[ti][b] = psm == KH1_PSMCT24;
            t->pend = 1;
        }
}

/* the pending words drawn into the target; the alpha on the 0x80 scale.  The staging picture holds colour and, in rows
 * below it, which pixels are written (so the target's alpha stays free) */
static void pend_flush(u32 ti) {
    static u32 px[1024 * 2048];
    Target *t = &tgt[ti];
    u32 i, c, w, h, x1 = 0, y1 = 0, x0 = ~0u, y0 = ~0u;
    if (!t->pend) return;
    t->pend = 0;
    w = (u32)(t->w / t->sc + 0.999f);
    h = (u32)(t->h / t->sc + 0.999f);
    if (w > 1024) w = 1024;
    if (h > 1024) h = 1024;
    memset(px + w * h, 0, w * h * 4);
    for (i = 0; i < pend_n[ti]; i++) {
        u32 b = pend_list[ti][i], rel = (b - t->fbp * 32) & 0x3FFF, pg = rel >> 5, words[64], bx = pg % t->fbw * 64,
            by = pg / t->fbw * 32;
        u64 m = pend_mask[ti][b];
        pend_mask[ti][b] = 0;
        kh1_gsmem_read_block(b, words);
        for (c = 0; c < 64; c++) {
            u32 a = (rel & 31) * 64 + c, x = bx + inv_x[a], y = by + inv_y[a], v = words[c];
            if (!(m >> c & 1) || x >= w || y >= h) continue;
            px[y * w + x] = (v & 0xFFFFFF) | (pend_24[ti][b] ? 0x80u : kh1_blend_store_alpha(v >> 24)) << 24;
            px[(h + y) * w + x] = ~0u;
            if (x < x0) x0 = x;
            if (y < y0) y0 = y;
            if (x >= x1) x1 = x + 1;
            if (y >= y1) y1 = y + 1;
        }
    }
    pend_n[ti] = 0;
    if (x0 >= x1) return;
    rgba(&put_tex, w, h * 2, px);
    if (!bind_target(ti, 0, t->w, t->h)) return;
    qViewport(0, 0, (GLsizei)t->w, (GLsizei)t->h);
    qDisable(GL_BLEND);
    qDisable(GL_DEPTH_TEST);
    qDisable(GL_STENCIL_TEST);
    qDisable(GL_CULL_FACE);
    qEnable(GL_SCISSOR_TEST);
    qScissor((GLint)(x0 * t->sc), (GLint)(y0 * t->sc), (GLsizei)((x1 - x0) * t->sc + 1), (GLsizei)((y1 - y0) * t->sc + 1));
    qColorMask(1, 1, 1, 1);
    use(put_prog);
    qUniform2f(put_scale, 1.0f / t->sc, (f32)h);
    qActiveTexture(GL_TEXTURE0);
    qBindTexture(GL_TEXTURE_2D, put_tex);
    qBindSampler(0, sampler_of(0, 0, 0));
    qBindVertexArray(put_vao);
    qDrawArrays(GL_TRIANGLES, 0, 3);
    t->drawn = 1;
}

static const char full_vs[] =
    "void main() { vec2 p = vec2(float((gl_VertexID & 1) * 4 - 1), float((gl_VertexID & 2) * 2 - 1));\n"
    "gl_Position = vec4(p, 0.0, 1.0); }\n";
static const char put_fs[] =
    "uniform sampler2D tex; uniform vec2 u; out vec4 o;\n"
    "void main() { ivec2 c = ivec2(gl_FragCoord.xy * u.x);\n"
    "if (texelFetch(tex, ivec2(c.x, c.y + int(u.y)), 0).x == 0.0) discard; o = texelFetch(tex, c, 0); }\n";
/* the picture: u the rectangle it covers in window pixels (x, y from the bottom, w, h) */
static const char pres_fs[] =
    "uniform sampler2D tex; uniform vec4 u; out vec4 o;\n"
    "void main() { vec2 c = (gl_FragCoord.xy - u.xy) / u.zw; o = vec4(texture(tex, vec2(c.x, 1.0 - c.y)).rgb, 1.0); }\n";

int kh1_glr_init(void *(*getproc)(const char *name), int gles) {
    const char *head;
    GLint n = 0, v = 0;
    u32 x, y;
    GLuint vs, f;
#ifndef KH1_WASM
#define X(n) if (!(q##n = (__typeof__(q##n))getproc("gl" #n))) { kh1_pc_log("kh1-gl: no gl" #n "\n"); return -1; }
    KH1_GL_LIST(X)
#undef X
#endif
    es = gles;
    head = es ? "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n" : "#version 330 core\n";
    kh1_pc_log("kh1-gl: %s, %s\n", (const char *)qGetString(GL_VERSION), (const char *)qGetString(GL_RENDERER));
#if !defined(KH1_GLES) && !defined(KH1_WASM)
    { /* GXM's depth range as it is, with no loss of a 32-bit float depth's precision near 0 */
        void (APIENTRY *cc)(GLenum, GLenum) = (void (APIENTRY *)(GLenum, GLenum))getproc("glClipControl");
        GLint ma = 0, mi = 0;
        qGetIntegerv(GL_MAJOR_VERSION, &ma);
        qGetIntegerv(GL_MINOR_VERSION, &mi);
        if (!es && cc && ma * 10 + mi >= 45) {
            cc(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
            clip01 = 1;
        }
    }
#endif
    qGetIntegerv(GL_MAX_TEXTURE_SIZE, &n);
    max_w = max_h = (u32)n;
    qGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &v);
    if (v > ub_align) ub_align = v;
    while (qGetError()) ;
    qGenBuffers(1, &vb_ring);
    qGenBuffers(1, &vb_loose);
    qGenBuffers(1, &ib_loose);
    qGenBuffers(1, &ub_mats);
    qGenVertexArrays(1, &put_vao);
    if (!(vs = compile(GL_VERTEX_SHADER, head, full_vs)) || !(f = compile(GL_FRAGMENT_SHADER, head, put_fs)) ||
        !(put_prog = link(vs, f, "put")) || !(f = compile(GL_FRAGMENT_SHADER, head, pres_fs)) ||
        !(pres_prog = link(vs, f, "present")))
        return -1;
    put_scale = qGetUniformLocation(put_prog, "u");
    pres_rect = qGetUniformLocation(pres_prog, "u");
    for (y = 0; y < 32; y++)
        for (x = 0; x < 64; x++) {
            u32 a = kh1_gsmem_addr(KH1_PSMCT32, 0, 1, x, y);
            inv_x[a] = (u8)x;
            inv_y[a] = (u8)y;
        }
    memset(glhead, 0xFF, sizeof glhead);
    qPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    qPixelStorei(GL_PACK_ALIGNMENT, 1);
#ifndef KH1_GLES
    if (!es) qEnable(GL_PROGRAM_POINT_SIZE);
#endif
    for (x = 0; x < KH1_VERT_VARIANTS; x++)
        if (!vertex_shader(x)) {
            kh1_pc_log("kh1-gl: vertex variant %u (%s) does not compile\n", x, kh1_vertkey_str(x));
            return -1;
        }
    for (x = 0; x < KH1_CMD_TARGETS; x++) tgt[x].sc = 1.0f;
    ready = 1;
    return 0;
}

/* ---- the frame ---- */
static KH1GxmRec rec;
static u32 *mat_at; /* each call's matrices' place in ub_mats */

/* every native draw's matrices, each at its own 256-row block's start (KH1Mats is declared 256 rows, so a block's range
 * runs to its end: the last one's is padded) */
static void upload_mats(const KH1CmdRec *r, const u8 *ub) {
    static u8 *buf;
    static u32 cap;
    u32 i, at = 0, last_off = ~0u, last_n = 0, last_lo = 0, last_at = 0;
    if (!mat_at) mat_at = calloc(KH1_GXM_CALLS, sizeof *mat_at);
    for (i = 0; i < rec.n; i++) {
        const KH1GxmCall *c = &rec.call[i];
        const KH1Cmd *k = c->cmd < r->ncmd ? &r->cmd[c->cmd] : 0;
        u32 lo = k ? k->mlo : 0, len;
        if (c->op != KH1_GXM_DRAW || !c->nmat || c->nmat <= lo) continue;
        if (c->moff == last_off && c->nmat == last_n && lo == last_lo) { mat_at[i] = last_at; continue; }
        len = ((c->nmat * 64u) + (u32)ub_align - 1) & ~((u32)ub_align - 1);
        if (at + len + 4096 > cap) {
            cap = (at + len + 4096) * 2;
            buf = realloc(buf, cap);
        }
        memcpy(buf + at + lo * 64, ub + c->moff, (c->nmat - lo) * 64u);
        mat_at[i] = last_at = at;
        last_off = c->moff;
        last_n = c->nmat;
        last_lo = lo;
        at += len;
    }
    if (!at) return;
    qBindBuffer(GL_UNIFORM_BUFFER, ub_mats);
    qBufferData(GL_UNIFORM_BUFFER, at + 4096, buf, GL_STREAM_DRAW);
}

static void stencil(u32 mode) {
    if (!mode) { qDisable(GL_STENCIL_TEST); return; }
    qEnable(GL_STENCIL_TEST);
    if (mode == 1) {
        qStencilFunc(GL_EQUAL, 1, 0xFF);
        qStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    } else {
        qStencilFunc(GL_ALWAYS, mode == 2, 0xFF);
        qStencilOp(GL_KEEP, GL_REPLACE, GL_REPLACE);
    }
}
static void pipe_state(const KH1PipeKey *p, int zbound) {
    static const GLenum fac[6] = { GL_ZERO, GL_ONE, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA };
    static const GLenum eq[3] = { GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT };
    if (p->blend) {
        qEnable(GL_BLEND);
        qBlendEquationSeparate(eq[p->eq < 3 ? p->eq : 0], GL_FUNC_ADD);
        qBlendFuncSeparate(fac[p->fs < 6 ? p->fs : 1], fac[p->fd < 6 ? p->fd : 0], GL_ONE, GL_ZERO);
    } else
        qDisable(GL_BLEND);
    qColorMask(p->mask & 1, p->mask >> 1 & 1, p->mask >> 2 & 1, p->mask >> 3 & 1);
    if (!zbound || (p->ztest == KH1_ZTST_ALWAYS && !p->zwrite)) {
        qDisable(GL_DEPTH_TEST);
        return;
    }
    qEnable(GL_DEPTH_TEST);
    qDepthFunc(p->ztest == KH1_ZTST_ALWAYS ? GL_ALWAYS : p->ztest == KH1_ZTST_GEQUAL ? GL_GEQUAL
               : p->ztest == KH1_ZTST_GREATER ? GL_GREATER : GL_NEVER);
    qDepthMask(p->zwrite != 0);
}

void kh1_glr_frame(const KH1CmdRec *r) {
    const u8 *ub = r->uring.base + r->uring.cur * r->uring.slot, *vsrc = r->vring.base + r->vring.cur * r->vring.slot;
    const f32 *u = 0, *xf = 0;
    const KH1PipeKey *pk = 0;
    Prog *p = 0;
    Target *cur = 0;
    GLuint bound = 0, samp = 0;
    f32 view[4] = { 1, 1, 0, 0 };
    s32 reg[4] = { 0, 0, 0, 0 };
    u32 i, j, vi = 0, curi = 0, curd = 0;
    int zbound = 0, self = 0;
    if (!ready) return;
    kh1_gxm_frame(&rec, r);
    kh1_glr_frames++;
    if (!rec.n) return;
    while (qGetError()) ;
    cur_prog = 0;
    upload_mats(r, ub);
    qBindBuffer(GL_ARRAY_BUFFER, vb_ring);
    qBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)r->vring.head, vsrc, GL_STREAM_DRAW);
    for (i = 0; i < rec.n; i++) {
        const KH1GxmCall *c = &rec.call[i];
        const KH1Cmd *k = c->cmd < r->ncmd ? &r->cmd[c->cmd] : 0;
        switch (c->op) {
        case KH1_GXM_BEGIN_SCENE: {
            u32 dstore = 0, load;
            cur = target(c->tgt, c->rt, c->w, c->h);
            if (!cur) { skip("target %u %u x %u", c->tgt, c->w, c->h); break; }
            cur->rt = c->alias || c->keep ? KH1_RT_COUNT : c->rt;
            cur->sc = c->rt == KH1_RT_MAIN || c->rt == KH1_RT_DISPLAY || c->rt == KH1_RT_ZCOLOR ? kh1_render_scale : 1.0f;
            curi = c->tgt;
            pend_flush(curi);
            for (j = i + 1; j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE; j++)
                if (rec.call[j].op == KH1_GXM_SET_TEXTURE && rec.call[j].src && rec.call[j].src <= KH1_CMD_TARGETS)
                    pend_flush(rec.call[j].src - 1u);
            if (j < rec.n) dstore = rec.call[j].dstore != KH1_STORE_DISCARD;
            load = c->depth != KH1_DS_NONE && c->dload == KH1_LOAD_LOAD;
            /* a scene that neither loads nor stores its depth runs on the spare buffer (gxm.c, session 137v) */
            curd = c->depth < 3 && (load || dstore) ? c->depth : 0;
            if (!bind_target(curi, curd, c->w, c->h)) { cur = 0; break; }
            zbound = c->depth != KH1_DS_NONE;
            cur->drawn = 1;
            if (c->rt == KH1_RT_DISPLAY) display = (s32)c->tgt;
            qViewport(0, 0, (GLsizei)cur->w, (GLsizei)cur->h);
            qDisable(GL_CULL_FACE);
            qDisable(GL_SCISSOR_TEST);
            if (!load) {
                qDepthMask(1);
                qClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            }
            reg[0] = reg[1] = 0;
            reg[2] = (s32)cur->w;
            reg[3] = (s32)cur->h;
            xf = (const f32 *)(const void *)(ub + c->uoff);
            pk = 0;
            p = 0;
            bound = 0;
            self = 0;
            break;
        }
        case KH1_GXM_END_SCENE: cur = 0; break;
        case KH1_GXM_TEX_UPLOAD:
            if (c->slot >= 0 && c->slot < KH1_TEXCACHE_SLOTS) {
                const u32 *t = kh1_pipes_frame_texels(c->slot);
                if (t) tex_fill(&tex[c->slot], t, c->tex0_lo, c->tex0_hi);
            }
            break;
        case KH1_GXM_PAL_FILL:
            if (c->slot >= 0 && c->slot < KH1_PALCACHE_SLOTS) {
                const u32 *t = kh1_pipes_frame_pal(c->slot);
                if (!t) break;
                memcpy(pal[c->slot].c, t, 1024);
                pal[c->slot].hash = hash32(t, 256, 1);
                if (pal_rb_slot == c->slot) pal_rb_slot = -1;
            }
            break;
        case KH1_GXM_PAL_READBACK: { /* gxm.c: 16 x 16 pixels as a palette, entries 8-15 / 16-23 of each 32 swapped */
            static u32 g[256];
            u32 e;
            if (!c->src || c->src > KH1_CMD_TARGETS || !tgt[c->src - 1].tex) break;
            pend_flush(c->src - 1u);
            memset(g, 0, sizeof g);
            read_from(tgt[c->src - 1].tex);
            qReadPixels(0, 0, tgt[c->src - 1].w < 16 ? (GLsizei)tgt[c->src - 1].w : 16,
                        tgt[c->src - 1].h < 16 ? (GLsizei)tgt[c->src - 1].h : 16, GL_RGBA, GL_UNSIGNED_BYTE, g);
            for (e = 0; e < 256; e++) {
                u32 v = g[(e & 0xE7) | (e & 8) << 1 | (e & 0x10) >> 1];
                pal_rb.c[e] = (v & 0xFFFFFF) | kh1_blend_load_alpha(v >> 24) << 24;
            }
            pal_rb.hash = hash32(pal_rb.c, 256, 1);
            pal_rb_slot = c->slot;
            if (cur) bind_target(curi, curd, cur->w, cur->h);
            break;
        }
        case KH1_GXM_TARGET_UPLOAD:
            if (c->tgt && c->tgt <= KH1_CMD_TARGETS && tgt[c->tgt - 1].tex && k)
                pend_add(c->tgt - 1u, r->tgt[c->tgt - 1], &k->x, c->dx, c->dy, c->w, c->h);
            break;
        case KH1_GXM_BLIT: {
            Target *s = c->src && c->src <= KH1_CMD_TARGETS ? &tgt[c->src - 1] : 0, *d;
            GLuint from;
            if (!c->tgt || c->tgt > KH1_CMD_TARGETS || !(d = &tgt[c->tgt - 1])->tex || !k) break;
            if (!s || !s->tex) { pend_add(c->tgt - 1u, r->tgt[c->tgt - 1], &k->x, c->dx, c->dy, c->w, c->h); break; }
            pend_flush(c->src - 1u);
            pend_flush(c->tgt - 1u);
            from = s->tex;
            if (s == d) {
                copy_target(s, 0, 0, (s32)s->w, (s32)s->h);
                from = scratch;
            }
            if (bind_target(c->tgt - 1u, 0, d->w, d->h)) {
                u32 w = c->w, h = c->h;
                if (k->x.sx < s->w / s->sc && k->x.sy < s->h / s->sc && c->dx < d->w / d->sc && c->dy < d->h / d->sc) {
                    if (k->x.sx + w > s->w / s->sc) w = (u32)(s->w / s->sc) - k->x.sx;
                    if (c->dx + w > d->w / d->sc) w = (u32)(d->w / d->sc) - c->dx;
                    if (k->x.sy + h > s->h / s->sc) h = (u32)(s->h / s->sc) - k->x.sy;
                    if (c->dy + h > d->h / d->sc) h = (u32)(d->h / d->sc) - c->dy;
                    read_from(from);
                    qDisable(GL_SCISSOR_TEST);
                    qBlitFramebuffer((GLint)(k->x.sx * s->sc), (GLint)(k->x.sy * s->sc), (GLint)((k->x.sx + w) * s->sc),
                                     (GLint)((k->x.sy + h) * s->sc), (GLint)(c->dx * d->sc), (GLint)(c->dy * d->sc),
                                     (GLint)((c->dx + w) * d->sc), (GLint)((c->dy + h) * d->sc), GL_COLOR_BUFFER_BIT, GL_NEAREST);
                }
            }
            if (cur) bind_target(curi, curd, cur->w, cur->h);
            break;
        }
        case KH1_GXM_SET_PROGRAMS:
            pk = c->pipe < rec.npipe ? &rec.pipe[c->pipe] : 0;
            vi = c->vert;
            p = pk ? program(&pk->shader, vi) : 0;
            break;
        case KH1_GXM_SET_TEXTURE: {
            u32 lo = c->tex0_lo, hi = c->tex0_hi, w, h;
            const KH1Sampler *sm = k ? &k->d->sampler : 0;
            int ru = sm && sm->u.addr != KH1_ADDR_CLAMP, rv = sm && sm->v.addr != KH1_ADDR_CLAMP;
            bound = 0;
            self = 0;
            view[0] = view[1] = 1.0f;
            view[2] = view[3] = 0.0f;
            tex_dims(&lo, &hi, &w, &h);
            if (c->src) {
                Target *s = c->src <= KH1_CMD_TARGETS ? &tgt[c->src - 1] : 0;
                if (!s || !s->tex) { snprintf(kh1_glr_why, sizeof kh1_glr_why, "target %u as a texture: not made", c->src); break; }
                view[0] = c->wtex ? 1.0f : (f32)w * s->sc / (f32)s->w;
                view[1] = c->wtex == 2 ? 1.0f : (f32)h * s->sc / (f32)s->h;
                view[2] = (f32)ru;
                view[3] = (f32)rv;
                ru = rv = 0;
                self = s == cur;
                bound = s->tex;
            } else {
                const TexMem *m = c->slot >= 0 && c->slot < KH1_TEXCACHE_SLOTS ? &tex[c->slot] : tex_loose(lo, hi);
                const Pal *pp = c->pslot >= 0 && c->pslot == pal_rb_slot ? &pal_rb
                                : c->pslot >= 0 && c->pslot < KH1_PALCACHE_SLOTS ? &pal[c->pslot] : 0;
                if (!m || !m->px || m->lo != c->tex0_lo || m->w != w || m->h != h ||
                    ((m->fmt == KH1_TEXFMT_P8 || m->fmt == KH1_TEXFMT_P4) && !pp)) {
                    snprintf(kh1_glr_why, sizeof kh1_glr_why, "tex0 %08x%08x %u x %u (slot %d, palette %d)", hi, lo, w, h, c->slot, c->pslot);
                    break;
                }
                bound = gl_texture(m, pp, sm);
            }
            samp = sampler_of(sm && sm->linear, ru, rv);
            break;
        }
        case KH1_GXM_SET_REGION:
            if (cur && c->sx1 > c->sx0 && c->sy1 > c->sy0) {
                reg[0] = c->sx0;
                reg[1] = c->sy0;
                reg[2] = c->sx1;
                reg[3] = c->sy1;
            }
            break;
        case KH1_GXM_SET_UNIFORMS: u = (const f32 *)(const void *)(ub + c->uoff); break;
        case KH1_GXM_DRAW: {
            static const GLenum prim[4] = { GL_TRIANGLES, GL_POINTS, GL_LINES, GL_TRIANGLES };
            u32 st, per = c->cls == KH1_PA_TRIANGLES ? 3 : c->cls == KH1_PA_LINES ? 2 : 1, q, setup, fetch;
            u64 at = (u64)c->v0 * 32;
            if (!cur) { skip("outside a scene"); break; }
            if (!pk || !p) { skip("no program for %s, vertices %s", pk ? kh1_pipekey_str(pk) : "no pipeline", kh1_vertkey_str(vi)); break; }
            setup = pk->shader.setup;
            fetch = pk->shader.fetch && !setup;
            if (pk->shader.tex && !setup && !bound) { char w[200]; snprintf(w, sizeof w, "%s", kh1_glr_why); skip("%s", w); break; }
            if (!u || !xf || c->cls == KH1_PA_NONE || (c->nmat != 0) != (vi >= KH1_VERT_NAT)) { skip("state"); break; }
            st = kh1_vertex_stride(vi);
            if (!(k && k->xv) && at + (u64)c->nv * st > r->vring.head) { skip("vertices past the ring"); break; }
            use(p->id);
            if (p->u_xf >= 0) qUniform4fv(p->u_xf, 1, xf);
            for (q = 0; q < 4; q++)
                if (p->u[q] >= 0) qUniform4fv(p->u[q], 1, u + q * 4);
            if (p->gltex >= 0) qUniform4fv(p->gltex, 1, view);
            pipe_state(pk, zbound);
            stencil(c->stencil);
            qEnable(GL_SCISSOR_TEST);
            qScissor(reg[0], reg[1], reg[2] - reg[0], reg[3] - reg[1]);
            if (c->nmat) {
                qBindBufferRange(GL_UNIFORM_BUFFER, 0, ub_mats, (GLintptr)mat_at[i], 4096);
                if (c->cull != KH1_NAT_CULL_NONE) {
                    qEnable(GL_CULL_FACE);
                    qCullFace(c->cull == KH1_NAT_CULL_CCW ? GL_BACK : GL_FRONT);
                }
            }
            if (setup == 1 || (self && pk->shader.tex) || fetch) copy_target(cur, reg[0], reg[1], reg[2], reg[3]);
            if (setup == 1 || (pk->shader.tex && !setup)) {
                qActiveTexture(GL_TEXTURE0);
                qBindTexture(GL_TEXTURE_2D, setup == 1 || self ? scratch : bound);
                qBindSampler(0, setup == 1 ? sampler_of(0, 0, 0) : samp);
            }
            if (fetch) {
                qActiveTexture(GL_TEXTURE1);
                qBindTexture(GL_TEXTURE_2D, scratch);
            }
            if (k && k->xv) { /* a cached run (natdraw.h natvb): this renderer leaves the cache off, so only as a spare way */
                u32 n = c->nv, top = 0;
                static u32 *ix, cap;
                const u32 *i32 = k->xi32 == 2 ? (const u32 *)(const void *)(kh1_natjc_mem + k->xoff)
                                              : (const u32 *)(const void *)(vsrc + at);
                if (n > cap) ix = realloc(ix, (cap = n * 2) * 4);
                for (q = 0; q < n; q++) {
                    ix[q] = k->xi32 ? i32[q] : k->xi[q];
                    if (ix[q] > top) top = ix[q];
                }
                qBindBuffer(GL_ARRAY_BUFFER, vb_loose);
                qBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((top + 1) * st), k->xv, GL_STREAM_DRAW);
                attribs(vi, vb_loose, 0);
                qBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ib_loose);
                qBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(n * 4), ix, GL_STREAM_DRAW);
                qDrawElements(GL_TRIANGLES, (GLsizei)n, GL_UNSIGNED_INT, 0);
            } else {
                u32 step = c->nv;
                attribs(vi, vb_ring, (u32)at);
                /* the target read by the shader: a copy before each pair of triangles, which may overlap the ones before */
                if (fetch && c->nv > per * 2 && c->nv <= per * 2 * 64) step = per * 2;
                for (q = 0; q < c->nv; q += step) {
                    if (q) copy_target(cur, reg[0], reg[1], reg[2], reg[3]);
                    qDrawArrays(prim[c->cls & 3], (GLint)q, (GLsizei)(c->nv - q < step ? c->nv - q : step));
                }
            }
            if (c->nmat) qDisable(GL_CULL_FACE);
            kh1_glr_draws++;
            break;
        }
        }
    }
    for (i = 0; i < KH1_CMD_TARGETS; i++) pend_flush(i); /* GS memory as this frame left it */
    qDepthMask(1);
    qColorMask(1, 1, 1, 1);
    {
        GLenum e = qGetError();
        static u32 said;
        if (e && said++ < 16) kh1_pc_log("kh1-gl: frame %u: GL error 0x%x\n", kh1_glr_frames, e);
    }
}

/* the display target as it is now is a whole picture: kept for the present */
void kh1_glr_latch(void);
void kh1_glr_latch(void) {
    Target *t = display >= 0 ? &tgt[display] : 0;
    if (!ready || !t || !t->tex) return;
    if (!shown || shown_w != t->w || shown_h != t->h) {
        rgba(&shown, t->w, t->h, 0);
        shown_w = t->w;
        shown_h = t->h;
    }
    read_from(t->tex);
    qActiveTexture(GL_TEXTURE2);
    qBindTexture(GL_TEXTURE_2D, shown);
    qCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, (GLsizei)t->w, (GLsizei)t->h);
}

static void window_quad(GLuint tex, int win_w, int win_h, f32 aspect) {
    f32 w = (f32)win_w, h = (f32)win_h, x, y;
    qBindFramebuffer(GL_FRAMEBUFFER, 0);
    qDisable(GL_SCISSOR_TEST);
    qDisable(GL_BLEND);
    qDisable(GL_DEPTH_TEST);
    qDisable(GL_STENCIL_TEST);
    qDisable(GL_CULL_FACE);
    qColorMask(1, 1, 1, 1);
    qClearColor(0, 0, 0, 1);
    qClear(GL_COLOR_BUFFER_BIT);
    if (!tex) return;
    if (w > h * aspect) w = h * aspect;
    else h = w / aspect;
    use(pres_prog);
    x = (f32)(int)(((f32)win_w - w) * 0.5f);
    y = (f32)(int)(((f32)win_h - h) * 0.5f);
    qViewport((GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h);
    qUniform4f(pres_rect, x, y, w, h);
    qActiveTexture(GL_TEXTURE0);
    qBindTexture(GL_TEXTURE_2D, tex);
    qBindSampler(0, sampler_of(1, 0, 0));
    qBindVertexArray(put_vao);
    qDrawArrays(GL_TRIANGLES, 0, 3);
}
int kh1_glr_present(int win_w, int win_h, f32 aspect) {
    window_quad(ready ? shown : 0, win_w, win_h, aspect);
    return ready && shown;
}
void kh1_glr_picture(const u32 *px, int w, int h, f32 par, int fresh, int win_w, int win_h) {
    static GLuint tex;
    static int tw, th;
    if (!ready) return;
    if (!tex) qGenTextures(1, &tex);
    if (fresh || tw != w || th != h) {
        qActiveTexture(GL_TEXTURE0);
        qBindTexture(GL_TEXTURE_2D, tex);
        if (tw != w || th != h)
            qTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        else
            qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
        tw = w, th = h;
    }
    window_quad(tex, win_w, win_h, (f32)w * par / (f32)h);
}

void kh1_glr_window(int w, int h, u8 *rgba) {
    qBindFramebuffer(GL_FRAMEBUFFER, 0);
    qReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

static u32 *read_target(Target *t) {
    u32 *p = malloc(t->w * t->h * 4);
    if (!p) return 0;
    read_from(t->tex);
    qReadPixels(0, 0, (GLsizei)t->w, (GLsizei)t->h, GL_RGBA, GL_UNSIGNED_BYTE, p);
    return p;
}
int kh1_glr_read(u32 rt, u32 *out, u32 cap, u32 *w, u32 *h) {
    s32 i;
    u32 *p;
    for (i = KH1_CMD_TARGETS - 1; i >= 0; i--)
        if (tgt[i].tex && tgt[i].drawn && tgt[i].rt == rt) {
            *w = tgt[i].w;
            *h = tgt[i].h;
            if (*w * *h > cap || !(p = read_target(&tgt[i]))) return 0;
            memcpy(out, p, *w * *h * 4);
            free(p);
            return 1;
        }
    return 0;
}

/* vitagl.c store_slow: the GS's w x h pixels at (x, y), from a target that may be scaled and wider than the GS's (vw the
 * view's width in GS pixels: the whole row squeezed when the store takes it whole, else the canvas's part of it) */
int kh1_glr_store(u32 ti, u32 psm, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw, u8 *dst) {
    u32 n = psm == KH1_PSMCT24 ? 3 : 4, i, j, b, *p;
    f32 ox = 0.0f, kx = 0.0f;
    Target *t;
    if (!ready || ti >= KH1_CMD_TARGETS || !(t = &tgt[ti])->tex || !t->drawn) return 0;
    pend_flush(ti);
    if (!(p = read_target(t))) return 0;
    if (gw && vw > (f32)gw) {
        if (x == 0 && w == gw) kx = vw / (f32)gw;
        else ox = (vw - (f32)gw) * 0.5f;
    }
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            u32 ty = (u32)(((f32)(y + j) + 0.5f) * t->sc),
                tx = (u32)((kx > 0.0f ? ((f32)i + 0.5f) * kx : (f32)(x + i) + 0.5f + ox) * t->sc),
                g = tx < t->w && ty < t->h ? p[ty * t->w + tx] : 0;
            g = (g & 0xFFFFFF) | kh1_blend_load_alpha(g >> 24) << 24;
            for (b = 0; b < n; b++) *dst++ = (u8)(g >> b * 8);
        }
    free(p);
    return 1;
}
