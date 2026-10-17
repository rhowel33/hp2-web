#pragma once

// WebGL 2 (OpenGL ES 3.0) stand-ins for the desktop OpenGL functions used by GLRenderDevice.
// Used instead of gl_load when compiling with Emscripten.

#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

typedef double GLdouble;

// WebGL has no function loader. All entry points are linked directly.
#define ogl_LOAD_FAILED 0
#define ogl_LOAD_SUCCEEDED 1
inline int ogl_LoadFunctions() { return ogl_LOAD_SUCCEEDED; }

// Desktop and extension enums that ES 3.0 headers lack.
// GLRenderDevice avoids passing the unsupported ones to WebGL.
#ifndef GL_BGRA
#define GL_BGRA 0x80E1
#endif
#define GL_DEPTH_CLAMP 0x864F // EXT_depth_clamp
#define GL_MULTISAMPLE 0x809D
#define GL_TEXTURE_2D_MULTISAMPLE 0x9100
#define GL_MIRROR_CLAMP_TO_EDGE 0x8743
#define GL_TEXTURE_LOD_BIAS 0x8501
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#define GL_RGBA16 0x805B // EXT_texture_norm16
#define GL_UNSIGNED_INT_8_8_8_8 0x8035
#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#endif

// KHR_debug object types. WebGL has no object labels, so glObjectLabel is null and never called
#define GL_BUFFER 0x82E0
#define GL_SHADER 0x82E1
#define GL_PROGRAM 0x82E2
#define GL_VERTEX_ARRAY 0x8074
#define GL_SAMPLER 0x82E6
#define GL_MAX_LABEL_LENGTH 0x82E8
static void (*const glObjectLabel)(GLenum identifier, GLuint name, GLsizei length, const GLchar* label) = nullptr;

inline void glDrawBuffer(GLenum buf) { glDrawBuffers(1, &buf); }
inline void glClearDepth(GLdouble depth) { glClearDepthf((GLfloat)depth); }
inline void glDepthRange(GLdouble nearVal, GLdouble farVal) { glDepthRangef((GLfloat)nearVal, (GLfloat)farVal); }
inline void glFramebufferTexture(GLenum target, GLenum attachment, GLuint texture, GLint level) { glFramebufferTexture2D(target, attachment, GL_TEXTURE_2D, texture, level); }

// Multisampling is disabled in WebGL builds. These are never called
inline void glTexImage2DMultisample(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLboolean) { }
inline void glTexStorage2DMultisample(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLboolean) { }

// WebGL 2 can't set blend state per draw buffer. Draw buffer 1 (the hit buffer) isn't attached in
// WebGL builds, so only the state for draw buffer 0 matters.
inline void glEnablei(GLenum cap, GLuint index) { if (index == 0) glEnable(cap); }
inline void glDisablei(GLenum cap, GLuint index) { if (index == 0) glDisable(cap); }
inline void glColorMaski(GLuint index, GLboolean r, GLboolean g, GLboolean b, GLboolean a) { if (index == 0) glColorMask(r, g, b, a); }
inline void glBlendEquationSeparatei(GLuint index, GLenum modeRGB, GLenum modeAlpha) { if (index == 0) glBlendEquationSeparate(modeRGB, modeAlpha); }
inline void glBlendFuncSeparatei(GLuint index, GLenum srcRGB, GLenum dstRGB, GLenum srcAlpha, GLenum dstAlpha) { if (index == 0) glBlendFuncSeparate(srcRGB, dstRGB, srcAlpha, dstAlpha); }
