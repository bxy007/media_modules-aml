/* SPDX-License-Identifier: GPL-2.0 */
/*
 * From the repository root:
 * gcc -std=gnu89 -Wall -Wextra -Werror -Wdeclaration-after-statement \
 *     -fsanitize=address,undefined \
 *     drivers/frame_provider/decoder/avs2/selftest/avs2_bufmgr_test.c \
 *     -o /tmp/avs2_bufmgr_test && /tmp/avs2_bufmgr_test
 */
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Kernel compatibility for the production buffer manager on the host. */
typedef int32_t s32;
typedef int64_t s64;
typedef uint32_t u32;
typedef uint64_t u64;

struct canvas_config_s {
	u32 phy_addr;
	u32 width;
	u32 height;
	u32 block_mode;
	u32 endian;
};

#define READ_ONCE(x) __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define WRITE_ONCE(x, val) __atomic_store_n(&(x), (val), __ATOMIC_RELAXED)
#define smp_load_acquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define smp_store_release(p, val) __atomic_store_n((p), (val), __ATOMIC_RELEASE)
#define swap(a, b) do { typeof(a) tmp = (a); (a) = (b); (b) = tmp; } while (0)

static void printk(const char *fmt, ...)
{
	(void)fmt;
}

#include "../avs2_bufmgr.c"

#undef assert
#include <assert.h>

bool is_avs2_print_param(void)
{
	return false;
}

bool is_avs2_print_bufmgr_detail(void)
{
	return false;
}

static void init_decoder(struct avs2_decoder *dec, int pool_size)
{
	init_avs2_decoder(dec);
	dec->ref_maxbuffer = pool_size;
	dec->param.p.horizontal_size = 1920;
	dec->param.p.vertical_size = 1080;
	dec->param.p.lcu_size = 6;
	dec->param.p.progressive_sequence = 1;
	dec->param.p.progressive_frame = 1;
	dec->param.p.chroma_format = 1;
	dec->param.p.low_delay = 1;
}

static void init_dpb(struct avs2_decoder *dec, int pool_size)
{
	init_decoder(dec, pool_size);
	avs2_prepare_header(dec, SEQUENCE_HEADER_CODE);
	assert(avs2_init_global_buffers(dec) == 0);
}

static int free_slots(const struct avs2_decoder *dec)
{
	int free = 0;
	int i;

	for (i = 0; i < dec->ref_maxbuffer; i++)
		free += avs2_slot_free(&dec->frm_pool[i]);

	return free;
}

static void seed_ref(struct avs2_frame_s *pic, int coi, int poi)
{
	pic->imgcoi_ref = coi;
	pic->imgtr_fwRefDistance = poi;
	pic->refered_by_others = 1;
	pic->temporal_id = 2;
}

static int begin_picture(struct avs2_decoder *dec, int start_code, int doi)
{
	dec->param.p.coding_order = doi;
	avs2_prepare_header(dec, start_code);
	return avs2_process_header(dec);
}

static void finish_picture(struct avs2_decoder *dec)
{
	assert(avs2_post_process(dec) == 0);
	dec->hc.cur_pic = NULL;
}

static void discard_display_queue(struct avs2_decoder *dec)
{
	struct avs2_frame_s *pic;

	while ((pic = avs2_next_display_pic(dec)))
		avs2_drop_display(pic);
}

static void assert_retired(const struct avs2_frame_s *pic)
{
	assert(pic->imgcoi_ref == AVS2_INVALID_COI);
	assert(pic->refered_by_others == 0);
	assert(pic->temporal_id == -1);
	if (pic->is_output == -1)
		assert(pic->imgtr_fwRefDistance == AVS2_INVALID_POI);
}

/* Fully occupied short-GOP states with independent display and scene holds. */
static void test_saturated_wrap_snapshot(bool with_scene)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *held;
	struct avs2_frame_s *scene;
	int i;

	init_dpb(&dec, REF_MAXBUFFER);
	for (i = 0; i < dec.ref_maxbuffer; i++) {
		int doi = 2 + i;

		if (with_scene && i < 10)
			doi -= AVS2_DOI_CYCLE;
		seed_ref(&dec.frm_pool[i], doi, doi);
	}
	held = &dec.frm_pool[4];
	held->vf_ref = 1;
	scene = &dec.frm_pool[19];
	if (with_scene) {
		scene->bg_flag = 1;
		dec.f_bg = scene;
	}
	assert(free_slots(&dec) == 0);

	dec.img.PrevPicDistanceLsb = 24;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == SOP);
	assert(dec.hc.total_frames == 1);
	for (i = 0; i < dec.ref_maxbuffer; i++) {
		if (&dec.frm_pool[i] != dec.hc.cur_pic)
			assert_retired(&dec.frm_pool[i]);
	}
	assert(held->vf_ref == 1 && avs2_slot_vf_only(held));
	assert(scene->bg_flag == with_scene);
	assert(dec.f_bg == (with_scene ? scene : NULL));
	avs2_discard_picture(&dec);
	assert(free_slots(&dec) == REF_MAXBUFFER - 1 - with_scene);
}

struct dpb_dump_entry {
	int index;
	int imgcoi_ref;
	int imgtr;
	int refered;
	u32 pre;
	int is_out;
	int bg;
	int vf_ref;
};

static void replay_dpb_wrap(const struct dpb_dump_entry *dump, int count,
			    int reuse_index, int free_after_wrap)
{
	struct avs2_decoder dec;
	int i;

	init_dpb(&dec, count);
	for (i = 0; i < count; i++) {
		const struct dpb_dump_entry *entry = &dump[i];
		struct avs2_frame_s *pic = &dec.frm_pool[entry->index];

		dec.fref[i] = pic;
		pic->imgcoi_ref = entry->imgcoi_ref;
		pic->imgtr_fwRefDistance = entry->imgtr;
		pic->refered_by_others = entry->refered;
		pic->to_prepare_disp = entry->pre;
		pic->is_output = entry->is_out;
		pic->bg_flag = entry->bg;
		pic->vf_ref = entry->vf_ref;
	}
	assert(free_slots(&dec) == 1);
	assert(avs2_slot_free(&dec.frm_pool[15]));

	/* Exercise a 24-to-0 DOI wrap from the captured DPB state. */
	dec.img.PrevPicDistanceLsb = 24;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == SOP);
	assert(dec.hc.total_frames == 1);
	assert(dec.hc.cur_pic == &dec.frm_pool[reuse_index]);
	assert(free_slots(&dec) == free_after_wrap - 1);
	avs2_discard_picture(&dec);
	assert(free_slots(&dec) == free_after_wrap);

	for (i = 0; i < count; i++) {
		const struct dpb_dump_entry *entry = &dump[i];
		const struct avs2_frame_s *pic = dec.fref[i];

		assert(pic->index == entry->index);
		assert(pic->to_prepare_disp == entry->pre);
		assert(pic->is_output == entry->is_out);
		assert(pic->bg_flag == entry->bg);
		assert(pic->vf_ref == entry->vf_ref);
		assert(avs2_slot_vf_only(pic) == (entry->is_out == -1 && entry->vf_ref > 0));
		if (entry->imgcoi_ref < -AVS2_DOI_CYCLE) {
			assert(pic->imgcoi_ref == entry->imgcoi_ref);
			assert(pic->imgtr_fwRefDistance == entry->imgtr);
			assert(pic->refered_by_others == entry->refered);
		} else {
			assert_retired(pic);
			if (entry->is_out == 1)
				assert(pic->imgtr_fwRefDistance == entry->imgtr - AVS2_DOI_CYCLE);
		}
	}
}

static void test_captured_dpb_wraps(void)
{
	/* GT1 Mini (S905X2), dec_frm 510, free_buf_count 1. */
	static const struct dpb_dump_entry gt1_mini[] = {
		/* index, imgcoi_ref, imgtr, refered, pre, is_out, bg, vf_ref */
		{  1,    2,    2,  1, 0,  1, 0, 0 },
		{  2,    3,    2,  1, 0,  1, 0, 0 },
		{  9,    0,    0,  1, 0, -1, 0, 0 },
		{  8, -238, -236,  1, 0, -1, 0, 0 },
		{ 14, -239, -233,  1, 0, -1, 0, 0 },
		{  6, -234, -234,  1, 0, -1, 0, 0 },
		{  4, -257, -256,  0, 0, -1, 0, 1 },
		{ 10,    5,    3,  0, 0,  1, 0, 0 },
		{  3,    1,    8,  1, 0,  1, 0, 0 },
		{ 11, -234, -234,  1, 0, -1, 0, 0 },
		{  5, -239, -233,  1, 0, -1, 0, 0 },
		{  7, -234, -234,  1, 0, -1, 0, 0 },
		{  0, -247, -240,  1, 0, -1, 0, 0 },
		{ 12, -247, -240,  1, 0, -1, 0, 0 },
		{ 13, -247, -240,  1, 0, -1, 0, 0 },
		{ 15, -257, -256, -1, 0, -1, 0, 0 },
	};
	/* Aurora 6S (S905X4), dec_frm 8554, not_run_ready 8, free_buf_count 1. */
	static const struct dpb_dump_entry aurora_6s[] = {
		/* index, imgcoi_ref, imgtr, refered, pre, is_out, bg, vf_ref */
		{  0,    1,    8,  1, 0,  1, 0, 0 },
		{ 10,    2,    4,  1, 0, -1, 0, 1 },
		{  5, -239, -233,  1, 0, -1, 0, 1 },
		{  6,    6,    6,  1, 0,  1, 0, 0 },
		{  9, -257, -256,  0, 0, -1, 0, 1 },
		{  3, -257, -256,  0, 0, -1, 0, 1 },
		{  4, -257, -256,  0, 0, -1, 0, 1 },
		{  2, -234, -234,  1, 0, -1, 0, 1 },
		{  8,    9,   16,  1, 0,  1, 0, 0 },
		{ 11, -238, -236,  1, 0, -1, 0, 0 },
		{  7, -257, -256,  0, 0, -1, 0, 1 },
		{ 14,    0,    0,  1, 0, -1, 0, 1 },
		{ 12,    8,    7,  0, 0,  1, 0, 0 },
		{  1, -257, -256,  0, 0, -1, 0, 1 },
		{ 13, -247, -240,  1, 0, -1, 0, 0 },
		{ 15, -257, -256, -1, 0, -1, 0, 0 },
	};

	replay_dpb_wrap(gt1_mini, sizeof(gt1_mini) / sizeof(gt1_mini[0]), 9, 11);
	replay_dpb_wrap(aurora_6s, sizeof(aurora_6s) / sizeof(aurora_6s[0]), 11, 3);
}

static void test_short_wraps(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *idle;
	int epoch, doi, j;

	test_saturated_wrap_snapshot(false);
	test_saturated_wrap_snapshot(true);

	init_dpb(&dec, REF_MAXBUFFER);
	idle = &dec.frm_pool[REF_MAXBUFFER - 1];
	for (j = 0; j < MAXREF; j++)
		idle->ref_poc[j] = INT32_MIN + j;

	for (epoch = 0; epoch <= 450; epoch++) {
		for (doi = 0; doi <= 24; doi++) {
			int code = doi ? PB_PICTURE_START_CODE : I_PICTURE_START_CODE;

			dec.param.p.picture_coding_type = 1;
			dec.param.p.ref_pic_cur[0] = (doi & 1) ? 1 : 2;
			dec.param.p.num_of_ref_cur = doi ? 1 : 0;
			dec.param.p.referd_by_others_cur = !(doi & 1);
			assert(begin_picture(&dec, code, doi) == SOP);
			finish_picture(&dec);
			discard_display_queue(&dec);
			assert(free_slots(&dec) == REF_MAXBUFFER - (doi / 2 + 1));
		}
		assert(dec.hc.total_frames == epoch);
		assert(dec.img.PrevPicDistanceLsb == 24);
	}

	for (j = 0; j < MAXREF; j++)
		assert(idle->ref_poc[j] == INT32_MIN + j);
}

static void test_natural_wrap_and_rps(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *offset_63;
	struct avs2_frame_s *offset_64;
	struct avs2_frame_s *recent;
	struct avs2_frame_s *already_negative;
	int i;

	init_dpb(&dec, 8);
	offset_63 = &dec.frm_pool[1];
	offset_64 = &dec.frm_pool[2];
	recent = &dec.frm_pool[3];
	already_negative = &dec.frm_pool[4];
	seed_ref(offset_63, 193, 190);
	seed_ref(offset_64, 192, 189);
	seed_ref(recent, 255, 254);
	seed_ref(already_negative, -1, -2);
	recent->is_output = 1;
	dec.outprint.buffer_num = 1;
	dec.outprint.stdoutdata[0].frame = recent;
	dec.outprint.stdoutdata[0].tr = 254;
	dec.outprint.stdoutdata[0].framenum = 254;
	dec.outprint.stdoutdata[0].picture_reorder_delay = 4;
	for (i = 0; i < MAXREF; i++)
		offset_63->ref_poc[i] = 179 - i;
	already_negative->ref_poc[0] = -3;
	dec.img.PrevPicDistanceLsb = 255;

	dec.param.p.picture_coding_type = 1;
	dec.param.p.referd_by_others_cur = 1;
	dec.param.p.num_of_ref_cur = 1;
	dec.param.p.ref_pic_cur[0] = 63;
	dec.param.p.num_to_remove_cur = 1;
	dec.param.p.remove_pic_cur[0] = 1;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 0) == SOP);
	assert(dec.fref[0] == offset_63);
	assert(offset_63->imgcoi_ref == -63);
	assert(offset_63->imgtr_fwRefDistance == -66);
	assert(dec.hc.cur_pic->ref_poc[0] == -66);
	for (i = 0; i < MAXREF; i++)
		assert(offset_63->imgtr_fwRefDistance - offset_63->ref_poc[i] == 11 + i);
	assert_retired(offset_64);
	assert_retired(already_negative);
	assert(already_negative->ref_poc[0] == -259);
	assert(recent->imgcoi_ref == -1);
	finish_picture(&dec);
	assert_retired(recent);
	assert(recent->is_output == 1 && recent->imgtr_fwRefDistance == -2);
	assert(dec.outprint.buffer_num == 1);
	discard_display_queue(&dec);

	dec.param.p.ref_pic_cur[0] = 64;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 1) == -ENOENT);
	assert(offset_63->imgcoi_ref == -63 && offset_63->refered_by_others);
	assert(!dec.hc.cur_pic && !dec.hc.f_rec);
	assert(dec.bufmgr_error_flag);

	/* A non-reference awaiting output can have a matching signed DOI. */
	dec.frm_pool[5].imgcoi_ref = -62;
	dec.frm_pool[5].is_output = 1;
	dec.param.p.ref_pic_cur[0] = 63;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 1) == -ENOENT);
	assert(dec.frm_pool[5].imgcoi_ref == -62);
	assert(dec.frm_pool[5].is_output == 1);
	flushDPB(&dec);
	assert(avs2_next_display_pic(&dec) == recent);
	assert(recent->imgtr_fwRefDistance_bak == -2);
}

static void test_negative_poi_and_output(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *idle;
	struct avs2_frame_s *pending;
	struct avs2_frame_s *low_delay;

	init_dpb(&dec, 8);
	dec.param.p.low_delay = 0;
	dec.param.p.picture_reorder_delay = 4;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == SOP);
	pending = dec.hc.cur_pic;
	assert(dec.img.tr == -4 && dec.img.pic_distance == -4);
	assert(dec.hc.picture_distance == -4);
	finish_picture(&dec);
	assert(avs2_next_display_pic(&dec) == pending);
	assert(pending->imgtr_fwRefDistance_bak == -4);
	avs2_drop_display(pending);

	init_dpb(&dec, 8);
	idle = &dec.frm_pool[0];
	idle->vf_ref = 1;
	dec.param.p.low_delay = 0;
	dec.param.p.displaydelay = 32;
	dec.param.p.picture_reorder_delay = 56;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 24) == SOP);
	pending = dec.hc.cur_pic;
	assert(pending != idle);
	finish_picture(&dec);
	assert(dec.outprint.buffer_num == 1);
	assert(dec.outprint.stdoutdata[0].frame == pending);
	assert(dec.outprint.stdoutdata[0].tr == 0);
	idle->vf_ref = 0;

	dec.param.p.coding_order = 0;
	avs2_prepare_header(&dec, I_PICTURE_START_CODE);
	assert(dec.outprint.stdoutdata[0].tr == -256);
	assert(dec.outprint.stdoutdata[0].framenum == -256);
	assert(pending->imgtr_fwRefDistance == -256);
	assert(pending->is_output == 1);
	assert(avs2_slot_free(idle));
	flushDPB(&dec);
	assert(dec.outprint.buffer_num == 0);
	assert(avs2_next_display_pic(&dec) == pending);
	assert(pending->imgtr_fwRefDistance_bak == -256);
	assert(avs2_slot_free(idle));

	/* The preceding sequence left a nonzero reorder delay in hd. */
	dec.param.p.low_delay = 1;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 1) == SOP);
	low_delay = dec.hc.cur_pic;
	assert(low_delay == idle);
	finish_picture(&dec);
	assert(dec.outprint.buffer_num == 0);
	assert(avs2_next_display_pic(&dec) == pending);
	avs2_drop_display(pending);
	assert(avs2_next_display_pic(&dec) == low_delay);
	assert(low_delay->imgtr_fwRefDistance_bak == 1);
	avs2_drop_display(low_delay);
}

static void test_slot_ownership(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s before[5];
	struct avs2_frame_s *pic;
	int i;

	init_decoder(&dec, -1);
	assert(avs2_init_global_buffers(&dec) == -EINVAL);
	dec.ref_maxbuffer = REF_MAXBUFFER + 1;
	assert(avs2_init_global_buffers(&dec) == -EINVAL && !dec.fref[0]);

	init_dpb(&dec, 5);
	assert(avs2_frame_by_index(&dec, 5) == dec.m_bg);
	seed_ref(&dec.frm_pool[0], -256, -256);
	dec.frm_pool[1].is_output = 1;
	dec.frm_pool[2].bg_flag = 1;
	dec.frm_pool[3].to_prepare_disp = 7;
	dec.frm_pool[4].vf_ref = 1;
	for (i = 0; i < MAXREF; i++)
		dec.frm_pool[4].ref_poc[i] = 100 + i;
	swap(dec.fref[0], dec.fref[4]);
	memcpy(before, dec.frm_pool, sizeof(before));

	assert(free_slots(&dec) == 0);
	assert(!avs2_slot_available_except_vframe(&dec.frm_pool[3]));
	assert(avs2_slot_vf_only(&dec.frm_pool[4]));
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == -ENOSPC);
	assert(!dec.hc.cur_pic && !dec.hc.f_rec);
	avs2_discard_picture(&dec);
	assert(!memcmp(before, dec.frm_pool, sizeof(before)));

	/* A failed vframe dequeue leaves the same picture pending. */
	pic = avs2_next_display_pic(&dec);
	assert(pic == &dec.frm_pool[3]);
	assert(avs2_next_display_pic(&dec) == pic);
	assert(pic->to_prepare_disp == 7 && !avs2_slot_free(pic));
	avs2_hold_vframe(pic);
	assert(!pic->to_prepare_disp && avs2_slot_vf_only(pic));

	pic = avs2_frame_by_index(&dec, 4);
	assert(pic == &dec.frm_pool[4] && pic->vf_ref == 1);
	assert(!avs2_frame_by_index(&dec, -1));
	assert(!avs2_frame_by_index(&dec, 6));
	pic->vf_ref = 0;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == SOP);
	assert(dec.hc.cur_pic == pic);
	for (i = 0; i < MAXREF; i++)
		assert(pic->ref_poc[i] == 0);
	avs2_discard_picture(&dec);
	assert_retired(pic);
	assert(avs2_slot_free(pic));
	pic->index = -1;
	assert(!avs2_frame_by_index(&dec, 4));
	assert(!avs2_slot_free(pic));
}

static void test_b_reference_restore(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *future;
	struct avs2_frame_s *past;
	struct avs2_frame_s *pic;
	int i;

	init_dpb(&dec, 4);
	future = &dec.frm_pool[2];
	past = &dec.frm_pool[3];
	seed_ref(future, 11, 14);
	seed_ref(past, 10, 10);
	dec.param.p.picture_coding_type = 2;
	dec.param.p.num_of_ref_cur = 2;
	dec.param.p.ref_pic_cur[0] = 1;
	dec.param.p.ref_pic_cur[1] = 2;

	dec.frm_pool[0].vf_ref = 1;
	dec.frm_pool[1].vf_ref = 1;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == -ENOSPC);
	assert(!dec.hc.cur_pic && !dec.hd.trtmp_ref);
	assert(future->imgtr_fwRefDistance == 14);
	dec.frm_pool[1].vf_ref = 0;

	/* All three post-header rejection paths use avs2_discard_picture(). */
	for (i = 0; i < 3; i++) {
		assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == SOP);
		pic = dec.hc.cur_pic;
		assert(pic == &dec.frm_pool[1]);
		assert(dec.fref[0] == future && dec.fref[1] == past);
		assert(future->imgtr_fwRefDistance == 10);
		assert(pic->ref_poc[0] == 10 && pic->ref_poc[1] == 14);
		assert(pic->ref_poc[MAXREF - 1] == 0);
		assert(dec.hd.trtmp == 14 && dec.hd.trtmp_ref == future);
		avs2_discard_picture(&dec);
		assert(!dec.hc.cur_pic && !dec.hd.trtmp_ref);
		assert(future->imgtr_fwRefDistance == 14);
		assert(avs2_slot_free(pic));
		assert(!avs2_next_display_pic(&dec));
	}

	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == SOP);
	finish_picture(&dec);
	assert(future->imgtr_fwRefDistance == 14);
	assert(!dec.hd.trtmp_ref);
	discard_display_queue(&dec);

	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == SOP);
	assert(future->imgtr_fwRefDistance == 10);
	avs2_prepare_header(&dec, I_PICTURE_START_CODE);
	assert(future->imgtr_fwRefDistance == 14 && !dec.hd.trtmp_ref);
	avs2_discard_picture(&dec);

	future->imgtr_fwRefDistance = 12;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == -EINVAL);
	assert(!dec.hc.cur_pic && !dec.hd.trtmp_ref);
	assert(future->imgtr_fwRefDistance == 12);

	dec.param.p.num_of_ref_cur = MAXREF + 1;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == -EINVAL);
	assert(!dec.hc.cur_pic && !dec.hd.trtmp_ref);
}

static void test_ownership_and_discard(void)
{
	test_slot_ownership();
	test_b_reference_restore();
}

static void test_background_rps(int coding_type, int picture_type)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *bg;
	struct avs2_frame_s *older;
	struct avs2_frame_s *newer;
	struct avs2_frame_s *pic;

	init_dpb(&dec, 8);
	bg = &dec.frm_pool[0];
	older = &dec.frm_pool[3];
	newer = &dec.frm_pool[5];
	seed_ref(older, 10, 7);
	seed_ref(newer, 11, 9);

	dec.param.p.picture_coding_type = coding_type;
	dec.param.p.background_pred_flag = 0;
	dec.param.p.background_reference_enable = 1;
	dec.param.p.num_of_ref_cur = 2;
	dec.param.p.ref_pic_cur[0] = 1;
	dec.param.p.ref_pic_cur[1] = 2;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == -ENOENT);
	dec.f_bg = bg;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == -ENOENT);
	bg->bg_flag = 1;

	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == SOP);
	pic = dec.hc.cur_pic;
	assert(dec.img.type == picture_type && dec.img.typeb == 0);
	assert(dec.hd.background_reference_enable == 1);
	assert(dec.hd.curr_RPS.num_of_ref == 2 && dec.img.num_of_references == 2);
	assert(dec.fref[0] == newer && dec.fref[1] == older);
	assert(pic->ref_poc[0] == 9 && pic->ref_poc[1] == 7);
	assert(pic != bg && dec.f_bg == bg && bg->bg_flag && !avs2_slot_free(bg));
	avs2_discard_picture(&dec);

	dec.param.p.num_of_ref_cur = 0;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == -EINVAL);
}

static void test_background_references(void)
{
	test_background_rps(1, P_IMG);
	test_background_rps(3, F_IMG);
}

static void test_scene_and_sequence(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *g;
	struct avs2_frame_s *gb;
	struct avs2_frame_s *s;
	struct avs2_frame_s *pending;

	init_dpb(&dec, 8);
	dec.param.p.background_picture_flag = 1;
	dec.param.p.background_picture_output_flag = 1;
	dec.param.p.referd_by_others_cur = 1;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 10) == SOP);
	g = dec.hc.cur_pic;
	assert(dec.img.num_of_references == 0);
	finish_picture(&dec);
	assert(dec.f_bg == g && g->bg_flag && g->refered_by_others);
	assert(avs2_next_display_pic(&dec) == g);
	avs2_hold_vframe(g);

	avs2_prepare_header(&dec, SEQUENCE_HEADER_CODE);
	assert(dec.f_bg == g);
	dec.param.p.background_pred_flag = 1;
	dec.param.p.picture_coding_type = 1;
	dec.param.p.num_of_ref_cur = 0;
	dec.param.p.num_to_remove_cur = 1;
	dec.param.p.remove_pic_cur[0] = 1;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 11) == SOP);
	s = dec.hc.cur_pic;
	assert(dec.img.type == P_IMG && dec.img.typeb == BP_IMG);
	assert(dec.hd.background_reference_enable == 1);
	assert(dec.hd.curr_RPS.num_of_ref == 0 && dec.img.num_of_references == 0);
	assert(dec.fref[0] == &dec.frm_pool[0] && s->ref_poc[0] == 0);
	finish_picture(&dec);
	assert_retired(g);
	assert(dec.f_bg == g && g->bg_flag && g->vf_ref == 1);
	assert(!avs2_slot_vf_only(g));

	/* A single ordinary reference supplies the collocated picture. */
	dec.param.p.background_pred_flag = 0;
	dec.param.p.background_reference_enable = 1;
	dec.param.p.picture_coding_type = 3;
	dec.param.p.num_of_ref_cur = 1;
	dec.param.p.ref_pic_cur[0] = 1;
	dec.param.p.num_to_remove_cur = 0;
	dec.param.p.low_delay = 0;
	dec.param.p.displaydelay = 8;
	dec.param.p.picture_reorder_delay = 8;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 12) == SOP);
	pending = dec.hc.cur_pic;
	assert(dec.img.num_of_references == 1 && dec.fref[0] == s);
	assert(pending->ref_poc[0] == s->imgtr_fwRefDistance);
	assert(dec.f_bg == g && g->bg_flag);
	finish_picture(&dec);
	discard_display_queue(&dec);
	assert(dec.outprint.buffer_num == 1);

	dec.param.p.background_picture_output_flag = 0;
	dec.param.p.num_of_ref_cur = 0;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 20) == SOP);
	gb = dec.hc.cur_pic;
	assert(gb == dec.m_bg && avs2_frame_by_index(&dec, 8) == gb);
	assert(dec.hc.f_rec == NULL && dec.img.num_of_references == 0);
	finish_picture(&dec);
	assert(dec.f_bg == gb && gb->bg_flag && !g->bg_flag);
	assert_retired(gb);
	assert(gb->to_prepare_disp == 0 && gb->vf_ref == 0);
	assert(avs2_slot_vf_only(g) && g->vf_ref == 1);
	assert(dec.outprint.buffer_num == 1 && !avs2_next_display_pic(&dec));

	/* Report a pending picture exactly at the IDR POI and keep reset flags. */
	avs2_prepare_header(&dec, SEQUENCE_END_CODE);
	avs2_prepare_header(&dec, VIDEO_EDIT_CODE);
	dec.hd.next_IDRtr = dec.outprint.stdoutdata[0].tr;
	report_frame(&dec, &dec.outprint.stdoutdata[0]);
	assert(dec.hd.vec_flag && dec.img.sequence_end_flag);

	avs2_prepare_header(&dec, SEQUENCE_HEADER_CODE);
	assert(dec.img.PrevPicDistanceLsb == 0 && dec.img.number == 0);
	assert(!dec.f_bg && !gb->bg_flag && !g->bg_flag);
	assert(g->vf_ref == 1 && avs2_slot_vf_only(g));
	assert(dec.outprint.buffer_num == 0);
	assert(avs2_next_display_pic(&dec) == pending);
	assert_retired(pending);
	avs2_drop_display(pending);
	assert(!dec.hd.vec_flag && dec.img.new_sequence_flag && !dec.img.sequence_end_flag);

	dec.init_hw_flag = 1;
	avs2_prepare_header(&dec, SEQUENCE_HEADER_CODE);
	assert(dec.init_hw_flag && dec.img.new_sequence_flag);

	dec.param.p.picture_coding_type = 1;
	dec.param.p.background_pred_flag = 1;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 0) == -ENOENT);
	assert(!dec.hc.cur_pic && !dec.img.sequence_end_flag);
	dec.param.p.background_picture_flag = 0;
	dec.param.p.low_delay = 1;
	dec.param.p.referd_by_others_cur = 0;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == SOP);
	assert(!dec.img.new_sequence_flag && !dec.img.sequence_end_flag);
	assert(dec.hc.total_frames == 0);
	finish_picture(&dec);
}

static void test_retry_and_wide_bookkeeping(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *recent;
	int i;

	init_decoder(&dec, 4);
	dec.img.PrevPicDistanceLsb = 24;
	assert(begin_picture(&dec, PB_PICTURE_START_CODE, 0) == -EINVAL);
	assert(dec.img.PrevPicDistanceLsb == 24);
	assert(dec.hc.total_frames == 0 && !dec.fref[0]);
	avs2_prepare_header(&dec, VIDEO_EDIT_CODE);
	avs2_prepare_header(&dec, SEQUENCE_HEADER_CODE);
	dec.img.PrevPicDistanceLsb = 24;
	dec.param.p.low_delay = 0;
	dec.param.p.picture_reorder_delay = 4;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == -EINVAL);
	assert(dec.img.tr == -4 && dec.img.PrevPicDistanceLsb == 0);
	assert(!dec.fref[0] && dec.hc.total_frames == 0);
	assert(avs2_init_global_buffers(&dec) == 0);

	recent = &dec.frm_pool[0];
	seed_ref(recent, 255, 255);
	recent->ref_poc[0] = 254;
	for (i = 1; i < dec.ref_maxbuffer; i++)
		dec.frm_pool[i].vf_ref = 1;
	dec.img.PrevPicDistanceLsb = 255;
	dec.hc.total_frames = INT32_MAX;
	dec.hd.last_output = INT32_MIN;
	dec.hd.curr_IDRtr = INT32_MIN + 1;
	dec.hd.curr_IDRcoi = INT32_MIN + 2;
	dec.hd.next_IDRtr = INT32_MIN + 3;
	dec.hd.next_IDRcoi = INT32_MIN + 4;

	dec.param.p.displaydelay = 4;
	for (i = 0; i < 3; i++) {
		assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == -ENOSPC);
		assert(!dec.hc.cur_pic);
		assert(dec.img.PrevPicDistanceLsb == 0);
		assert(dec.hc.total_frames == (s64)INT32_MAX + 1);
		assert(dec.hd.last_output == (s64)INT32_MIN - 256);
		assert(dec.hd.curr_IDRtr == (s64)INT32_MIN + 1 - 256);
		assert(dec.hd.curr_IDRcoi == (s64)INT32_MIN + 2 - 256);
		assert(dec.hd.next_IDRtr == (s64)INT32_MIN + 3 - 256);
		assert(dec.hd.next_IDRcoi == (s64)INT32_MIN + 4 - 256);
		assert(recent->imgcoi_ref == -1 && recent->imgtr_fwRefDistance == -1);
		assert(recent->ref_poc[0] == -2);
	}

	dec.frm_pool[2].vf_ref = 0;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == SOP);
	assert(dec.hc.cur_pic == &dec.frm_pool[2]);
	finish_picture(&dec);
	assert(dec.hc.total_frames == (s64)INT32_MAX + 1);
	flushDPB(&dec);
	assert(dec.hd.last_output == 0);
}

static void test_display_sequence_rollover(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *first;
	struct avs2_frame_s *second;

	init_dpb(&dec, 4);
	dec.to_prepare_disp_count = UINT32_MAX;
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == SOP);
	first = dec.hc.cur_pic;
	finish_picture(&dec);
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 1) == SOP);
	second = dec.hc.cur_pic;
	finish_picture(&dec);
	assert(first->to_prepare_disp == UINT32_MAX && second->to_prepare_disp == 1);

	assert(avs2_next_display_pic(&dec) == first);
	avs2_drop_display(first);
	assert(avs2_next_display_pic(&dec) == second);
	avs2_drop_display(second);
	assert(free_slots(&dec) == 4);
}

static void test_full_output_queue(void)
{
	struct avs2_decoder dec;
	struct avs2_frame_s *pic;
	struct STDOUT_DATA_s *last;

	init_dpb(&dec, REF_MAXBUFFER);
	assert(begin_picture(&dec, I_PICTURE_START_CODE, 0) == SOP);
	pic = dec.hc.cur_pic;
	dec.outprint.buffer_num = REF_MAXBUFFER;
	last = &dec.outprint.stdoutdata[REF_MAXBUFFER - 1];
	last->frame = &dec.frm_pool[REF_MAXBUFFER - 1];
	last->tr = 17;

	finish_picture(&dec);
	assert(dec.outprint.buffer_num == REF_MAXBUFFER);
	assert(last->frame == &dec.frm_pool[REF_MAXBUFFER - 1] && last->tr == 17);
	assert_retired(pic);
	assert(avs2_slot_free(pic) && !avs2_next_display_pic(&dec));
}

static void test_retries_and_overflow(void)
{
	test_retry_and_wide_bookkeeping();
	test_display_sequence_rollover();
	test_full_output_queue();
}

int main(void)
{
	static const struct {
		const char *name;
		void (*run)(void);
	} groups[] = {
		{ "short-wrap snapshots and 450 repeated 24-to-0 wraps", test_short_wraps },
		{ "captured GT1 Mini and Aurora 6S DPB wraps", test_captured_dpb_wraps },
		{ "natural wrap and RPS offset 63/64", test_natural_wrap_and_rps },
		{ "negative POI, output slot identity and low-delay mode", test_negative_poi_and_output },
		{ "slot ownership, saturation and discard", test_ownership_and_discard },
		{ "P and F pictures with background references", test_background_references },
		{ "sequence resets and G, GB and S pictures", test_scene_and_sequence },
		{ "header retries, full output queue and counter overflow", test_retries_and_overflow },
	};
	size_t i;

	for (i = 0; i < sizeof(groups) / sizeof(groups[0]); i++) {
		groups[i].run();
		printf("PASS %s\n", groups[i].name);
	}
	return 0;
}
