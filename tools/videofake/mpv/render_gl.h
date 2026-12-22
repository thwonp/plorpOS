/* SPDX-License-Identifier: MIT */
/* See client.h beside this. */
#ifndef FAKE_MPV_RENDER_GL_H
#define FAKE_MPV_RENDER_GL_H

#include "client.h"

typedef struct mpv_render_context mpv_render_context;
typedef struct { int type; void *data; } mpv_render_param;
enum { MPV_RENDER_PARAM_INVALID, MPV_RENDER_PARAM_API_TYPE, MPV_RENDER_PARAM_OPENGL_INIT_PARAMS,
       MPV_RENDER_PARAM_OPENGL_FBO, MPV_RENDER_PARAM_FLIP_Y, MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME,
       MPV_RENDER_PARAM_SKIP_RENDERING };
#define MPV_RENDER_API_TYPE_OPENGL "opengl"
enum { MPV_RENDER_UPDATE_FRAME = 1 };
typedef struct { void *(*get_proc_address)(void *, const char *); void *get_proc_address_ctx; } mpv_opengl_init_params;
typedef struct { int fbo, w, h, internal_format; } mpv_opengl_fbo;

int mpv_render_context_create(mpv_render_context **, mpv_handle *, mpv_render_param *);
void mpv_render_context_free(mpv_render_context *);
void mpv_render_context_set_update_callback(mpv_render_context *, void (*)(void *), void *);
uint64_t mpv_render_context_update(mpv_render_context *);
int mpv_render_context_render(mpv_render_context *, mpv_render_param *);
void mpv_render_context_report_swap(mpv_render_context *);

#endif
