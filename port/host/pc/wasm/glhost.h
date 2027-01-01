/* the GL calls of the wasm32 module (glq.h): its 32-bit addresses made pointers.  PN: 0 stays 0 */
u32 w2c_env_glGetError(struct w2c_env *e) { return (u32)GLFN(GetError)(); }
void w2c_env_glGetIntegerv(struct w2c_env *e, u32 a0, u32 a1) { GLFN(GetIntegerv)((GLenum)a0, (GLint *)PN(a1)); }
void w2c_env_glEnable(struct w2c_env *e, u32 a0) { GLFN(Enable)((GLenum)a0); }
void w2c_env_glDisable(struct w2c_env *e, u32 a0) { GLFN(Disable)((GLenum)a0); }
void w2c_env_glViewport(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(Viewport)((GLint)a0, (GLint)a1, (GLsizei)a2, (GLsizei)a3); }
void w2c_env_glScissor(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(Scissor)((GLint)a0, (GLint)a1, (GLsizei)a2, (GLsizei)a3); }
void w2c_env_glClearColor(struct w2c_env *e, f32 a0, f32 a1, f32 a2, f32 a3) { GLFN(ClearColor)(a0, a1, a2, a3); }
void w2c_env_glClear(struct w2c_env *e, u32 a0) { GLFN(Clear)((GLbitfield)a0); }
void w2c_env_glClearStencil(struct w2c_env *e, u32 a0) { GLFN(ClearStencil)((GLint)a0); }
void w2c_env_glColorMask(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(ColorMask)((GLboolean)a0, (GLboolean)a1, (GLboolean)a2, (GLboolean)a3); }
void w2c_env_glDepthMask(struct w2c_env *e, u32 a0) { GLFN(DepthMask)((GLboolean)a0); }
void w2c_env_glDepthFunc(struct w2c_env *e, u32 a0) { GLFN(DepthFunc)((GLenum)a0); }
void w2c_env_glStencilFunc(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(StencilFunc)((GLenum)a0, (GLint)a1, (GLuint)a2); }
void w2c_env_glStencilOp(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(StencilOp)((GLenum)a0, (GLenum)a1, (GLenum)a2); }
void w2c_env_glStencilMask(struct w2c_env *e, u32 a0) { GLFN(StencilMask)((GLuint)a0); }
void w2c_env_glCullFace(struct w2c_env *e, u32 a0) { GLFN(CullFace)((GLenum)a0); }
void w2c_env_glFrontFace(struct w2c_env *e, u32 a0) { GLFN(FrontFace)((GLenum)a0); }
void w2c_env_glBlendFuncSeparate(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(BlendFuncSeparate)((GLenum)a0, (GLenum)a1, (GLenum)a2, (GLenum)a3); }
void w2c_env_glBlendEquationSeparate(struct w2c_env *e, u32 a0, u32 a1) { GLFN(BlendEquationSeparate)((GLenum)a0, (GLenum)a1); }
void w2c_env_glGenTextures(struct w2c_env *e, u32 a0, u32 a1) { GLFN(GenTextures)((GLsizei)a0, (GLuint *)PN(a1)); }
void w2c_env_glDeleteTextures(struct w2c_env *e, u32 a0, u32 a1) { GLFN(DeleteTextures)((GLsizei)a0, (const GLuint *)PN(a1)); }
void w2c_env_glBindTexture(struct w2c_env *e, u32 a0, u32 a1) { GLFN(BindTexture)((GLenum)a0, (GLuint)a1); }
void w2c_env_glActiveTexture(struct w2c_env *e, u32 a0) { GLFN(ActiveTexture)((GLenum)a0); }
void w2c_env_glTexImage2D(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4, u32 a5, u32 a6, u32 a7, u32 a8) { GLFN(TexImage2D)((GLenum)a0, (GLint)a1, (GLint)a2, (GLsizei)a3, (GLsizei)a4, (GLint)a5, (GLenum)a6, (GLenum)a7, (const GLvoid *)PN(a8)); }
void w2c_env_glTexSubImage2D(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4, u32 a5, u32 a6, u32 a7, u32 a8) { GLFN(TexSubImage2D)((GLenum)a0, (GLint)a1, (GLint)a2, (GLint)a3, (GLsizei)a4, (GLsizei)a5, (GLenum)a6, (GLenum)a7, (const GLvoid *)PN(a8)); }
void w2c_env_glCopyTexSubImage2D(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4, u32 a5, u32 a6, u32 a7) { GLFN(CopyTexSubImage2D)((GLenum)a0, (GLint)a1, (GLint)a2, (GLint)a3, (GLint)a4, (GLint)a5, (GLsizei)a6, (GLsizei)a7); }
void w2c_env_glTexParameteri(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(TexParameteri)((GLenum)a0, (GLenum)a1, (GLint)a2); }
void w2c_env_glPixelStorei(struct w2c_env *e, u32 a0, u32 a1) { GLFN(PixelStorei)((GLenum)a0, (GLint)a1); }
void w2c_env_glGenSamplers(struct w2c_env *e, u32 a0, u32 a1) { GLFN(GenSamplers)((GLsizei)a0, (GLuint *)PN(a1)); }
void w2c_env_glBindSampler(struct w2c_env *e, u32 a0, u32 a1) { GLFN(BindSampler)((GLuint)a0, (GLuint)a1); }
void w2c_env_glSamplerParameteri(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(SamplerParameteri)((GLuint)a0, (GLenum)a1, (GLint)a2); }
void w2c_env_glGenFramebuffers(struct w2c_env *e, u32 a0, u32 a1) { GLFN(GenFramebuffers)((GLsizei)a0, (GLuint *)PN(a1)); }
void w2c_env_glDeleteFramebuffers(struct w2c_env *e, u32 a0, u32 a1) { GLFN(DeleteFramebuffers)((GLsizei)a0, (const GLuint *)PN(a1)); }
void w2c_env_glBindFramebuffer(struct w2c_env *e, u32 a0, u32 a1) { GLFN(BindFramebuffer)((GLenum)a0, (GLuint)a1); }
void w2c_env_glFramebufferTexture2D(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4) { GLFN(FramebufferTexture2D)((GLenum)a0, (GLenum)a1, (GLenum)a2, (GLuint)a3, (GLint)a4); }
u32 w2c_env_glCheckFramebufferStatus(struct w2c_env *e, u32 a0) { return (u32)GLFN(CheckFramebufferStatus)((GLenum)a0); }
void w2c_env_glBlitFramebuffer(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4, u32 a5, u32 a6, u32 a7, u32 a8, u32 a9) { GLFN(BlitFramebuffer)((GLint)a0, (GLint)a1, (GLint)a2, (GLint)a3, (GLint)a4, (GLint)a5, (GLint)a6, (GLint)a7, (GLbitfield)a8, (GLenum)a9); }
void w2c_env_glReadPixels(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4, u32 a5, u32 a6) { GLFN(ReadPixels)((GLint)a0, (GLint)a1, (GLsizei)a2, (GLsizei)a3, (GLenum)a4, (GLenum)a5, (GLvoid *)PN(a6)); }
void w2c_env_glGenBuffers(struct w2c_env *e, u32 a0, u32 a1) { GLFN(GenBuffers)((GLsizei)a0, (GLuint *)PN(a1)); }
void w2c_env_glBindBuffer(struct w2c_env *e, u32 a0, u32 a1) { GLFN(BindBuffer)((GLenum)a0, (GLuint)a1); }
void w2c_env_glBufferData(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(BufferData)((GLenum)a0, (GLsizeiptr)a1, (const void *)PN(a2), (GLenum)a3); }
void w2c_env_glBufferSubData(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(BufferSubData)((GLenum)a0, (GLintptr)a1, (GLsizeiptr)a2, (const void *)PN(a3)); }
void w2c_env_glBindBufferRange(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4) { GLFN(BindBufferRange)((GLenum)a0, (GLuint)a1, (GLuint)a2, (GLintptr)a3, (GLsizeiptr)a4); }
void w2c_env_glGenVertexArrays(struct w2c_env *e, u32 a0, u32 a1) { GLFN(GenVertexArrays)((GLsizei)a0, (GLuint *)PN(a1)); }
void w2c_env_glBindVertexArray(struct w2c_env *e, u32 a0) { GLFN(BindVertexArray)((GLuint)a0); }
void w2c_env_glEnableVertexAttribArray(struct w2c_env *e, u32 a0) { GLFN(EnableVertexAttribArray)((GLuint)a0); }
void w2c_env_glVertexAttribPointer(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3, u32 a4, u32 a5) { GLFN(VertexAttribPointer)((GLuint)a0, (GLint)a1, (GLenum)a2, (GLboolean)a3, (GLsizei)a4, (const void *)(uintptr_t)a5); }
void w2c_env_glDrawArrays(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(DrawArrays)((GLenum)a0, (GLint)a1, (GLsizei)a2); }
void w2c_env_glDrawElements(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(DrawElements)((GLenum)a0, (GLsizei)a1, (GLenum)a2, (const GLvoid *)(uintptr_t)a3); }
u32 w2c_env_glCreateShader(struct w2c_env *e, u32 a0) { return (u32)GLFN(CreateShader)((GLenum)a0); }
void w2c_env_glCompileShader(struct w2c_env *e, u32 a0) { GLFN(CompileShader)((GLuint)a0); }
void w2c_env_glGetShaderiv(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(GetShaderiv)((GLuint)a0, (GLenum)a1, (GLint *)PN(a2)); }
void w2c_env_glGetShaderInfoLog(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(GetShaderInfoLog)((GLuint)a0, (GLsizei)a1, (GLsizei *)PN(a2), (GLchar *)PN(a3)); }
void w2c_env_glDeleteShader(struct w2c_env *e, u32 a0) { GLFN(DeleteShader)((GLuint)a0); }
u32 w2c_env_glCreateProgram(struct w2c_env *e) { return (u32)GLFN(CreateProgram)(); }
void w2c_env_glAttachShader(struct w2c_env *e, u32 a0, u32 a1) { GLFN(AttachShader)((GLuint)a0, (GLuint)a1); }
void w2c_env_glBindAttribLocation(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(BindAttribLocation)((GLuint)a0, (GLuint)a1, (const GLchar *)PN(a2)); }
void w2c_env_glLinkProgram(struct w2c_env *e, u32 a0) { GLFN(LinkProgram)((GLuint)a0); }
void w2c_env_glGetProgramiv(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(GetProgramiv)((GLuint)a0, (GLenum)a1, (GLint *)PN(a2)); }
void w2c_env_glGetProgramInfoLog(struct w2c_env *e, u32 a0, u32 a1, u32 a2, u32 a3) { GLFN(GetProgramInfoLog)((GLuint)a0, (GLsizei)a1, (GLsizei *)PN(a2), (GLchar *)PN(a3)); }
void w2c_env_glUseProgram(struct w2c_env *e, u32 a0) { GLFN(UseProgram)((GLuint)a0); }
u32 w2c_env_glGetUniformLocation(struct w2c_env *e, u32 a0, u32 a1) { return (u32)GLFN(GetUniformLocation)((GLuint)a0, (const GLchar *)PN(a1)); }
void w2c_env_glUniform1i(struct w2c_env *e, u32 a0, u32 a1) { GLFN(Uniform1i)((GLint)a0, (GLint)a1); }
void w2c_env_glUniform2f(struct w2c_env *e, u32 a0, f32 a1, f32 a2) { GLFN(Uniform2f)((GLint)a0, a1, a2); }
void w2c_env_glUniform4f(struct w2c_env *e, u32 a0, f32 a1, f32 a2, f32 a3, f32 a4) { GLFN(Uniform4f)((GLint)a0, a1, a2, a3, a4); }
void w2c_env_glUniform4fv(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(Uniform4fv)((GLint)a0, (GLsizei)a1, (const GLfloat *)PN(a2)); }
u32 w2c_env_glGetUniformBlockIndex(struct w2c_env *e, u32 a0, u32 a1) { return (u32)GLFN(GetUniformBlockIndex)((GLuint)a0, (const GLchar *)PN(a1)); }
void w2c_env_glUniformBlockBinding(struct w2c_env *e, u32 a0, u32 a1, u32 a2) { GLFN(UniformBlockBinding)((GLuint)a0, (GLuint)a1, (GLuint)a2); }
void w2c_env_glFinish(struct w2c_env *e) { GLFN(Finish)(); }
