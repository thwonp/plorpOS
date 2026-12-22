/* SPDX-License-Identifier: MIT */
#ifndef VIDEO_HOST_H
#define VIDEO_HOST_H
/* The desktop build's stand-ins for a device (host.c). */
void host_size(int *w, int *h);        /* VIDEO_SIZE=640x480 */
void host_frame(int w, int h);         /* before the swap: a screenshot asked for */
void host_idle(int w, int h);          /* no new frame: the same, of the last one */
#endif
