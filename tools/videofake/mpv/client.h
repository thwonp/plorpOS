/* SPDX-License-Identifier: MIT */
/* As much of libmpv's interface as src/video/player.c uses, for
 * tools/video-play-check.c, which plays the part of mpv. The values are this
 * file's own; no device's build sees it. */
#ifndef FAKE_MPV_CLIENT_H
#define FAKE_MPV_CLIENT_H

#include <stdint.h>

typedef struct mpv_handle mpv_handle;
typedef enum { MPV_FORMAT_NONE, MPV_FORMAT_STRING, MPV_FORMAT_FLAG, MPV_FORMAT_INT64, MPV_FORMAT_DOUBLE,
               MPV_FORMAT_NODE, MPV_FORMAT_NODE_ARRAY, MPV_FORMAT_NODE_MAP } mpv_format;
typedef struct mpv_node {
	union { char *string; int flag; int64_t int64; double double_; struct mpv_node_list *list; } u;
	mpv_format format;
} mpv_node;
typedef struct mpv_node_list { int num; mpv_node *values; char **keys; } mpv_node_list;

typedef enum { MPV_EVENT_NONE, MPV_EVENT_SHUTDOWN, MPV_EVENT_LOG_MESSAGE, MPV_EVENT_END_FILE,
               MPV_EVENT_FILE_LOADED, MPV_EVENT_PLAYBACK_RESTART, MPV_EVENT_HOOK,
               MPV_EVENT_SET_PROPERTY_REPLY } mpv_event_id;
typedef enum { MPV_END_FILE_REASON_EOF, MPV_END_FILE_REASON_STOP, MPV_END_FILE_REASON_ERROR } mpv_end_file_reason;
enum { MPV_ERROR_UNKNOWN_FORMAT = -17 };
typedef struct { mpv_event_id event_id; int error; uint64_t reply_userdata; void *data; } mpv_event;
typedef struct { mpv_end_file_reason reason; int error; } mpv_event_end_file;
typedef struct { const char *prefix, *level, *text; } mpv_event_log_message;
typedef struct { const char *name; uint64_t id; } mpv_event_hook;

mpv_handle *mpv_create(void);
int mpv_initialize(mpv_handle *);
void mpv_terminate_destroy(mpv_handle *);
const char *mpv_error_string(int);
void mpv_free(void *);
int mpv_set_option_string(mpv_handle *, const char *, const char *);
int mpv_set_property_string(mpv_handle *, const char *, const char *);
int mpv_set_property_async(mpv_handle *, uint64_t, const char *, mpv_format, void *);
int mpv_get_property(mpv_handle *, const char *, mpv_format, void *);
char *mpv_get_property_string(mpv_handle *, const char *);
int mpv_command_string(mpv_handle *, const char *);
int mpv_command_async(mpv_handle *, uint64_t, const char **);
int mpv_command_node_async(mpv_handle *, uint64_t, mpv_node *);
int mpv_request_log_messages(mpv_handle *, const char *);
mpv_event *mpv_wait_event(mpv_handle *, double);
void mpv_wakeup(mpv_handle *);
int mpv_hook_add(mpv_handle *, uint64_t, const char *, int);
int mpv_hook_continue(mpv_handle *, uint64_t);

#endif
