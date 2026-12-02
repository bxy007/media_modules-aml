/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef _VDEC_HDR_STATIC_CONFIG_H
#define _VDEC_HDR_STATIC_CONFIG_H

#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/string.h>

#include "config_parser.h"

static inline bool vdec_config_xy(const char *config, const char *x, const char *y,
				  u32 xy[2])
{
	int a, b;

	if (get_config_int(config, x, &a) || get_config_int(config, y, &b) ||
	    a < 0 || a > 50000 || b < 0 || b > 50000 ||
	    a + b == 0 || a + b > 50001)
		return false;
	xy[0] = a;
	xy[1] = b;
	return true;
}

static inline bool vdec_config_luminance(const char *config, u32 luminance[2])
{
	int peak, minimum;

	if (get_config_int(config, "mMaxDL", &peak) || peak <= 0 || peak > 100000000 ||
	    get_config_int(config, "mMinDL", &minimum) ||
	    minimum < 0 || minimum > 65535 || minimum > peak)
		return false;
	luminance[0] = peak;
	luminance[1] = minimum;
	return true;
}

static inline bool vdec_parse_hdr_static_config_key(const char *config, const char *key,
					struct vframe_master_display_colour_s *seed)
{
	int present = 0, cll = 0, fall = 0;
	bool legacy_cll;

	memset(seed, 0, sizeof(*seed));
	if (get_config_int(config, key, &present) || present != 1)
		return false;

	if (vdec_config_xy(config, "mG.x", "mG.y", seed->primaries[0]) &&
	    vdec_config_xy(config, "mB.x", "mB.y", seed->primaries[1]) &&
	    vdec_config_xy(config, "mR.x", "mR.y", seed->primaries[2]) &&
	    vdec_config_xy(config, "mW.x", "mW.y", seed->white_point) &&
	    vdec_config_luminance(config, seed->luminance)) {
		seed->present_flag = 1;
	} else {
		memset(seed, 0, sizeof(*seed));
	}

	legacy_cll = get_config_int(config, "mCLLPresent", &present) != 0;
	if (get_config_int(config, "mMaxCLL", &cll))
		cll = 0;
	if (get_config_int(config, "mMaxFALL", &fall))
		fall = 0;
	cll = cll > 0 && cll <= 65535 ? cll : 0;
	fall = fall > 0 && fall <= 65535 ? fall : 0;
	if ((legacy_cll || present == 1) && (cll || fall)) {
		seed->content_light_level.max_content = cll;
		seed->content_light_level.max_pic_average = fall;
		seed->content_light_level.present_flag = 1;
	}
	return true;
}

static inline bool vdec_parse_hdr_static_config(const char *config,
					struct vframe_master_display_colour_s *seed)
{
	return vdec_parse_hdr_static_config_key(config, "HDRStaticInfo", seed);
}

#endif
