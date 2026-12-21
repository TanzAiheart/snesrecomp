#pragma once
/* Android: stands in for the desktop GL 3.1 loader header so the shared GLSL
 * preset renderer (glsl_shader.c) and the GLES presenter build on GLES 3.
 * Names GLES lacks map to their nearest GLES equivalent. */
#include <GLES3/gl3.h>
#define SNESRECOMP_GLES_NATIVE 1
#ifndef GL_CLAMP
#define GL_CLAMP GL_CLAMP_TO_EDGE
#endif
#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER GL_CLAMP_TO_EDGE
#endif
#ifndef GL_UNSIGNED_INT_8_8_8_8
#define GL_UNSIGNED_INT_8_8_8_8 GL_UNSIGNED_BYTE
#endif
/* sRGB framebuffers convert automatically on GLES; the toggle does not exist. */
#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif
#define glEnable(cap) ((cap) == GL_FRAMEBUFFER_SRGB ? (void)0 : glEnable(cap))
#define glDisable(cap) ((cap) == GL_FRAMEBUFFER_SRGB ? (void)0 : glDisable(cap))
