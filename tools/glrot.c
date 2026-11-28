/* SPDX-License-Identifier: MIT
 *
 * Raw-GL ports on a portrait panel shown landscape (the RG28XX,
 * plorpos-7ny.44.9). Preloaded by sd/h700/portmaster/pm-run.sh only when
 * SDL_PANEL_CCW=90, never on the other H700s, the launcher or Diatom.
 *
 * Our SDL turns what its own renderer draws, and tells a GL app the window is
 * 640x480 - but an app drawing with GL itself (LOVE, GameMaker's loader,
 * gl4es) lands on the 480x640 panel untouched: sideways and cropped. So the
 * app's default framebuffer becomes a 640x480 one of ours, and at each swap
 * it is drawn turned onto the panel.
 *
 * SDL calls in (mk/patches/sdl2-h700.patch, dlsym'd by name so a build
 * without this library is unchanged): glrot_make_current when a GL window's
 * context is made current, glrot_swap before and after each swap, and
 * glrot_disable when its own GLES2 renderer takes the window (it turns its
 * own drawing). glrot_getproc hands SDL_GL_GetProcAddress our
 * glBindFramebuffer and glGetIntegerv; the same two are exported here for
 * ports that link libGLESv2 directly.
 *
 * gl4es ports: SDL's GL library is gl4es, so the game keeps gl4es's own
 * functions (no wrappers through SDL), and gl4es is pointed at this library
 * as its GLES and EGL (LIBGL_GLES, LIBGL_EGL in pm-run.sh). Linked against
 * the real two, every other name falls through to them; eglSwapBuffers here
 * draws the turned frame once gl4es has flushed its own.
 *
 * Mapping, as the renderer's: logical (x,y) shows at panel (y, 639-x).
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

typedef unsigned int GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
typedef unsigned char GLboolean;
typedef float GLfloat;
typedef char GLchar;

#define GL_FRAMEBUFFER            0x8D40
#define GL_DRAW_FRAMEBUFFER       0x8CA9
#define GL_READ_FRAMEBUFFER       0x8CA8
#define GL_FRAMEBUFFER_BINDING    0x8CA6
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#define GL_RENDERBUFFER           0x8D41
#define GL_COLOR_ATTACHMENT0      0x8CE0
#define GL_DEPTH_ATTACHMENT       0x8D00
#define GL_STENCIL_ATTACHMENT     0x8D20
#define GL_DEPTH24_STENCIL8       0x88F0
#define GL_FRAMEBUFFER_COMPLETE   0x8CD5
#define GL_TEXTURE_2D             0x0DE1
#define GL_TEXTURE0               0x84C0
#define GL_RGBA                   0x1908
#define GL_UNSIGNED_BYTE          0x1401
#define GL_TEXTURE_MIN_FILTER     0x2801
#define GL_TEXTURE_MAG_FILTER     0x2800
#define GL_TEXTURE_WRAP_S         0x2802
#define GL_TEXTURE_WRAP_T         0x2803
#define GL_NEAREST                0x2600
#define GL_CLAMP_TO_EDGE          0x812F
#define GL_VERTEX_SHADER          0x8B31
#define GL_FRAGMENT_SHADER        0x8B30
#define GL_ARRAY_BUFFER           0x8892
#define GL_ARRAY_BUFFER_BINDING   0x8894
#define GL_CURRENT_PROGRAM        0x8B8D
#define GL_ACTIVE_TEXTURE         0x84E0
#define GL_TEXTURE_BINDING_2D     0x8069
#define GL_VIEWPORT               0x0BA2
#define GL_SCISSOR_TEST           0x0C11
#define GL_BLEND                  0x0BE2
#define GL_DEPTH_TEST             0x0B71
#define GL_CULL_FACE              0x0B44
#define GL_STENCIL_TEST           0x0B90
#define GL_COLOR_WRITEMASK        0x0C23
#define GL_FLOAT                  0x1406
#define GL_TRIANGLE_STRIP         0x0005
#define GL_VERTEX_ARRAY_BINDING   0x85B5
#define GL_SAMPLER_BINDING        0x8919
#define GL_UNPACK_ALIGNMENT       0x0CF5
#define GL_VERTEX_ATTRIB_ARRAY_ENABLED 0x8622
#define GL_VERTEX_ATTRIB_ARRAY_SIZE    0x8623
#define GL_VERTEX_ATTRIB_ARRAY_STRIDE  0x8624
#define GL_VERTEX_ATTRIB_ARRAY_TYPE    0x8625
#define GL_VERTEX_ATTRIB_ARRAY_NORMALIZED 0x886A
#define GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING 0x889F
#define GL_VERTEX_ATTRIB_ARRAY_POINTER 0x8645

#define F(ret, name, args) static ret (*p_##name) args
F(void, glBindFramebuffer, (GLenum, GLuint));
F(void, glGetIntegerv, (GLenum, GLint *));
F(void, glGenFramebuffers, (GLsizei, GLuint *));
F(void, glDeleteFramebuffers, (GLsizei, const GLuint *));
F(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint));
F(void, glGenRenderbuffers, (GLsizei, GLuint *));
F(void, glDeleteRenderbuffers, (GLsizei, const GLuint *));
F(void, glBindRenderbuffer, (GLenum, GLuint));
F(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei));
F(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint));
F(GLenum, glCheckFramebufferStatus, (GLenum));
F(void, glGenTextures, (GLsizei, GLuint *));
F(void, glDeleteTextures, (GLsizei, const GLuint *));
F(void, glBindTexture, (GLenum, GLuint));
F(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *));
F(void, glTexParameteri, (GLenum, GLenum, GLint));
F(void, glActiveTexture, (GLenum));
F(GLuint, glCreateShader, (GLenum));
F(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *));
F(void, glCompileShader, (GLuint));
F(GLuint, glCreateProgram, (void));
F(void, glAttachShader, (GLuint, GLuint));
F(void, glBindAttribLocation, (GLuint, GLuint, const GLchar *));
F(void, glLinkProgram, (GLuint));
F(void, glUseProgram, (GLuint));
F(GLint, glGetUniformLocation, (GLuint, const GLchar *));
F(void, glUniform1i, (GLint, GLint));
F(void, glGenBuffers, (GLsizei, GLuint *));
F(void, glBindBuffer, (GLenum, GLuint));
F(void, glBufferData, (GLenum, ptrdiff_t, const void *, GLenum));
F(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *));
F(void, glEnableVertexAttribArray, (GLuint));
F(void, glDisableVertexAttribArray, (GLuint));
F(void, glGetVertexAttribiv, (GLuint, GLenum, GLint *));
F(void, glGetVertexAttribPointerv, (GLuint, GLenum, void **));
F(void, glViewport, (GLint, GLint, GLsizei, GLsizei));
F(void, glEnable, (GLenum));
F(void, glDisable, (GLenum));
F(GLboolean, glIsEnabled, (GLenum));
F(void, glColorMask, (GLboolean, GLboolean, GLboolean, GLboolean));
F(void, glGetBooleanv, (GLenum, GLboolean *));
F(void, glDrawArrays, (GLenum, GLint, GLsizei));
F(void, glBindVertexArray, (GLuint));
F(void, glBindSampler, (GLuint, GLuint));

static void *gles;

static void *real(const char *name)
{
	void *p = dlsym(RTLD_NEXT, name);

	if (!p) {
		if (!gles) gles = dlopen("libGLESv2.so.2", RTLD_LAZY);
		if (!gles) gles = dlopen("libGLESv2.so", RTLD_LAZY);
		if (gles) p = dlsym(gles, name);
	}
	return p;
}

static int loaded;

static void load(void)
{
#define L(name) p_##name = real(#name)
	if (loaded) return;
	loaded = 1;
	L(glBindFramebuffer); L(glGetIntegerv); L(glGenFramebuffers); L(glDeleteFramebuffers);
	L(glFramebufferTexture2D); L(glGenRenderbuffers); L(glDeleteRenderbuffers);
	L(glBindRenderbuffer); L(glRenderbufferStorage); L(glFramebufferRenderbuffer);
	L(glCheckFramebufferStatus); L(glGenTextures); L(glDeleteTextures); L(glBindTexture);
	L(glTexImage2D); L(glTexParameteri); L(glActiveTexture); L(glCreateShader);
	L(glShaderSource); L(glCompileShader); L(glCreateProgram); L(glAttachShader);
	L(glBindAttribLocation); L(glLinkProgram); L(glUseProgram); L(glGetUniformLocation);
	L(glUniform1i); L(glGenBuffers); L(glBindBuffer); L(glBufferData);
	L(glVertexAttribPointer); L(glEnableVertexAttribArray); L(glDisableVertexAttribArray);
	L(glGetVertexAttribiv); L(glGetVertexAttribPointerv); L(glViewport); L(glEnable);
	L(glDisable); L(glIsEnabled); L(glColorMask); L(glGetBooleanv); L(glDrawArrays);
	L(glBindVertexArray); L(glBindSampler);
#undef L
}

/* The app's default framebuffer, when one is ours; 0 = pass everything on. */
static GLuint fbo, tex, rb, prog, vbo;
static int lw, lh;
static int off;   /* SDL's renderer has the window: it turns its own drawing */
static int via_egl;   /* our eglSwapBuffers saw the swap: SDL's hook stands aside */

static void teardown(void)
{
	if (!fbo) return;
	p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
	p_glDeleteFramebuffers(1, &fbo);
	p_glDeleteTextures(1, &tex);
	p_glDeleteRenderbuffers(1, &rb);
	fbo = tex = rb = 0;
}

void glrot_disable(void)
{
	load();
	off = 1;
	teardown();
}

void glrot_make_current(int w, int h)
{
	GLint t = 0;

	load();
	if (off || !p_glGenFramebuffers || !p_glCheckFramebufferStatus) return;
	if (fbo && w == lw && h == lh) {
		p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		return;
	}
	teardown();
	lw = w; lh = h;
	p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &t);
	p_glGenTextures(1, &tex);
	p_glBindTexture(GL_TEXTURE_2D, tex);
	p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	p_glBindTexture(GL_TEXTURE_2D, (GLuint)t);
	p_glGenRenderbuffers(1, &rb);
	p_glBindRenderbuffer(GL_RENDERBUFFER, rb);
	p_glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
	p_glGenFramebuffers(1, &fbo);
	p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb);
	p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb);
	if (p_glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		fprintf(stderr, "glrot: framebuffer incomplete, drawing unturned\n");
		teardown();
		return;
	}
	fprintf(stderr, "glrot: %dx%d drawn turned\n", w, h);
}

static void make_prog(void)
{
	static const char *vs =
		"attribute vec2 p; attribute vec2 t; varying vec2 v;\n"
		"void main() { v = t; gl_Position = vec4(p, 0.0, 1.0); }\n";
	static const char *fs =
		"precision mediump float; varying vec2 v; uniform sampler2D s;\n"
		"void main() { gl_FragColor = texture2D(s, v); }\n";
	/* Panel NDC (X,Y) shows logical texel u = (Y+1)/2, v = (1-X)/2: the
	 * FBO's GL rows run bottom-up, the panel's turn is (x,y) -> (y, 639-x). */
	static const GLfloat quad[] = {
		-1, -1, 0, 1,
		 1, -1, 0, 0,
		-1,  1, 1, 1,
		 1,  1, 1, 0,
	};
	GLuint v = p_glCreateShader(GL_VERTEX_SHADER), f = p_glCreateShader(GL_FRAGMENT_SHADER);

	p_glShaderSource(v, 1, &vs, NULL); p_glCompileShader(v);
	p_glShaderSource(f, 1, &fs, NULL); p_glCompileShader(f);
	prog = p_glCreateProgram();
	p_glAttachShader(prog, v); p_glAttachShader(prog, f);
	p_glBindAttribLocation(prog, 0, "p");
	p_glBindAttribLocation(prog, 1, "t");
	p_glLinkProgram(prog);
	p_glGenBuffers(1, &vbo);
	p_glBindBuffer(GL_ARRAY_BUFFER, vbo);
	p_glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, 0x88E4 /* GL_STATIC_DRAW */);
}

/* Before the swap (after = 0): the frame onto the panel, turned, with the
 * app's state as it was afterwards. After it (after = 1): ours bound again. */
static void turn(void);

void glrot_swap(int after)
{
	if (!fbo || via_egl) return;
	if (after) { p_glBindFramebuffer(GL_FRAMEBUFFER, fbo); return; }
	turn();
}

static void turn(void)
{
	struct { GLint en, size, stride, type, norm, buf; void *ptr; } va[2];
	GLint cur_prog, abuf, atex, tex0, vp[4], vao = 0, samp = 0, i;
	GLboolean sc, bl, dt, cf, st, cm[4];

	p_glGetIntegerv(GL_CURRENT_PROGRAM, &cur_prog);
	p_glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf);
	p_glGetIntegerv(GL_ACTIVE_TEXTURE, &atex);
	if (p_glBindVertexArray) p_glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	if (vao) p_glBindVertexArray(0);
	p_glActiveTexture(GL_TEXTURE0);
	p_glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex0);
	if (p_glBindSampler) { p_glGetIntegerv(GL_SAMPLER_BINDING, &samp); if (samp) p_glBindSampler(0, 0); }
	p_glGetIntegerv(GL_VIEWPORT, vp);
	sc = p_glIsEnabled(GL_SCISSOR_TEST); bl = p_glIsEnabled(GL_BLEND);
	dt = p_glIsEnabled(GL_DEPTH_TEST); cf = p_glIsEnabled(GL_CULL_FACE);
	st = p_glIsEnabled(GL_STENCIL_TEST);
	p_glGetBooleanv(GL_COLOR_WRITEMASK, cm);
	for (i = 0; i < 2; i++) {
		p_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &va[i].en);
		p_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_SIZE, &va[i].size);
		p_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &va[i].stride);
		p_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_TYPE, &va[i].type);
		p_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &va[i].norm);
		p_glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &va[i].buf);
		p_glGetVertexAttribPointerv(i, GL_VERTEX_ATTRIB_ARRAY_POINTER, &va[i].ptr);
	}

	if (!prog) make_prog();
	p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
	p_glViewport(0, 0, lh, lw);
	p_glDisable(GL_SCISSOR_TEST); p_glDisable(GL_BLEND); p_glDisable(GL_DEPTH_TEST);
	p_glDisable(GL_CULL_FACE); p_glDisable(GL_STENCIL_TEST);
	p_glColorMask(1, 1, 1, 1);
	p_glUseProgram(prog);
	p_glUniform1i(p_glGetUniformLocation(prog, "s"), 0);
	p_glBindTexture(GL_TEXTURE_2D, tex);
	p_glBindBuffer(GL_ARRAY_BUFFER, vbo);
	p_glEnableVertexAttribArray(0);
	p_glEnableVertexAttribArray(1);
	p_glVertexAttribPointer(0, 2, GL_FLOAT, 0, 16, (void *)0);
	p_glVertexAttribPointer(1, 2, GL_FLOAT, 0, 16, (void *)8);
	p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

	for (i = 0; i < 2; i++) {
		p_glBindBuffer(GL_ARRAY_BUFFER, (GLuint)va[i].buf);
		p_glVertexAttribPointer(i, va[i].size, (GLenum)va[i].type, (GLboolean)va[i].norm,
		                        va[i].stride, va[i].ptr);
		if (va[i].en) p_glEnableVertexAttribArray(i); else p_glDisableVertexAttribArray(i);
	}
	p_glBindBuffer(GL_ARRAY_BUFFER, (GLuint)abuf);
	p_glBindTexture(GL_TEXTURE_2D, (GLuint)tex0);
	p_glActiveTexture((GLenum)atex);
	if (samp) p_glBindSampler(0, (GLuint)samp);
	if (vao) p_glBindVertexArray((GLuint)vao);
	p_glUseProgram((GLuint)cur_prog);
	p_glViewport(vp[0], vp[1], vp[2], vp[3]);
	p_glColorMask(cm[0], cm[1], cm[2], cm[3]);
	if (sc) p_glEnable(GL_SCISSOR_TEST);
	if (bl) p_glEnable(GL_BLEND);
	if (dt) p_glEnable(GL_DEPTH_TEST);
	if (cf) p_glEnable(GL_CULL_FACE);
	if (st) p_glEnable(GL_STENCIL_TEST);
}

/* The app's framebuffer 0 is ours; its own framebuffers are its own. */
void glBindFramebuffer(GLenum target, GLuint id)
{
	load();
	p_glBindFramebuffer(target, id == 0 && fbo ? fbo : id);
}

void glGetIntegerv(GLenum pname, GLint *v)
{
	load();
	p_glGetIntegerv(pname, v);
	if (fbo && (pname == GL_FRAMEBUFFER_BINDING || pname == GL_READ_FRAMEBUFFER_BINDING) &&
	    (GLuint)*v == fbo)
		*v = 0;
}

/* gl4es's swap, after its last flush: the frame turned, then the real swap. */
typedef void *EGLDisplay, *EGLSurface;
unsigned int eglSwapBuffers(EGLDisplay dpy, EGLSurface surf)
{
	static unsigned int (*p_swap)(EGLDisplay, EGLSurface);
	unsigned int r;

	if (!p_swap) p_swap = (unsigned int (*)(EGLDisplay, EGLSurface))dlsym(RTLD_NEXT, "eglSwapBuffers");
	if (!fbo) return p_swap(dpy, surf);
	via_egl = 1;
	turn();
	r = p_swap(dpy, surf);
	p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	return r;
}

void *glrot_getproc(const char *name)
{
	/* SDL's GL library is gl4es: the game keeps gl4es's functions. */
	if (!name || getenv("SDL_VIDEO_GL_DRIVER")) return NULL;
	if (!__builtin_strcmp(name, "glBindFramebuffer")) return (void *)glBindFramebuffer;
	if (!__builtin_strcmp(name, "glGetIntegerv")) return (void *)glGetIntegerv;
	return NULL;
}
