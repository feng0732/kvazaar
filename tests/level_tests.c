/*****************************************************************************
 * This file is part of Kvazaar HEVC encoder.
 *
 * Copyright (c) 2026, project contributors
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 * * Redistributions of source code must retain the above copyright notice, this
 *   list of conditions and the following disclaimer.
 *
 * * Redistributions in binary form must reproduce the above copyright notice, this
 *   list of conditions and the following disclaimer in the documentation and/or
 *   other materials provided with the distribution.
 *
 * * Neither the name of the Tampere University or ITU/ISO/IEC nor the names of its
 *   contributors may be used to endorse or promote products derived from
 *   this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 * INCLUDING NEGLIGENCE OR OTHERWISE ARISING IN ANY WAY OUT OF THE USE OF THIS
 ****************************************************************************/

#include "greatest/greatest.h"

#include "cfg.h"

#include <stdint.h>

/* Build a default configuration (random-access GOP of length 16). */
static kvz_config *make_config(void)
{
  kvz_config *cfg = kvz_config_alloc();
  if (!cfg) {
    return NULL;
  }
  kvz_config_init(cfg);
  return cfg;
}

/* Select a level and check the returned level and maximum bitrate. */
static int select_level(kvz_config *cfg, uint32_t w, uint32_t h,
                        uint64_t rate_num, uint64_t rate_denom,
                        uint8_t *level, uint32_t *max_bitrate)
{
  return kvz_config_select_level(cfg, w, h, rate_num, rate_denom,
                                 level, max_bitrate);
}

/*
 * Default 1080p25 with the ra16 GOP signals 16 decoded picture buffers
 * (6 reference pictures plus the 15-picture reorder delay). At 1080p the
 * level 4.x MaxDpbSize is only 6, while level 5.0 derives 16, so the
 * automatic selection must be level 5.0 rather than 4.0.
 */
TEST test_auto_level_1080p_ra16_uses_dpb(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  uint8_t level = 0;
  uint32_t max_bitrate = 0;

  int fits = select_level(cfg, 1920, 1080, 25, 1, &level, &max_bitrate);

  ASSERT_EQ(fits, 1);
  ASSERT_EQ(level, 50);
  ASSERT_EQ(max_bitrate, 25000000u);

  kvz_config_destroy(cfg);
  PASS();
}

/* All-intra coding needs only ref_frames + 1 buffers; 1080p25 then fits 4.0. */
TEST test_auto_level_1080p_all_intra(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  cfg->gop_len = 0;
  cfg->gop_lowdelay = 0;

  uint8_t level = 0;
  uint32_t max_bitrate = 0;

  int fits = select_level(cfg, 1920, 1080, 25, 1, &level, &max_bitrate);

  ASSERT_EQ(fits, 1);
  ASSERT_EQ(level, 40);
  ASSERT_EQ(max_bitrate, 12000000u);

  kvz_config_destroy(cfg);
  PASS();
}

/* A VBV peak rate above the main tier level 2.0 MaxBR bumps selection to 2.1. */
TEST test_auto_level_vbv_peak_bumps_level(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  cfg->gop_len = 0;
  cfg->vbv_maxrate = 2000000; /* bits/s, > 1.5 Mbit/s level 2.0 MaxBR */
  cfg->vbv_bufsize = 1500000; /* bits, equal to the level 2.0 MaxCPB */

  uint8_t level = 0;
  uint32_t max_bitrate = 0;

  int fits = select_level(cfg, 264, 130, 25, 1, &level, &max_bitrate);

  ASSERT_EQ(fits, 1);
  ASSERT_EQ(level, 21);
  ASSERT_EQ(max_bitrate, 3000000u);

  kvz_config_destroy(cfg);
  PASS();
}

/* A VBV buffer larger than the level 2.0 MaxCPB bumps selection to 2.1. */
TEST test_auto_level_vbv_cpb_bumps_level(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  cfg->gop_len = 0;
  cfg->vbv_maxrate = 1000000; /* below the level 2.0 MaxBR */
  cfg->vbv_bufsize = 2000000; /* above the level 2.0 MaxCPB of 1.5 Mbit */

  uint8_t level = 0;
  uint32_t max_bitrate = 0;

  int fits = select_level(cfg, 264, 130, 25, 1, &level, &max_bitrate);

  ASSERT_EQ(fits, 1);
  ASSERT_EQ(level, 21);

  kvz_config_destroy(cfg);
  PASS();
}

/* High tier for a small picture starts at level 4 and uses the high MaxBR. */
TEST test_auto_level_high_tier(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  cfg->gop_len = 0;
  cfg->high_tier = 1;

  uint8_t level = 0;
  uint32_t max_bitrate = 0;

  int fits = select_level(cfg, 176, 144, 25, 1, &level, &max_bitrate);

  ASSERT_EQ(fits, 1);
  ASSERT_EQ(level, 40);
  ASSERT_EQ(max_bitrate, 30000000u);

  kvz_config_destroy(cfg);
  PASS();
}

/* A bitrate above the level 6.2 high tier limit leaves no fitting level. */
TEST test_auto_level_unsupported_bitrate(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  cfg->gop_len = 0;
  cfg->high_tier = 1;
  cfg->vbv_maxrate = 900000000; /* > 800 Mbit/s high tier level 6.2 MaxBR */
  cfg->vbv_bufsize = 200000000;

  uint8_t level = 0;
  uint32_t max_bitrate = 0;

  int fits = select_level(cfg, 1920, 1080, 25, 1, &level, &max_bitrate);

  ASSERT_EQ(fits, 0);
  ASSERT_EQ(level, 62);
  ASSERT_EQ(max_bitrate, 800000000u);

  kvz_config_destroy(cfg);
  PASS();
}

/*
 * 8K30 with the ra16 GOP needs 16 DPB buffers, but at 7680x4320 the level
 * 6.2 derivation (A-2) allows only 6, so no level fits.
 */
TEST test_auto_level_unsupported_dpb(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);

  uint8_t level = 0;
  uint32_t max_bitrate = 0;

  int fits = select_level(cfg, 7680, 4320, 30, 1, &level, &max_bitrate);

  ASSERT_EQ(fits, 0);
  ASSERT_EQ(level, 62);

  kvz_config_destroy(cfg);
  PASS();
}

/* The DPB helper counts references plus the current and reorder pictures. */
TEST test_required_dpb_pics_lowdelay(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  cfg->gop_len = 4;
  cfg->gop_lowdelay = 1;
  cfg->adaptive_gop = 0;
  for (int g = 0; g < 4; ++g) {
    cfg->gop[g].ref_neg_count = 4;
    cfg->gop[g].ref_pos_count = 0;
  }

  ASSERT_EQ(kvz_config_required_dpb_pics(cfg), 5);

  kvz_config_destroy(cfg);
  PASS();
}

/* The default ra16 GOP needs 16 buffers because of the reorder delay. */
TEST test_required_dpb_pics_ra16(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  ASSERT_EQ(cfg->gop_len, 16);
  ASSERT_EQ(kvz_config_required_dpb_pics(cfg), 16);

  kvz_config_destroy(cfg);
  PASS();
}

/* Adaptive GOP adds anchor buffers and the log2 mini-GOP reorder count. */
TEST test_required_dpb_pics_adaptive(void)
{
  kvz_config *cfg = make_config();
  ASSERT(cfg != NULL);
  cfg->gop_len = 8;
  cfg->gop_lowdelay = 0;
  cfg->adaptive_gop = 1;

  // agop_max_len = min(32, 2*8) = 16: floor_log2(16) = 4.
  // Reference max from the ra16 table entries used for the first 8 slots is
  // 6 (2 negative + 3 positive + current); the adaptive term is 4 + 2 = 6
  // and the reorder floor is 4 + 1 = 5.
  ASSERT_EQ(kvz_config_required_dpb_pics(cfg), 6);

  kvz_config_destroy(cfg);
  PASS();
}

SUITE(level_tests)
{
  RUN_TEST(test_auto_level_1080p_ra16_uses_dpb);
  RUN_TEST(test_auto_level_1080p_all_intra);
  RUN_TEST(test_auto_level_vbv_peak_bumps_level);
  RUN_TEST(test_auto_level_vbv_cpb_bumps_level);
  RUN_TEST(test_auto_level_high_tier);
  RUN_TEST(test_auto_level_unsupported_bitrate);
  RUN_TEST(test_auto_level_unsupported_dpb);
  RUN_TEST(test_required_dpb_pics_lowdelay);
  RUN_TEST(test_required_dpb_pics_ra16);
  RUN_TEST(test_required_dpb_pics_adaptive);
}
