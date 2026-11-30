/* Shims so lwfinger/rtl8xxxu (kernel 5.6..6.8) builds on the H700 vendor 4.9.170 (plorpos-7ny.46). */
#ifndef RTL8XXXU_COMPAT49_H
#define RTL8XXXU_COMPAT49_H
#include <linux/types.h>
#include <linux/kernel.h>
#include <asm/byteorder.h>

#ifndef fallthrough
#define fallthrough do {} while (0)
#include <linux/leds.h>
#ifndef LED_ON
#define LED_ON LED_FULL
#endif
#endif

/* Masks are constants; ctz gives the field shift (what <linux/bitfield.h> does later). */
#define compat_shf(m)		((unsigned int)__builtin_ctzll(m))
#define u32_get_bits(v, m)	((u32)(((v) & (m)) >> compat_shf(m)))
#define u8p_replace_bits(p, val, m) \
	(*(p) = (u8)((*(p) & ~(m)) | (((u32)(val) << compat_shf(m)) & (m))))
#define u32p_replace_bits(p, val, m) \
	(*(p) = (u32)((*(p) & ~(m)) | (((u32)(val) << compat_shf(m)) & (m))))
#define u8_get_bits(v, m)	((u8)(((v) & (m)) >> compat_shf(m)))
#define le32_encode_bits(v, m)	cpu_to_le32((((u32)(v)) << compat_shf(m)) & (m))
#include <linux/leds.h>
#ifndef LED_ON
#define LED_ON LED_FULL
#endif
#endif
