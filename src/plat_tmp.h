/* SPDX-License-Identifier: MIT */
/* Where sockets and throwaway files go, as a string literal so it joins with
 * the rest of a path. An Android app has no /tmp it may write. */
#ifndef PLAT_TMP_H
#define PLAT_TMP_H
#ifndef PLAT_TMP
#if defined(PLATFORM_ANDROID)
#define PLAT_TMP "/data/data/com.plorpdroid.android/files/run"
#else
#define PLAT_TMP "/tmp"
#endif
#endif
#endif
