/*
* Copyright (C) 2017 Amlogic, Inc. All rights reserved.
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation; either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful, but WITHOUT
* ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
* FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
* more details.
*
* You should have received a copy of the GNU General Public License along
* with this program; if not, write to the Free Software Foundation, Inc.,
* 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
*
* Description:
*/
#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/amlogic/media/vfm/vframe.h>
#endif
#include "avs2_global.h"

#undef pr_info
#define pr_info printk

#define assert(chk_cond) {\
	if (!(chk_cond))\
		pr_info("error line %d\n", __LINE__);\
	while (!(chk_cond))\
		;\
}

static int16_t get_param(uint16_t value, const char *print_info)
{
	if (is_avs2_print_param())
		pr_info("%s = %x\n", print_info, value);
	return (int16_t)value;
}

void readAlfCoeff(struct avs2_decoder *avs2_dec, struct ALFParam_s *Alfp)
{
	int32_t pos;
	union param_u *rpm_param = &avs2_dec->param;

	int32_t f = 0, symbol, pre_symbole;
	const int32_t numCoeff = (int32_t)ALF_MAX_NUM_COEF;

	switch (Alfp->componentID) {
	case ALF_Cb:
	case ALF_Cr: {
		for (pos = 0; pos < numCoeff; pos++) {
			if (Alfp->componentID == ALF_Cb)
				Alfp->coeffmulti[0][pos] =
					get_param(
					rpm_param->alf.alf_cb_coeffmulti[pos],
					"Chroma ALF coefficients");
			else
				Alfp->coeffmulti[0][pos] =
					get_param(
					rpm_param->alf.alf_cr_coeffmulti[pos],
					"Chroma ALF coefficients");
#if Check_Bitstream
			if (pos <= 7)
				assert(Alfp->coeffmulti[0][pos] >= -64
					&& Alfp->coeffmulti[0][pos] <= 63);
			if (pos == 8)
				assert(Alfp->coeffmulti[0][pos] >= -1088
					&& Alfp->coeffmulti[0][pos] <= 1071);
#endif
		}
	}
	break;
	case ALF_Y: {
		int32_t region_distance_idx = 0;
		Alfp->filters_per_group =
			get_param(rpm_param->alf.alf_filters_num_m_1,
				"ALF_filter_number_minus_1");
#if Check_Bitstream
		assert(Alfp->filters_per_group >= 0
			&& Alfp->filters_per_group <= 15);
#endif
		Alfp->filters_per_group = Alfp->filters_per_group + 1;

		memset(Alfp->filterPattern, 0, NO_VAR_BINS * sizeof(int32_t));
		pre_symbole = 0;
		symbol = 0;
		for (f = 0; f < Alfp->filters_per_group; f++) {
			if (f > 0) {
				if (Alfp->filters_per_group != 16) {
					symbol =
					get_param(rpm_param->alf.region_distance
						[region_distance_idx++],
						"Region distance");
				} else {
					symbol = 1;
				}
				Alfp->filterPattern[symbol + pre_symbole] = 1;
				pre_symbole = symbol + pre_symbole;
			}

			for (pos = 0; pos < numCoeff; pos++) {
				Alfp->coeffmulti[f][pos] =
				get_param(
					rpm_param->alf.alf_y_coeffmulti[f][pos],
					"Luma ALF coefficients");
#if Check_Bitstream
				if (pos <= 7)
					assert(
						Alfp->coeffmulti[f][pos]
						>= -64 &&
						Alfp->coeffmulti[f][pos]
						<= 63);
				if (pos == 8)
					assert(
						Alfp->coeffmulti[f][pos]
						>= -1088 &&
						Alfp->coeffmulti[f][pos]
						<= 1071);
#endif

			}
		}

#if Check_Bitstream
		assert(pre_symbole >= 0 && pre_symbole <= 15);

#endif
	}
	break;
	default: {
		pr_info("Not a legal component ID\n");
		assert(0);
		return; /* exit(-1);*/
	}
	}
}

void Read_ALF_param(struct avs2_decoder *avs2_dec)
{
	struct inp_par    *input = &avs2_dec->input;
	struct ImageParameters_s    *img = &avs2_dec->img;
	union param_u *rpm_param = &avs2_dec->param;
	int32_t compIdx;
	if (input->alf_enable) {
		img->pic_alf_on[0] =
			get_param(
			rpm_param->alf.picture_alf_enable_Y,
			"alf_pic_flag_Y");
		img->pic_alf_on[1] =
			get_param(
			rpm_param->alf.picture_alf_enable_Cb,
			"alf_pic_flag_Cb");
		img->pic_alf_on[2] =
			get_param(
			rpm_param->alf.picture_alf_enable_Cr,
			"alf_pic_flag_Cr");

		avs2_dec->m_alfPictureParam[ALF_Y].alf_flag
			= img->pic_alf_on[ALF_Y];
		avs2_dec->m_alfPictureParam[ALF_Cb].alf_flag
			= img->pic_alf_on[ALF_Cb];
		avs2_dec->m_alfPictureParam[ALF_Cr].alf_flag
			= img->pic_alf_on[ALF_Cr];
		if (img->pic_alf_on[0]
			|| img->pic_alf_on[1]
			|| img->pic_alf_on[2]) {
			for (compIdx = 0;
				compIdx < NUM_ALF_COMPONENT;
				compIdx++) {
				if (img->pic_alf_on[compIdx]) {
					readAlfCoeff(
					avs2_dec,
					&avs2_dec->m_alfPictureParam[compIdx]);
				}
			}
		}
	}

}

void Get_SequenceHeader(struct avs2_decoder *avs2_dec)
{
	struct inp_par    *input = &avs2_dec->input;
	struct ImageParameters_s    *img = &avs2_dec->img;
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	union param_u *rpm_param = &avs2_dec->param;
	/*int32_t i, j;*/

	/*fpr_info(stdout, "Sequence Header\n");*/
	/*memcpy(currStream->streamBuffer, buf, length);*/
	/*currStream->code_len = currStream->bitstream_length = length;*/
	/*currStream->read_len = currStream->frame_bitoffset = (startcodepos +
	  1) * 8;*/

	input->profile_id           =
		get_param(rpm_param->p.profile_id, "profile_id");
	input->level_id             =
		get_param(rpm_param->p.level_id, "level_id");
	hd->progressive_sequence        =
		get_param(
			rpm_param->p.progressive_sequence,
			"progressive_sequence");
#if INTERLACE_CODING
	hd->is_field_sequence           =
		get_param(
			rpm_param->p.is_field_sequence,
			"field_coded_sequence");
#endif
#if HALF_PIXEL_COMPENSATION || HALF_PIXEL_CHROMA
	img->is_field_sequence = hd->is_field_sequence;
#endif
	hd->horizontal_size =
		get_param(rpm_param->p.horizontal_size, "horizontal_size");
	hd->vertical_size =
		get_param(rpm_param->p.vertical_size, "vertical_size");
	input->chroma_format               =
		get_param(rpm_param->p.chroma_format, "chroma_format");
	input->output_bit_depth = 8;
	input->sample_bit_depth = 8;
	hd->sample_precision = 1;
	if (input->profile_id == BASELINE10_PROFILE) { /* 10bit profile (0x52)*/
		input->output_bit_depth =
			get_param(rpm_param->p.sample_precision,
			"sample_precision");
		input->output_bit_depth =
			6 + (input->output_bit_depth) * 2;
		input->sample_bit_depth =
			get_param(rpm_param->p.encoding_precision,
			"encoding_precision");
		input->sample_bit_depth =
			6 + (input->sample_bit_depth) * 2;
	} else { /* other profile*/
		hd->sample_precision =
			get_param(rpm_param->p.sample_precision,
				"sample_precision");
	}
	hd->aspect_ratio_information    =
		get_param(rpm_param->p.aspect_ratio_information,
			"aspect_ratio_information");
	hd->frame_rate_code             =
		get_param(rpm_param->p.frame_rate_code, "frame_rate_code");

	hd->bit_rate_lower              =
		get_param(rpm_param->p.bit_rate_lower, "bit_rate_lower");
	/*hd->marker_bit                  = get_param(rpm_param->p.marker_bit,
	 * "marker bit");*/
	/*CHECKMARKERBIT*/
	hd->bit_rate_upper              =
		get_param(rpm_param->p.bit_rate_upper, "bit_rate_upper");
	hd->low_delay                   =
		get_param(rpm_param->p.low_delay, "low_delay");
	/*hd->marker_bit                  =
		get_param(rpm_param->p.marker_bit2,
	 "marker bit");*/
	/*CHECKMARKERBIT*/
#if M3480_TEMPORAL_SCALABLE
	hd->temporal_id_exist_flag      =
		get_param(rpm_param->p.temporal_id_exist_flag,
			"temporal_id exist flag"); /*get
		Extention Flag*/
#endif
	/*u_v(18, "bbv buffer size");*/
	input->g_uiMaxSizeInBit         =
		get_param(rpm_param->p.g_uiMaxSizeInBit,
		"Largest Coding Block Size");


	/*hd->background_picture_enable = 0x01 ^
		(get_param(rpm_param->p.avs2_seq_flags,
		"background_picture_disable")
		>> BACKGROUND_PICTURE_DISABLE_BIT) & 0x1;*/
	/*rain???*/
	hd->background_picture_enable = 0x01 ^
		((get_param(rpm_param->p.avs2_seq_flags,
		"background_picture_disable")
		>> BACKGROUND_PICTURE_DISABLE_BIT) & 0x1);


	hd->b_dmh_enabled           = 1;

	hd->b_mhpskip_enabled       =
		get_param(rpm_param->p.avs2_seq_flags >> B_MHPSKIP_ENABLED_BIT,
			"mhpskip enabled") & 0x1;
	hd->dhp_enabled             =
		get_param(rpm_param->p.avs2_seq_flags >> DHP_ENABLED_BIT,
			"dhp enabled") & 0x1;
	hd->wsm_enabled             =
		get_param(rpm_param->p.avs2_seq_flags >> WSM_ENABLED_BIT,
			"wsm enabled") & 0x1;

	img->inter_amp_enable       =
		get_param(rpm_param->p.avs2_seq_flags >> INTER_AMP_ENABLE_BIT,
			"Asymmetric Motion Partitions") & 0x1;
	input->useNSQT              =
		get_param(rpm_param->p.avs2_seq_flags >> USENSQT_BIT,
			"useNSQT") & 0x1;
	input->useSDIP              =
		get_param(rpm_param->p.avs2_seq_flags >> USESDIP_BIT,
			"useNSIP") & 0x1;

	hd->b_secT_enabled          =
		get_param(rpm_param->p.avs2_seq_flags >> B_SECT_ENABLED_BIT,
			"secT enabled") & 0x1;

	input->sao_enable           =
		get_param(rpm_param->p.avs2_seq_flags >> SAO_ENABLE_BIT,
			"SAO Enable Flag") & 0x1;
	input->alf_enable           =
		get_param(rpm_param->p.avs2_seq_flags >> ALF_ENABLE_BIT,
			"ALF Enable Flag") & 0x1;
	hd->b_pmvr_enabled          =
		get_param(rpm_param->p.avs2_seq_flags >> B_PMVR_ENABLED_BIT,
			"pmvr enabled") & 0x1;


	hd->gop_size = get_param(rpm_param->p.num_of_RPS,
		"num_of_RPS");
#if Check_Bitstream
	/*assert(hd->gop_size<=32);*/
#endif

	if (hd->low_delay == 0) {
		hd->picture_reorder_delay  =
			get_param(rpm_param->p.picture_reorder_delay,
			"picture_reorder_delay");
	}

	input->crossSliceLoopFilter    =
		get_param(rpm_param->p.avs2_seq_flags
			>> CROSSSLICELOOPFILTER_BIT,
			"Cross Loop Filter Flag") & 0x1;

#if BCBR
	if ((input->profile_id == SCENE_PROFILE ||
		input->profile_id == SCENE10_PROFILE) &&
		hd->background_picture_enable) {
		hd->bcbr_enable = u_v(1,
			"block_composed_background_picture_enable");
		u_v(1, "reserved bits");
	} else {
		hd->bcbr_enable = 0;
		u_v(2, "reserved bits");
	}
#else
	/*u_v(2, "reserved bits");*/
#endif

	img->width          = hd->horizontal_size;
	img->height         = hd->vertical_size;
	img->width_cr       = (img->width >> 1);

	if (input->chroma_format == 1) {
		img->height_cr
		= (img->height >> 1);
	}

	img->PicWidthInMbs  = img->width / MIN_CU_SIZE;
	img->PicHeightInMbs = img->height / MIN_CU_SIZE;
	img->PicSizeInMbs   = img->PicWidthInMbs * img->PicHeightInMbs;
	img->buf_cycle      = input->buf_cycle + 1;
	img->max_mb_nr      = (img->width * img->height)
		/ (MIN_CU_SIZE * MIN_CU_SIZE);

#ifdef AML
avs2_dec->lcu_size =
	get_param(rpm_param->p.lcu_size, "lcu_size");
avs2_dec->lcu_size = 1<<(avs2_dec->lcu_size);
#endif
hc->seq_header++;
}


void Get_I_Picture_Header(struct avs2_decoder *avs2_dec)
{
	struct ImageParameters_s    *img = &avs2_dec->img;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	union param_u *rpm_param = &avs2_dec->param;

#if RD1501_FIX_BG /*//Longfei.Wang@mediatek.com*/
	hd->background_picture_flag = 0;
	hd->background_picture_output_flag = 0;
	hd->background_reference_enable = 0;
	img->typeb = 0;
#endif

	hd->time_code_flag       =
		get_param(rpm_param->p.time_code_flag,
		"time_code_flag");

	if (hd->time_code_flag) {
		hd->time_code        =
			get_param(rpm_param->p.time_code,
			"time_code");
	}
	if (hd->background_picture_enable) {
		hd->background_picture_flag =
			get_param(rpm_param->p.background_picture_flag,
			"background_picture_flag");

		if (hd->background_picture_flag) {
			img->typeb =
				BACKGROUND_IMG;
		} else {
			img->typeb = 0;
		}

		if (img->typeb == BACKGROUND_IMG) {
			hd->background_picture_output_flag =
				get_param(
				rpm_param->p.background_picture_output_flag,
				"background_picture_output_flag");
		}
	}


	{
		img->coding_order         =
			get_param(rpm_param->p.coding_order,
			"coding_order");



#if M3480_TEMPORAL_SCALABLE
		if (hd->temporal_id_exist_flag == 1) {
			hd->cur_layer =
				get_param(rpm_param->p.cur_layer,
				"temporal_id");
		}
#endif
#if RD1501_FIX_BG  /*Longfei.Wang@mediatek.com*/
		if (hd->low_delay == 0
			&& !(hd->background_picture_flag &&
		!hd->background_picture_output_flag)) { /*cdp*/
#else
			if (hd->low_delay == 0 &&
			    !(hd->background_picture_enable &&
			      !hd->background_picture_output_flag)) { /*cdp*/
#endif
				hd->displaydelay =
					get_param(rpm_param->p.displaydelay,
					"picture_output_delay");
			}

		}
		{
			int32_t j;

			get_param(rpm_param->p.predict, "use RCS in SPS");
			get_param(rpm_param->p.RPS_idx, "predict for RCS");
			hd->curr_RPS.referd_by_others =
				get_param(rpm_param->p.referd_by_others_cur,
				"refered by others");
			hd->curr_RPS.num_of_ref =
				get_param(rpm_param->p.num_of_ref_cur,
				"num of reference picture");
			for (j = 0; j < hd->curr_RPS.num_of_ref &&
			     j < MAXREF; j++) {
				hd->curr_RPS.ref_pic[j] =
					get_param(rpm_param->p.ref_pic_cur[j],
					"delta COI of ref pic");
			}
			hd->curr_RPS.num_to_remove =
				get_param(rpm_param->p.num_to_remove_cur,
				"num of removed picture");
#ifdef SANITY_CHECK
			if (hd->curr_RPS.num_to_remove > MAXREF)	{
				hd->curr_RPS.num_to_remove = MAXREF;
				pr_info("Warning, %s: num_to_remove %d beyond range, force to MAXREF\n",
					__func__, hd->curr_RPS.num_to_remove);
			}
#endif

			for (j = 0; j < hd->curr_RPS.num_to_remove; j++) {
				hd->curr_RPS.remove_pic[j] =
					get_param(
					rpm_param->p.remove_pic_cur[j],
					"delta COI of removed pic");
			}
			/*u_v(1, "marker bit");*/

		}
		/*xyji 12.23*/
		if (hd->low_delay) {
			/*ue_v(
			"bbv check times");*/
		}

		hd->progressive_frame =
			get_param(rpm_param->p.progressive_frame,
			"progressive_frame");

		if (!hd->progressive_frame) {
			img->picture_structure   =
				get_param(rpm_param->p.picture_structure,
				"picture_structure");
		} else {
			img->picture_structure
				= 1;
		}

		hd->top_field_first =
			get_param(rpm_param->p.top_field_first,
			"top_field_first");
		hd->repeat_first_field =
			get_param(rpm_param->p.repeat_first_field,
			"repeat_first_field");
#if INTERLACE_CODING
		if (hd->is_field_sequence) {
			hd->is_top_field         =
				get_param(rpm_param->p.is_top_field,
				"is_top_field");
#if HALF_PIXEL_COMPENSATION || HALF_PIXEL_CHROMA
			img->is_top_field       = hd->is_top_field;
#endif
		}
#endif


	img->qp                = hd->picture_qp;

	img->type              = I_IMG;

}

/*
 * Function:pb picture header
 * Input:
 * Output:
 * Return:
 * Attention:
 */

void Get_PB_Picture_Header(struct avs2_decoder *avs2_dec)
{
	struct ImageParameters_s    *img = &avs2_dec->img;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	union param_u *rpm_param = &avs2_dec->param;


	/*u_v(32, "bbv delay");*/

	hd->picture_coding_type                =
		get_param(rpm_param->p.picture_coding_type,
		"picture_coding_type");

	if (hd->background_picture_enable &&
		(hd->picture_coding_type == 1 ||
			hd->picture_coding_type == 3)) {
		if (hd->picture_coding_type == 1) {
			hd->background_pred_flag       =
				get_param(
				rpm_param->p.background_pred_flag,
				"background_pred_flag");
		} else {
			hd->background_pred_flag = 0;
		}
		if (hd->background_pred_flag == 0) {

			hd->background_reference_enable =
				get_param(
				rpm_param->
				p.background_reference_enable,
				"background_reference_enable");

		} else {
#if RD170_FIX_BG
			hd->background_reference_enable = 1;
#else
			hd->background_reference_enable = 0;
#endif
		}

	} else {
		hd->background_pred_flag = 0;
		hd->background_reference_enable = 0;
	}



	if (hd->picture_coding_type == 1) {
		img->type =
			P_IMG;
	} else if (hd->picture_coding_type == 3) {
		img->type =
			F_IMG;
	} else {
		img->type =
			B_IMG;
	}


	if (hd->picture_coding_type == 1 &&
		hd->background_pred_flag) {
		img->typeb = BP_IMG;
	} else {
		img->typeb = 0;
	}


	{
		img->coding_order         =
			get_param(
			rpm_param->p.coding_order,
			"coding_order");


#if M3480_TEMPORAL_SCALABLE
		if (hd->temporal_id_exist_flag == 1) {
			hd->cur_layer =
				get_param(rpm_param->p.cur_layer,
				"temporal_id");
		}
#endif

		if (hd->low_delay == 0) {
			hd->displaydelay      =
			get_param(rpm_param->p.displaydelay,
			"displaydelay");
		}
	}
	{
		int32_t RPS_idx;/* = (img->coding_order-1) % gop_size;*/
		int32_t predict;
		predict    =
			get_param(rpm_param->p.predict,
			"use RPS in SPS");
		if (predict) {
			RPS_idx =
				get_param(rpm_param->p.RPS_idx,
				"predict for RPS");
			if (RPS_idx >= 0 && RPS_idx < MAXGOP)
				hd->curr_RPS = hd->decod_RPS[RPS_idx];
		} /*else*/
		{
			/*gop size16*/
			int32_t j;
			hd->curr_RPS.referd_by_others =
				get_param(
				rpm_param->p.referd_by_others_cur,
				"refered by others");
			hd->curr_RPS.num_of_ref =
				get_param(
				rpm_param->p.num_of_ref_cur,
				"num of reference picture");
			for (j = 0; j < hd->curr_RPS.num_of_ref &&
			     j < MAXREF; j++) {
				hd->curr_RPS.ref_pic[j] =
					get_param(
					rpm_param->p.ref_pic_cur[j],
					"delta COI of ref pic");
			}
			hd->curr_RPS.num_to_remove =
				get_param(
				rpm_param->p.num_to_remove_cur,
				"num of removed picture");
#ifdef SANITY_CHECK
			if (hd->curr_RPS.num_to_remove > MAXREF)	{
				hd->curr_RPS.num_to_remove = MAXREF;
				pr_info("Warning, %s: num_to_remove %d beyond range, force to MAXREF\n",
					__func__, hd->curr_RPS.num_to_remove);
			}
#endif
			for (j = 0;
				j < hd->curr_RPS.num_to_remove; j++) {
				hd->curr_RPS.remove_pic[j] =
				get_param(
					rpm_param->p.remove_pic_cur[j],
					"delta COI of removed pic");
			}
			/*u_v(1, "marker bit");*/

		}
	}
	/*xyji 12.23*/
	if (hd->low_delay) {
		/*ue_v(
		"bbv check times");*/
	}

	hd->progressive_frame       =
	get_param(rpm_param->p.progressive_frame,
		"progressive_frame");

	if (!hd->progressive_frame) {
		img->picture_structure  =
		get_param(rpm_param->p.picture_structure,
			"picture_structure");
	} else {
		img->picture_structure  = 1;
	}

	hd->top_field_first         =
	get_param(rpm_param->p.top_field_first,
		"top_field_first");
	hd->repeat_first_field      =
	get_param(rpm_param->p.repeat_first_field,
		"repeat_first_field");
#if INTERLACE_CODING
	if (hd->is_field_sequence) {
		hd->is_top_field        =
		get_param(rpm_param->p.is_top_field,
			"is_top_field");
#if HALF_PIXEL_COMPENSATION || HALF_PIXEL_CHROMA
		img->is_top_field = hd->is_top_field;
#endif
		/*u_v(1, "reserved bit for interlace coding");*/
	}
#endif

#if Check_Bitstream
	/*assert(hd->picture_qp>=0&&hd->picture_qp<=(63 + 8 *
	  (input->sample_bit_depth - 8)));*/
#endif

	img->random_access_decodable_flag =
	get_param(rpm_param->p.random_access_decodable_flag,
		"random_access_decodable_flag");

	img->qp                = hd->picture_qp;
}




static void retire_ref(struct avs2_frame_s *pic)
{
	pic->refered_by_others = 0;
	pic->temporal_id = -1;
	if (pic->is_output == -1)
		pic->imgtr_fwRefDistance = AVS2_INVALID_POI;
	/* Publish ordinary reference retirement to the slot availability check. */
	smp_store_release(&pic->imgcoi_ref, AVS2_INVALID_COI);
}

static void calc_picture_distance(struct avs2_decoder *avs2_dec)
{
	struct ImageParameters_s *img = &avs2_dec->img;
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	int32_t doi;
	int i, j;

	if (img->seq_header_indicate != 1 || img->coding_order >= AVS2_DOI_CYCLE)
		return;

	doi = img->coding_order;
	if (avs2_dec->fref[0] && img->coding_order < img->PrevPicDistanceLsb) {
		hc->total_frames++;
		for (i = 0; i < avs2_dec->ref_maxbuffer; i++) {
			struct avs2_frame_s *pic = avs2_dec->fref[i];
			int32_t rebased_coi;

			if (pic->imgcoi_ref < -AVS2_DOI_CYCLE)
				continue;

			rebased_coi = pic->imgcoi_ref - AVS2_DOI_CYCLE;
			pic->imgtr_fwRefDistance -= AVS2_DOI_CYCLE;
			for (j = 0; j < MAXREF; j++)
				pic->ref_poc[j] -= AVS2_DOI_CYCLE;

			/* GY/T 299.1-2016, sections 9.2.2 and 7.2.2.3. */
			if (doi - rebased_coi > AVS2_MAX_RPS_OFFSET)
				retire_ref(pic);
			else
				WRITE_ONCE(pic->imgcoi_ref, rebased_coi);
		}
		for (i = 0; i < avs2_dec->outprint.buffer_num; i++) {
			struct STDOUT_DATA_s *out = &avs2_dec->outprint.stdoutdata[i];

			out->framenum -= AVS2_DOI_CYCLE;
			out->tr -= AVS2_DOI_CYCLE;
		}

		hd->last_output -= AVS2_DOI_CYCLE;
		hd->curr_IDRtr -= AVS2_DOI_CYCLE;
		hd->curr_IDRcoi -= AVS2_DOI_CYCLE;
		hd->next_IDRtr -= AVS2_DOI_CYCLE;
		hd->next_IDRcoi -= AVS2_DOI_CYCLE;
	}

	img->PrevPicDistanceLsb = img->coding_order % AVS2_DOI_CYCLE;
	img->tr = doi;
	if (!hd->low_delay)
		img->tr += hd->displaydelay - hd->picture_reorder_delay;

	img->pic_distance = img->tr;
	hc->picture_distance = img->pic_distance;
}

int32_t avs2_init_global_buffers(struct avs2_decoder *avs2_dec)
{
	struct ImageParameters_s *img = &avs2_dec->img;
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	int i;

	if (avs2_dec->ref_maxbuffer < 0 || avs2_dec->ref_maxbuffer > REF_MAXBUFFER)
		return -EINVAL;

	img->buf_cycle = (avs2_dec->input.buf_cycle + 1) * 2;
	hc->background_ref = hc->backgroundReferenceFrame;

	for (i = 0; i < AVS2_MAX_BUFFER_NUM; i++) {
		struct avs2_frame_s *pic = &avs2_dec->frm_pool[i];

		memset(pic, 0, sizeof(*pic));
		pic->index = i;
		pic->is_output = -1;
		retire_ref(pic);
	}

	/* Reserve the last configured hardware index for the GB picture. */
	avs2_dec->m_bg = &avs2_dec->frm_pool[avs2_dec->ref_maxbuffer];
	for (i = 0; i < REF_MAXBUFFER; i++)
		avs2_dec->fref[i] = &avs2_dec->frm_pool[i + (i >= avs2_dec->ref_maxbuffer)];
	avs2_dec->f_bg = NULL;

#if BCBR
	img->iNumCUsInFrame =
		((img->width + MAX_CU_SIZE - 1) / MAX_CU_SIZE)
		* ((img->height + MAX_CU_SIZE - 1) / MAX_CU_SIZE);
#endif
	return 0;
}

static void get_reference_list_info(struct avs2_decoder *avs2_dec, char *str)
{
	struct ImageParameters_s *img = &avs2_dec->img;
	struct avs2_frame_s *pic = avs2_dec->hc.cur_pic;
	int i;

	if (!img->num_of_references) {
		str[0] = '\0';
		return;
	}

	*str++ = '[';
	for (i = 0; i < img->num_of_references; i++) {
		int ref = img->type == B_IMG ? img->num_of_references - 1 - i : i;

		str += sprintf(str, "%4d ", pic->ref_poc[ref]);
	}
	strcpy(str, "]");
}

static int find_rps_ref(struct avs2_decoder *avs2_dec, int offset, int first)
{
	int32_t coi;
	int i;

	if (offset <= 0 || offset > AVS2_MAX_RPS_OFFSET)
		return -1;

	coi = (int32_t)avs2_dec->img.coding_order - offset;
	for (i = first; i < avs2_dec->ref_maxbuffer; i++) {
		struct avs2_frame_s *pic = avs2_dec->fref[i];

		if (pic->imgcoi_ref >= -AVS2_DOI_CYCLE &&
		    pic->refered_by_others > 0 && pic->imgcoi_ref == coi)
			return i;
	}
	return -1;
}

static void restore_b_reference(struct avs2_decoder *avs2_dec)
{
	struct Video_Dec_data_s *hd = &avs2_dec->hd;

	if (hd->trtmp_ref) {
		hd->trtmp_ref->imgtr_fwRefDistance = hd->trtmp;
		hd->trtmp_ref = NULL;
	}
}

void avs2_discard_picture(struct avs2_decoder *avs2_dec)
{
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	struct avs2_frame_s *pic = hc->cur_pic;

	restore_b_reference(avs2_dec);

	if (pic && pic != avs2_dec->m_bg) {
		/* No decoded picture was queued for output from this slot. */
		smp_store_release(&pic->is_output, -1);
		retire_ref(pic);
	}

	hc->cur_pic = NULL;
	hc->f_rec = NULL;
	hc->currentFrame = NULL;
}

static int prepare_RefInfo(struct avs2_decoder *avs2_dec)
{
	struct ImageParameters_s *img = &avs2_dec->img;
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	struct avs2_frame_s **fref = avs2_dec->fref;
	struct avs2_frame_s *pic = NULL;
	int num_refs = hd->curr_RPS.num_of_ref;
	bool is_s_picture = img->type == P_IMG && img->typeb == BP_IMG;
	int i;

	if (img->type == I_IMG || is_s_picture)
		num_refs = 0;
	else if (num_refs < 1 || num_refs > MAXREF ||
		 (img->type == B_IMG && num_refs != 2))
		return -EINVAL;

	if ((is_s_picture || hd->background_reference_enable) &&
	    (!avs2_dec->f_bg || !avs2_dec->f_bg->bg_flag))
		return -ENOENT;

	/* The background picture has dedicated hardware canvas slots. */
	for (i = 0; i < num_refs; i++) {
		int j = find_rps_ref(avs2_dec, hd->curr_RPS.ref_pic[i], i);

		if (j < 0) {
			if (is_avs2_print_bufmgr_detail())
				pr_info("AVS2 missing reference for DOI %u, offset %d\n",
					img->coding_order, hd->curr_RPS.ref_pic[i]);
			return -ENOENT;
		}
		swap(fref[i], fref[j]);
	}

	if (img->type == B_IMG &&
	    (fref[0]->imgtr_fwRefDistance <= img->tr ||
	     fref[1]->imgtr_fwRefDistance >= img->tr)) {
		pr_info("AVS2 invalid B references: POIs %d, %d for picture %d\n",
			fref[0]->imgtr_fwRefDistance, fref[1]->imgtr_fwRefDistance,
			img->tr);
		return -EINVAL;
	}

	for (i = 0; i < avs2_dec->ref_maxbuffer; i++) {
		if (avs2_slot_free(fref[i])) {
			pic = fref[i];
			break;
		}
	}
	if (!pic) {
		if (is_avs2_print_bufmgr_detail())
			pr_info("AVS2 DPB full at DOI %u\n", img->coding_order);
		return -ENOSPC;
	}

	WRITE_ONCE(pic->is_output, 1);
	WRITE_ONCE(pic->imgcoi_ref, (int32_t)img->coding_order);
	pic->imgtr_fwRefDistance = img->tr;
	pic->temporal_id = hd->cur_layer;
	pic->refered_by_others = hd->curr_RPS.referd_by_others;
	pic->error_mark = 0;
	pic->decoded_lcu = 0;
	pic->slice_type = img->type;
	memset(pic->ref_poc, 0, sizeof(pic->ref_poc));

	img->num_of_references = num_refs;
	if (img->type == B_IMG) {
		pic->ref_poc[0] = fref[1]->imgtr_fwRefDistance;
		pic->ref_poc[1] = fref[0]->imgtr_fwRefDistance;
		img->imgtr_next_P = pic->ref_poc[1];
		hd->trtmp = img->imgtr_next_P;
		hd->trtmp_ref = fref[0];
		fref[0]->imgtr_fwRefDistance = pic->ref_poc[0];
	} else {
		for (i = 0; i < num_refs; i++)
			pic->ref_poc[i] = fref[i]->imgtr_fwRefDistance;

		if (img->type == I_IMG) {
			for (i = 0; i < 4; i++)
				pic->ref_poc[i] = img->tr;
		} else {
			img->imgtr_next_P = img->tr;
		}
	}

	hc->f_rec = pic;
	hc->currentFrame = pic->ref;
	hc->cur_pic = pic;
	return 0;
}

static bool is_gb_picture(const struct avs2_decoder *avs2_dec)
{
	return avs2_dec->img.typeb == BACKGROUND_IMG &&
		!avs2_dec->hd.background_picture_output_flag;
}

static int init_frame(struct avs2_decoder *avs2_dec)
{
	struct ImageParameters_s *img = &avs2_dec->img;
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	struct avs2_frame_s *pic = avs2_dec->m_bg;

	img->num_of_references = 0;
	if (!is_gb_picture(avs2_dec))
		return prepare_RefInfo(avs2_dec);

	if (!pic || pic->index < 0 || READ_ONCE(pic->vf_ref) ||
	    READ_ONCE(pic->to_prepare_disp))
		return -ENOSPC;

	memset(pic->ref_poc, 0, sizeof(pic->ref_poc));
	pic->slice_type = I_IMG;
	pic->error_mark = 0;
	pic->decoded_lcu = 0;
	hc->currentFrame = hc->background_ref;
	hc->cur_pic = pic;
	return 0;
}

static void write_frame(struct avs2_decoder *avs2_dec,
	struct avs2_frame_s *pic, int32_t tr)
{
	pic->imgtr_fwRefDistance_bak = tr;
	WRITE_ONCE(pic->to_prepare_disp, avs2_dec->to_prepare_disp_count++);
	if (!avs2_dec->to_prepare_disp_count)
		avs2_dec->to_prepare_disp_count = 1;

	/* Protect the slot until display has taken its own reference. */
	smp_store_release(&pic->is_output, -1);
	if (pic->imgcoi_ref < -AVS2_DOI_CYCLE || pic->refered_by_others <= 0)
		retire_ref(pic);
}

static void report_frame(struct avs2_decoder *avs2_dec,
	const struct STDOUT_DATA_s *out)
{
	if (is_avs2_print_bufmgr_detail())
		pr_info(" %s\n", out->str_reference_list);

	avs2_dec->hd.FrameNum++;
}

static void output_frame(struct avs2_decoder *avs2_dec, int pos)
{
	struct outdata_s *data = &avs2_dec->outprint;
	struct STDOUT_DATA_s *out = &data->stdoutdata[pos];

	avs2_dec->hd.last_output = out->tr;
	report_frame(avs2_dec, out);
	write_frame(avs2_dec, out->frame, out->tr);
	data->buffer_num--;
	memmove(out, out + 1, (data->buffer_num - pos) * sizeof(*out));
}

static int next_output(const struct avs2_decoder *avs2_dec, bool flush)
{
	const struct outdata_s *data = &avs2_dec->outprint;
	int32_t doi = avs2_dec->img.coding_order;
	int pos = -1;
	int i;

	for (i = 0; i < data->buffer_num; i++) {
		const struct STDOUT_DATA_s *out = &data->stdoutdata[i];

		if (!flush && out->tr + out->picture_reorder_delay > doi)
			continue;

		if (pos < 0 || out->tr < data->stdoutdata[pos].tr)
			pos = i;
	}
	return pos;
}

static void flushDPB(struct avs2_decoder *avs2_dec)
{
	int i, pos;

	while ((pos = next_output(avs2_dec, true)) >= 0)
		output_frame(avs2_dec, pos);

	if (!avs2_dec->fref[0])
		return;

	for (i = 0; i < avs2_dec->ref_maxbuffer; i++) {
		struct avs2_frame_s *pic = avs2_dec->fref[i];

		retire_ref(pic);
		WRITE_ONCE(pic->bg_flag, 0);
	}
	WRITE_ONCE(avs2_dec->m_bg->bg_flag, 0);
	avs2_dec->f_bg = NULL;
	avs2_dec->bk_img_is_top_field = 0;
}

static void frame_postprocessing(struct avs2_decoder *avs2_dec)
{
	struct ImageParameters_s *img = &avs2_dec->img;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	struct outdata_s *data = &avs2_dec->outprint;
	struct STDOUT_DATA_s *out;
	int pos;

	if (data->buffer_num >= REF_MAXBUFFER) {
		pr_info("AVS2 output queue full at DOI %u\n", img->coding_order);
		avs2_discard_picture(avs2_dec);
		return;
	}

	/* Each pending entry owns one ordinary slot until write_frame(). */
	out = &data->stdoutdata[data->buffer_num++];
	out->frame = avs2_dec->hc.cur_pic;
	out->type = img->type;
	out->typeb = img->typeb;
	out->framenum = img->tr;
	out->tr = img->tr;
	out->qp = 0;
	out->tmp_time = hd->tmp_time;
	out->picture_structure = img->picture_structure;
	out->background_picture_output_flag = hd->background_picture_output_flag;
	out->picture_reorder_delay = hd->low_delay ? 0 : hd->picture_reorder_delay;
	strcpy(out->str_reference_list, avs2_dec->hc.str_list_reference);

	while ((pos = next_output(avs2_dec, false)) >= 0)
		output_frame(avs2_dec, pos);
}

struct avs2_frame_s *avs2_next_display_pic(struct avs2_decoder *avs2_dec)
{
	struct avs2_frame_s *oldest = NULL;
	u32 oldest_order = 0;
	int i;

	for (i = 0; i < avs2_dec->ref_maxbuffer; i++) {
		struct avs2_frame_s *pic = &avs2_dec->frm_pool[i];
		u32 order;

		/* Read write_frame()'s display hold after output is published. */
		if (smp_load_acquire(&pic->is_output) != -1)
			continue;

		order = READ_ONCE(pic->to_prepare_disp);
		/* At most ref_maxbuffer consecutive entries can be pending. */
		if (order && (!oldest || (s32)(order - oldest_order) < 0)) {
			oldest = pic;
			oldest_order = order;
		}
	}

	return oldest;
}

void avs2_prepare_header(struct avs2_decoder *avs2_dec, int32_t start_code)
{
	struct ImageParameters_s *img = &avs2_dec->img;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;

	restore_b_reference(avs2_dec);

	switch (start_code) {
	case SEQUENCE_HEADER_CODE:
		img->new_sequence_flag = 1;
		if (is_avs2_print_bufmgr_detail())
			pr_info("SEQUENCE\n");

		if (hd->vec_flag || img->sequence_end_flag) {
			flushDPB(avs2_dec);
			hd->vec_flag = 0;
			img->sequence_end_flag = 0;
			img->number = 0;
			img->PrevPicDistanceLsb = 0;
			avs2_dec->init_hw_flag = 0;
		}
		img->seq_header_indicate = 1;
		break;
	case I_PICTURE_START_CODE:
	case PB_PICTURE_START_CODE:
		if (is_avs2_print_bufmgr_detail())
			pr_info("PIC-%s\n", start_code == I_PICTURE_START_CODE ? "I" : "PB");

		if (img->seq_header_indicate != 1) {
			img->B_discard_flag = 1;
			break;
		}

		Get_SequenceHeader(avs2_dec);
		if (start_code == I_PICTURE_START_CODE)
			Get_I_Picture_Header(avs2_dec);
		else
			Get_PB_Picture_Header(avs2_dec);
		calc_picture_distance(avs2_dec);
		Read_ALF_param(avs2_dec);
		if (start_code == PB_PICTURE_START_CODE && img->type != B_IMG)
			img->B_discard_flag = 0;
		break;
	case SEQUENCE_END_CODE:
		if (is_avs2_print_bufmgr_detail())
			pr_info("SEQUENCE_END_CODE\n");

		img->new_sequence_flag = 1;
		img->sequence_end_flag = 1;
		break;
	case VIDEO_EDIT_CODE:
		if (is_avs2_print_bufmgr_detail())
			pr_info("VIDEO_EDIT_CODE\n");

		hd->vec_flag = 1;
		break;
	}
}

static uint32_t log2i(uint32_t val)
{
	uint32_t ret = -1;
	while (val != 0) {
		val >>= 1;
		ret++;
	}
	return ret;
}

int32_t avs2_process_header(struct avs2_decoder *avs2_dec)
{
	struct inp_par    *input = &avs2_dec->input;
	struct ImageParameters_s    *img = &avs2_dec->img;
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	int32_t lcu_x_num_div;
	int32_t lcu_y_num_div;
	int32_t N8_SizeScale;
	int ret;

	hc->cur_pic = NULL;
	hc->f_rec = NULL;
	hc->currentFrame = NULL;
	if (img->seq_header_indicate != 1 || !avs2_dec->fref[0] ||
	    img->coding_order >= AVS2_DOI_CYCLE)
		return -EINVAL;

	/*pr_info("%s\n", __func__);*/
	{
		N8_SizeScale = 1;

		if (hd->horizontal_size %
			(MIN_CU_SIZE * N8_SizeScale) != 0) {
			img->auto_crop_right =
				(MIN_CU_SIZE * N8_SizeScale) -
				(hd->horizontal_size %
				(MIN_CU_SIZE * N8_SizeScale));
		} else
			img->auto_crop_right = 0;

#if !INTERLACE_CODING
		if (hd->progressive_sequence) /**/
#endif
		{
			if (hd->vertical_size %
				(MIN_CU_SIZE * N8_SizeScale) != 0) {
				img->auto_crop_bottom =
				(MIN_CU_SIZE * N8_SizeScale) -
				(hd->vertical_size %
				(MIN_CU_SIZE * N8_SizeScale));
			} else
				img->auto_crop_bottom = 0;
		}

		/* Reinit parameters (NOTE: need to do
		  before init_frame //*/
		img->width          =
			(hd->horizontal_size + img->auto_crop_right);
		img->height         =
			(hd->vertical_size + img->auto_crop_bottom);
		img->width_cr       = (img->width >> 1);

		if (input->chroma_format == 1)
			img->height_cr      = (img->height >> 1);

		img->PicWidthInMbs  = img->width / MIN_CU_SIZE;
		img->PicHeightInMbs = img->height / MIN_CU_SIZE;
		img->PicSizeInMbs   = img->PicWidthInMbs * img->PicHeightInMbs;
		img->max_mb_nr      = (img->width * img->height) /
			(MIN_CU_SIZE * MIN_CU_SIZE);
	}

	img->current_mb_nr = 0;
	ret = init_frame(avs2_dec);
	if (ret < 0) {
		if (ret != -ENOSPC)
			avs2_dec->bufmgr_error_flag = 1;
		return ret;
	}

	if (img->new_sequence_flag) {
		hd->next_IDRtr = img->tr;
		hd->next_IDRcoi = img->coding_order;
		img->new_sequence_flag = 0;
		img->sequence_end_flag = 0;
	} else if (img->tr > hd->next_IDRtr && hd->curr_IDRtr != hd->next_IDRtr) {
		hd->curr_IDRtr = hd->next_IDRtr;
		hd->curr_IDRcoi = hd->next_IDRcoi;
	}

	img->types = img->type;   /* jlzheng 7.15*/

	if (img->type != B_IMG) {
		hd->pre_img_type = img->type;
		hd->pre_img_types = img->types;
	}

#ifdef AML
	avs2_dec->lcu_size_log2 = log2i(avs2_dec->lcu_size);
	lcu_x_num_div = (img->width/avs2_dec->lcu_size);
	lcu_y_num_div = (img->height/avs2_dec->lcu_size);
	avs2_dec->lcu_x_num = ((img->width % avs2_dec->lcu_size) == 0) ?
		lcu_x_num_div : lcu_x_num_div+1;
	avs2_dec->lcu_y_num = ((img->height % avs2_dec->lcu_size) == 0) ?
		lcu_y_num_div : lcu_y_num_div+1;
	avs2_dec->lcu_total = avs2_dec->lcu_x_num*avs2_dec->lcu_y_num;
#endif
	return SOP;
}

int avs2_post_process(struct avs2_decoder *avs2_dec)
{
	struct ImageParameters_s *img = &avs2_dec->img;
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	int i;

	restore_b_reference(avs2_dec);
	if (!hc->cur_pic)
		return -EINVAL;

	if (img->typeb == BACKGROUND_IMG && hd->background_picture_enable) {
		if (avs2_dec->f_bg && avs2_dec->f_bg != hc->cur_pic)
			WRITE_ONCE(avs2_dec->f_bg->bg_flag, 0);

		avs2_dec->f_bg = hc->cur_pic;
		WRITE_ONCE(hc->cur_pic->bg_flag, 1);
		if (img->is_field_sequence)
			avs2_dec->bk_img_is_top_field = img->is_top_field;
	}

#if BCBR
	if (hd->background_picture_enable && hd->bcbr_enable && img->number > 0)
		updateBgReference();
#endif

	if (is_gb_picture(avs2_dec)) {
		hd->background_number++;
	} else {
		get_reference_list_info(avs2_dec, hc->str_list_reference);
		frame_postprocessing(avs2_dec);
	}

	for (i = 0; i < hd->curr_RPS.num_to_remove; i++) {
		int j = find_rps_ref(avs2_dec, hd->curr_RPS.remove_pic[i], 0);

		if (j >= 0)
			retire_ref(avs2_dec->fref[j]);
	}

	if (img->type == B_IMG)
		hc->Bframe_ctr++;
	else
		img->number++;

	return 0;
}

void init_avs2_decoder(struct avs2_decoder *avs2_dec)
{
	int32_t i, j, k;

	struct inp_par    *input = &avs2_dec->input;
	struct ImageParameters_s    *img = &avs2_dec->img;
	struct Video_Com_data_s *hc = &avs2_dec->hc;
	struct Video_Dec_data_s *hd = &avs2_dec->hd;
	if (is_avs2_print_bufmgr_detail())
		pr_info("[t] struct avs2_dec @0x%p\n", avs2_dec);
	memset(avs2_dec, 0, sizeof(struct avs2_decoder));
#ifdef AML
	avs2_dec->to_prepare_disp_count = 1;
#endif
	/*
	 * ALFParam init
	 */
	for (i = 0; i < 3; i++) {
		avs2_dec->m_alfPictureParam[i].alf_flag = 0; /*1*/
		avs2_dec->m_alfPictureParam[i].num_coeff = 9; /*1*/
		avs2_dec->m_alfPictureParam[i].filters_per_group = 3;  /*1*/
		avs2_dec->m_alfPictureParam[i].componentID = i; /*1*/
		for (j = 0; j < 16; j++) {
			avs2_dec->m_alfPictureParam[i].filterPattern[j]	= 0;
			/*16*/
		}
		for (j = 0; j < 16; j++) {
			for (k = 0; k < 9; k++) {
				avs2_dec->
				m_alfPictureParam[i].coeffmulti[j][k] = 0;
				/*16*9*/
			}
		}
	}

	img->seq_header_indicate = 0;
	img->B_discard_flag = 0;

	hd->eos = 0;

	if (input->ref_pic_order) {   /*ref order*/
		hd->dec_ref_num = 0;
	}

	/*
	memset(g_log2size, -1, MAX_CU_SIZE + 1);
	c = 2;
	for (k = 4; k <= MAX_CU_SIZE; k *= 2) {
		g_log2size[k] = c;
		c++;
	}
	 */

	avs2_dec->outprint.buffer_num = 0;

	hd->last_output = -1;
	hd->curr_IDRtr = 0;
	hd->curr_IDRcoi = 0;
	hd->next_IDRtr = 0;
	hd->next_IDRcoi = 0;
	/* Allocate Slice data struct*/
	img->number = 0;
	img->type = I_IMG;

	img->imgtr_next_P = 0;

	img->imgcoi_next_ref = 0;


	img->num_of_references = 0;
	hc->seq_header = 0;

	img->new_sequence_flag   = 1;

	hd->vec_flag = 0;

	hd->FrameNum = 0;

	/* B pictures*/
	hc->Bframe_ctr = 0;
	hc->total_frames = 0;

	/* time for total decoding session*/
	hc->tot_time = 0;

}

