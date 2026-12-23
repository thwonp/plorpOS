/* SPDX-License-Identifier: MIT */
/* The picture turned on an upright panel, the Zero 40's: mpv draws into a
 * texture as wide as the panel is high, and that is laid on its side. The
 * subtitles and the display turn with it, which video-rotate would leave
 * upright. mpv wants the GL state left as it began. */
#include <SDL.h>
#define SDL_USE_BUILTIN_OPENGL_DEFINITIONS   /* the release toolchain has no GLES headers */
#include <SDL_opengles2.h>

#include "player.h"

#define GL_ALL(X) X(ActiveTexture) X(AttachShader) X(BindAttribLocation) X(BindBuffer) \
	X(BindFramebuffer) X(BindTexture) X(CompileShader) X(CreateProgram) X(CreateShader) \
	X(DisableVertexAttribArray) X(DrawArrays) X(EnableVertexAttribArray) X(FramebufferTexture2D) \
	X(GenFramebuffers) X(GenTextures) X(LinkProgram) X(ShaderSource) X(TexImage2D) X(TexParameteri) \
	X(UseProgram) X(VertexAttribPointer) X(Viewport)

/* By way of SDL, as mpv's are: the device builds link no GLES. */
#define X(n) __typeof__(&gl##n) n;
static struct { GL_ALL(X) } gl;
#undef X

static GLuint tex, fbo, prog;

static bool gl_load(void)
{
	bool all = true;

#define X(n) if (!(gl.n = (__typeof__(gl.n))SDL_GL_GetProcAddress("gl" #n))) all = false;
	GL_ALL(X)
#undef X
	return all;
}

static GLuint shader(GLenum kind, const char *src)
{
	GLuint s = gl.CreateShader(kind);

	gl.ShaderSource(s, 1, &src, NULL);
	gl.CompileShader(s);
	return s;
}

unsigned vp_turn_begin(int w, int h)
{
	static int tw, th;

	if (!prog) {
		if (!gl_load()) return 0;
		prog = gl.CreateProgram();
		gl.AttachShader(prog, shader(GL_VERTEX_SHADER,
			"attribute vec2 p; attribute vec2 t; varying vec2 v;"
			"void main() { v = t; gl_Position = vec4(p, 0.0, 1.0); }"));
		gl.AttachShader(prog, shader(GL_FRAGMENT_SHADER,
			"precision mediump float; varying vec2 v; uniform sampler2D s;"
			"void main() { gl_FragColor = vec4(texture2D(s, v).rgb, 1.0); }"));
		gl.BindAttribLocation(prog, 0, "p");
		gl.BindAttribLocation(prog, 1, "t");
		gl.LinkProgram(prog);
		gl.GenTextures(1, &tex);
		gl.GenFramebuffers(1, &fbo);
	}
	if (tw != w || th != h) {
		tw = w;
		th = h;
		gl.BindTexture(GL_TEXTURE_2D, tex);
		gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		gl.BindTexture(GL_TEXTURE_2D, 0);
		gl.BindFramebuffer(GL_FRAMEBUFFER, fbo);
		gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
		gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
	}
	return fbo;
}

void vp_turn_end(int w, int h, vp_turn t)
{
	/* The window's corners, and where in the picture each lies: its foot is
	 * the window's right side when its top points left. */
	static const GLfloat at[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
	static const GLfloat left[] = { 0, 1, 0, 0, 1, 1, 1, 0 }, right[] = { 1, 0, 1, 1, 0, 0, 0, 1 };

	if (!prog) return;
	gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
	gl.Viewport(0, 0, w, h);
	gl.UseProgram(prog);
	gl.ActiveTexture(GL_TEXTURE0);
	gl.BindTexture(GL_TEXTURE_2D, tex);
	gl.BindBuffer(GL_ARRAY_BUFFER, 0);
	gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, at);
	gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, t == VP_LEFT ? left : right);
	gl.EnableVertexAttribArray(0);
	gl.EnableVertexAttribArray(1);
	gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	gl.DisableVertexAttribArray(0);
	gl.DisableVertexAttribArray(1);
	gl.BindTexture(GL_TEXTURE_2D, 0);
	gl.UseProgram(0);
}
