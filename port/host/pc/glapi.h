/* The GL entry points the PC renderer uses (glr.c), loaded through SDL: the part GL 3.3 core and GLES 3.0 share. */
#ifndef KH1_PC_GLAPI_H
#define KH1_PC_GLAPI_H
#if defined(KH1_WASM) /* the numbers and prototypes of desktop GL's headers; each call is the host's (wasm/host.c) */
#define GL_GLEXT_PROTOTYPES 1
#define APIENTRY
#define GLAPI extern
#include <GL/gl.h>
#include <GL/glext.h>
#elif defined(KH1_GLES)
#include <GLES3/gl3.h>
#else
#define GL_GLEXT_PROTOTYPES 1
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>
#endif
#ifndef APIENTRY
#define APIENTRY
#endif
#define KH1_GL_LIST(X)                                                                                              \
    X(GetString) X(GetError) X(GetIntegerv) X(Enable) X(Disable) X(Viewport) X(Scissor) X(ClearColor) X(Clear)      \
    X(ClearStencil) X(ColorMask) X(DepthMask) X(DepthFunc) X(StencilFunc) X(StencilOp) X(StencilMask) X(CullFace)   \
    X(FrontFace) X(BlendFuncSeparate) X(BlendEquationSeparate) X(GenTextures) X(DeleteTextures) X(BindTexture)      \
    X(ActiveTexture) X(TexImage2D) X(TexSubImage2D) X(CopyTexSubImage2D) X(TexParameteri) X(PixelStorei)            \
    X(GenSamplers) X(BindSampler) X(SamplerParameteri) X(GenFramebuffers) X(DeleteFramebuffers) X(BindFramebuffer)  \
    X(FramebufferTexture2D) X(CheckFramebufferStatus) X(BlitFramebuffer) X(ReadPixels) X(GenBuffers) X(BindBuffer)  \
    X(BufferData) X(BufferSubData) X(BindBufferRange) X(GenVertexArrays) X(BindVertexArray)                         \
    X(EnableVertexAttribArray) X(VertexAttribPointer) X(DrawArrays) X(DrawElements) X(CreateShader) X(ShaderSource) \
    X(CompileShader) X(GetShaderiv) X(GetShaderInfoLog) X(DeleteShader) X(CreateProgram) X(AttachShader)            \
    X(BindAttribLocation) X(LinkProgram) X(GetProgramiv) X(GetProgramInfoLog) X(UseProgram) X(GetUniformLocation)   \
    X(Uniform1i) X(Uniform2f) X(Uniform4f) X(Uniform4fv) X(GetUniformBlockIndex) X(UniformBlockBinding) X(Finish)
#ifdef KH1_WASM
#include "wasm/glq.h"
#else
#define X(n) extern __typeof__(gl##n) *q##n;
KH1_GL_LIST(X)
#undef X
#endif
#endif
