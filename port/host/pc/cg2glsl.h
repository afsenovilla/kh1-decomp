#ifndef KH1_PC_CG2GLSL_H
#define KH1_PC_CG2GLSL_H
/* shadergen.h's text as GLSL into buf: frag 0 a vertex shader; es GLES 3.0; clip01: the GL's clip space is 0 .. 1
 * (glClipControl).  Its length, 0 when it does not fit or is not shadergen's shape */
unsigned kh1_cg2glsl(const char *cg, int frag, int es, int clip01, char *buf, unsigned cap);
#endif
