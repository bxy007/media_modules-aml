/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef AML_AVS_FRAME_H
#define AML_AVS_FRAME_H

#include <linux/kernel.h>
#include <linux/math64.h>
#include <linux/amlogic/media/vfm/vframe.h>

struct avs_pts {
	u32 pts;
	u64 us;
	bool valid;
};

static inline void avs_set_pts(struct vframe_s *vf, struct avs_pts pts)
{
	vf->pts = pts.valid ? pts.pts : 0;
	vf->pts_us64 = pts.valid ? pts.us : 0;
	if (pts.valid)
		vf->flag |= VFRAME_FLAG_PTS_VALID;
	else
		vf->flag &= ~VFRAME_FLAG_PTS_VALID;
}

static inline struct avs_pts avs_advance_pts(struct avs_pts pts, u32 duration)
{
	if (pts.valid) {
		pts.pts += duration - (duration >> 4);
		pts.us += div_u64((u64)duration * 1000000, 96000);
	}
	return pts;
}

static inline struct avs_pts avs_stream_pts(struct avs_pts *next,
	struct avs_pts checked, bool repeat, bool intra, u32 duration)
{
	struct avs_pts pts = checked.valid ? checked : *next;

	*next = repeat && (!checked.valid || intra) ?
		avs_advance_pts(pts, duration) : (struct avs_pts){};
	return pts;
}

static inline void avs_set_ratio(struct vframe_s *vf, u32 pixel_ratio, u32 ratio)
{
	u64 scale_num = ratio, scale_den = 1;
	u64 dar_num = vf->width, dar_den = vf->height;
	u64 sar_w, sar_h, ar;

	if ((ratio >> 16) && (ratio & 0xffff)) {
		scale_num = (u64)(ratio & 0xffff) * 0x100;
		scale_den = ratio >> 16;
	}

	if (!ratio || pixel_ratio == 3) {
		dar_num = 16;
		dar_den = 9;
	} else if (pixel_ratio == 2) {
		dar_num = 4;
		dar_den = 3;
	} else if (pixel_ratio == 4) {
		dar_num = 221;
		dar_den = 100;
	}

	if (ratio) {
		dar_num *= scale_den * 0x100;
		dar_den *= scale_num;
	}
	/* DIV_ROUND_CLOSEST_ULL takes a u32 divisor in this kernel. */
	ar = div64_u64(dar_den * 0x100 + dar_num / 2, dar_num);
	ar = clamp_t(u64, ar, 1, DISP_RATIO_ASPECT_RATIO_MAX);
	vf->ratio_control = (u32)ar << DISP_RATIO_ASPECT_RATIO_BIT;

	sar_w = dar_num * vf->height;
	sar_h = dar_den * vf->width;
	/* Reduce in 64 bits before narrowing to the vframe fields. */
	{
		u64 a = sar_w, b = sar_h;

		while (b) {
			u64 rem;

			div64_u64_rem(a, b, &rem);
			a = b;
			b = rem;
		}
		sar_w = div64_u64(sar_w, a);
		sar_h = div64_u64(sar_h, a);
	}
	while (sar_w > 0xffff || sar_h > 0xffff) {
		sar_w = (sar_w + 1) >> 1;
		sar_h = (sar_h + 1) >> 1;
	}
	vf->sar_width = (u32)sar_w;
	vf->sar_height = (u32)sar_h;
}

#endif
