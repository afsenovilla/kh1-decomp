/* host/port/shadergen.c's Cg (one fixed shape: a parameter list, then statements of a few forms) as GLSL, for desktop
 * GL 3.3 and GLES 3.0.  The body is kept word for word: the types and functions are macros, and the only statements
 * rewritten are a scalar given to several components, which GLSL does not widen. */
#include <stdio.h>
#include <string.h>
#include "cg2glsl.h"

typedef struct { char *b; unsigned n, cap; } Out;
static void put(Out *o, const char *s, unsigned len) {
    if (o->n + len + 1 <= o->cap) memcpy(o->b + o->n, s, len);
    o->n += len;
    if (o->n < o->cap) o->b[o->n] = 0;
}
#define PUTS(o, s) put(o, s, (unsigned)strlen(s))

static const char common[] =
    "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n#define half float\n#define half2 vec2\n"
    "#define half3 vec3\n#define half4 vec4\n#define lerp mix\n#define saturate(x) clamp(x, 0.0, 1.0)\n"
    "#define frac fract\n";

/* a run of digits, a point, signs: a literal */
static int literal(const char *a, const char *e) {
    if (a < e && *a == '-') a++;
    if (a == e) return 0;
    for (; a < e; a++)
        if (!((*a >= '0' && *a <= '9') || *a == '.')) return 0;
    return 1;
}
/* a scalar: a literal or a one-component swizzle with no operator */
static int scalar(const char *a, const char *e) {
    const char *p;
    if (literal(a, e)) return 1;
    for (p = a; p < e; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '.' || *p == '_')) return 0;
    return e - a > 2 && e[-2] == '.';
}

/* body text, with the one cast the vertex shaders use, u_m[(int)X], as u_m[int(X)] */
static void bput(Out *o, const char *a, const char *e) {
    const char *p = a;
    for (; p + 6 < e; p++)
        if (!memcmp(p, "[(int)", 6)) {
            const char *q = memchr(p, ']', (size_t)(e - p));
            if (!q) break;
            put(o, a, (unsigned)(p - a));
            PUTS(o, "[int(");
            put(o, p + 6, (unsigned)(q - p - 6));
            PUTS(o, ")]");
            a = q + 1;
            p = q;
        }
    put(o, a, (unsigned)(e - a));
}

static void body_line(Out *o, const char *a, const char *e) {
    const char *eq = 0, *d = a, *p;
    int width = 1;
    for (p = a; p + 2 < e; p++)
        if (p[0] == ' ' && p[1] == '=' && p[2] == ' ') { eq = p; break; }
    while (d < e && *d == ' ') d++;
    if (eq && e[-1] == ';') {
        const char *dot = 0;
        for (p = d; p < eq; p++) {
            if (*p == ' ') break; /* a declaration */
            if (*p == '.') dot = p;
        }
        if (p == eq) {
            width = dot ? (int)(eq - dot - 1) : 4; /* (every whole variable assigned is a float4, but fog) */
            if (!dot && eq - d == 4 && !memcmp(d, "ofog", 4)) width = 1;
            if (width > 1 && scalar(eq + 3, e - 1)) {
                char t[16];
                put(o, a, (unsigned)(eq + 3 - a));
                snprintf(t, sizeof t, "vec%d(", width);
                PUTS(o, t);
                put(o, eq + 3, (unsigned)(e - 1 - eq - 3));
                PUTS(o, ");\n");
                return;
            }
        }
    }
    bput(o, a, e);
    PUTS(o, "\n");
}

unsigned kh1_cg2glsl(const char *cg, int frag, int es, int clip01, char *buf, unsigned cap) {
    Out o = { buf, 0, cap };
    const char *p = strstr(cg, "void main(\n"), *e;
    int fetch = 0, bytes = 0, wpos = 0;
    if (!p) return 0;
    PUTS(&o, es ? "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n"
                : "#version 330 core\n");
    PUTS(&o, common);
    for (p += 11; *p && *p != '{'; p = e + 1) {
        char sto[24] = "", type[24] = "", name[32] = "", sem[24] = "", line[160], ln[160], *c;
        e = strchr(p, '\n');
        if (!e) return 0;
        snprintf(ln, sizeof ln, "%.*s", (int)(e - p), p);
        if ((c = strstr(ln, "__regformat "))) {
            memmove(c, c + 12, strlen(c + 12) + 1);
            if (strstr(ln, "FRAGCOLOR")) fetch = 1;
            else bytes = 1;
        }
        if ((c = strstr(ln, "unsigned char4"))) { memmove(c + 6, c + 14, strlen(c + 14) + 1); memcpy(c, "float4", 6); }
        c = ln + strspn(ln, " ");
        if (!strncmp(c, "uniform ", 8) || !strncmp(c, "out ", 4)) {
            sscanf(c, "%23s", sto);
            c += strlen(sto);
        }
        if (sscanf(c, " %23[a-z0-9A-Z] %31[a-z0-9A-Z_]", type, name) != 2) continue;
        if ((c = strstr(c, " : "))) sscanf(c + 3, "%23[A-Z0-9]", sem);
        line[0] = 0;
        if (!strcmp(sto, "uniform")) {
            if (!strcmp(type, "sampler2D"))
                snprintf(line, sizeof line, "uniform sampler2D %s;\n", name);
            else if (strchr(ln, '['))
                snprintf(line, sizeof line, "layout(std140) uniform KH1Mats { vec4 %s[256]; };\n", name);
            else
                snprintf(line, sizeof line, "uniform %s %s;\n", type, name);
        } else if (!frag && !sto[0]) {
            snprintf(line, sizeof line, "in %s %s;\n", type, name);
        } else if (!frag && !strcmp(sem, "POSITION")) {
            snprintf(line, sizeof line, "%s %s;\n", type, name);
        } else if (!frag) {
            snprintf(line, sizeof line, "out %s v_%s;\n#define %s v_%s\n", type, sem, name, sem);
        } else if (sto[0]) { /* the colour */
            snprintf(line, sizeof line, "out vec4 kh1_out;\n%s %s;\n", type, name);
        } else if (!strcmp(sem, "WPOS")) {
            wpos = 1;
            snprintf(line, sizeof line, "#define %s gl_FragCoord\n", name);
        } else if (!strcmp(sem, "FRAGCOLOR")) {
            snprintf(line, sizeof line, "uniform sampler2D kh1_dst;\n%s %s;\n", type, name);
        } else {
            snprintf(line, sizeof line, "in %s v_%s;\n#define %s v_%s\n", type, sem, name, sem);
        }
        PUTS(&o, line);
    }
    if (*p != '{') return 0;
    if (frag) {
        /* u_gltex: xy the part of the texture the GS's 2^TW x 2^TH covers (a render target is not a power of two);
         * zw 1 when that axis repeats (done here, as the GL sampler would repeat at the target's own size) */
        if (strstr(cg, "sampler2D tex") && !wpos)
            PUTS(&o, "uniform vec4 u_gltex;\n"
                     "vec2 kh1_tc(vec2 c) { return mix(c, fract(c), u_gltex.zw) * u_gltex.xy; }\n"
                     "#define tex2D(t, c) texture(t, kh1_tc(c))\n"
                     "#define tex2Dproj(t, c) texture(t, kh1_tc((c).xy / (c).z))\n");
        else
            PUTS(&o, "#define tex2D(t, c) texture(t, c)\n");
        PUTS(&o, "#define clip(x) if ((x) < 0.0) discard\n");
    }
    PUTS(&o, "void main()\n{\n");
    if (fetch) PUTS(&o, "    dst = floor(texelFetch(kh1_dst, ivec2(gl_FragCoord.xy), 0) * 255.0 + 0.5);\n");
    p = strchr(p, '\n') + 1;
    for (; *p && *p != '}'; p = e + 1) {
        e = strchr(p, '\n');
        if (!e) return 0;
        body_line(&o, p, e);
    }
    if (frag)
        PUTS(&o, bytes ? "    kh1_out = ocolor / 255.0;\n" : "    kh1_out = ocolor;\n");
    else {
        /* GXM's clip z is 0 .. w.  Nothing is flipped: a target's row 0 is the GS's top row, as a texture's is */
        PUTS(&o, clip01 ? "    gl_Position = opos;\n" : "    gl_Position = vec4(opos.xy, 2.0 * opos.z - opos.w, opos.w);\n");
        PUTS(&o, "    gl_PointSize = 1.0;\n");
    }
    PUTS(&o, "}\n");
    return o.n < cap ? o.n : 0;
}
