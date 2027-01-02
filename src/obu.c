/*
 * Copyright © 2018, VideoLAN and dav1d authors
 * Copyright © 2018, Two Orioles, LLC
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this
 *    list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

// OBU parsing originally derived from dav1d's obu.c, reduced down to simply
// find the Sequence Header OBU and pull a few interesting pieces from it.
//
// Any other code in here is under this license:
//
// Copyright 2020 Joe Drago. All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause

#include "avif/internal.h"

#include <stdint.h>
#include <string.h>

#if defined(AVIF_CODEC_AVM)
#include "avm/avm_codec.h"
#endif

#if defined(AVIF_CODEC_AVM)
// Rice-Golomb coding with parameter n.
AVIF_NODISCARD static avifBool avifROStreamReadRG(avifROStream * s, uint32_t n, uint32_t * v)
{
    if (n > 27) {
        return AVIF_FALSE;
    }
    for (uint32_t q = 0; q < 32; q++) {
        uint32_t rgBit;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &rgBit, 1));
        if (rgBit == 0) {
            uint32_t remainder;
            AVIF_CHECK(avifROStreamReadBitsU32(s, &remainder, n));
            *v = (q << n) + remainder;
            return AVIF_TRUE;
        }
    }
    return AVIF_FALSE;
}
#endif // defined(AVIF_CODEC_AVM)

// ---------------------------------------------------------------------------
// Variables in here use snake_case to self-document from the AV1 spec and the draft AV2 spec:
//
// https://aomediacodec.github.io/av1-spec/av1-spec.pdf
//
// Originally dav1d's parse_seq_hdr() function (heavily modified and split)

AVIF_NODISCARD static avifBool parseAV1SequenceHeaderProfile(avifROStream * s, avifSequenceHeader * header)
{
    uint32_t seq_profile;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &seq_profile, 3));
    if (seq_profile > 2) {
        return AVIF_FALSE;
    }
    header->av1C.seqProfile = (uint8_t)seq_profile;
    return AVIF_TRUE;
}

#if defined(AVIF_CODEC_AVM)
AVIF_NODISCARD static avifBool parseAV2SequenceHeaderProfile(avifROStream * s, avifSequenceHeader * header)
{
    uint32_t seq_profile;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &seq_profile, 5));
    header->av1C.seqProfile = (uint8_t)seq_profile;
    return AVIF_TRUE;
}
#endif // defined(AVIF_CODEC_AVM)

AVIF_NODISCARD static avifBool parseSequenceHeaderLevelIdxAndTier(avifROStream * s, avifSequenceHeader * header)
{
    uint32_t still_picture;
    uint32_t reduced_still_picture_header;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &still_picture, 1));
    AVIF_CHECK(avifROStreamReadBitsU32(s, &reduced_still_picture_header, 1));
    header->reduced_still_picture_header = (uint8_t)reduced_still_picture_header;
    if (header->reduced_still_picture_header && !still_picture) {
        return AVIF_FALSE;
    }

    if (header->reduced_still_picture_header) {
        uint32_t seq_level_idx_0;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &seq_level_idx_0, 5));
        header->av1C.seqLevelIdx0 = (uint8_t)seq_level_idx_0;
        header->av1C.seqTier0 = 0;
    } else {
        uint32_t timing_info_present_flag;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &timing_info_present_flag, 1));
        uint32_t decoder_model_info_present_flag = 0;
        uint32_t buffer_delay_length = 0;
        if (timing_info_present_flag) {              // timing_info()
            AVIF_CHECK(avifROStreamSkipBits(s, 32)); // num_units_in_display_tick
            AVIF_CHECK(avifROStreamSkipBits(s, 32)); // time_scale
            uint32_t equal_picture_interval;
            AVIF_CHECK(avifROStreamReadBitsU32(s, &equal_picture_interval, 1));
            if (equal_picture_interval) {
                uint32_t num_ticks_per_picture_minus_1;
                // avifROStreamReadUvlc() fails when 32 leading zero bits are encountered (0xFFFFFFFFU).
                AVIF_CHECK(avifROStreamReadUvlc(s, &num_ticks_per_picture_minus_1));
            }

            AVIF_CHECK(avifROStreamReadBitsU32(s, &decoder_model_info_present_flag, 1));
            if (decoder_model_info_present_flag) { // decoder_model_info()
                uint32_t buffer_delay_length_minus_1;
                AVIF_CHECK(avifROStreamReadBitsU32(s, &buffer_delay_length_minus_1, 5));
                buffer_delay_length = buffer_delay_length_minus_1 + 1;
                AVIF_CHECK(avifROStreamSkipBits(s, 32)); // num_units_in_decoding_tick
                AVIF_CHECK(avifROStreamSkipBits(s, 10)); // buffer_removal_time_length_minus_1, frame_presentation_time_length_minus_1
            }
        }

        uint32_t initial_display_delay_present_flag;
        uint32_t operating_points_cnt_minus_1;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &initial_display_delay_present_flag, 1));
        AVIF_CHECK(avifROStreamReadBitsU32(s, &operating_points_cnt_minus_1, 5));
        const uint32_t operating_points_cnt = operating_points_cnt_minus_1 + 1;
        for (uint32_t i = 0; i < operating_points_cnt; i++) {
            AVIF_CHECK(avifROStreamSkipBits(s, 12)); // operating_point_idc
            uint32_t seq_level_idx;
            AVIF_CHECK(avifROStreamReadBitsU32(s, &seq_level_idx, 5));
            if (i == 0) {
                header->av1C.seqLevelIdx0 = (uint8_t)seq_level_idx;
                header->av1C.seqTier0 = 0;
            }
            if (seq_level_idx > 7) {
                uint32_t seq_tier;
                AVIF_CHECK(avifROStreamReadBitsU32(s, &seq_tier, 1));
                if (i == 0) {
                    header->av1C.seqTier0 = (uint8_t)seq_tier;
                }
            }
            if (decoder_model_info_present_flag) {
                uint32_t decoder_model_present_for_this_op;
                AVIF_CHECK(avifROStreamReadBitsU32(s, &decoder_model_present_for_this_op, 1));
                if (decoder_model_present_for_this_op) {                      // operating_parameters_info()
                    AVIF_CHECK(avifROStreamSkipBits(s, buffer_delay_length)); // decoder_buffer_delay
                    AVIF_CHECK(avifROStreamSkipBits(s, buffer_delay_length)); // encoder_buffer_delay
                    AVIF_CHECK(avifROStreamSkipBits(s, 1));                   // low_delay_mode_flag
                }
            }
            if (initial_display_delay_present_flag) {
                uint32_t initial_display_delay_present_for_this_op;
                AVIF_CHECK(avifROStreamReadBitsU32(s, &initial_display_delay_present_for_this_op, 1));
                if (initial_display_delay_present_for_this_op) {
                    AVIF_CHECK(avifROStreamSkipBits(s, 4)); // initial_display_delay_minus_1
                }
            }
        }
    }
    return AVIF_TRUE;
}

AVIF_NODISCARD static avifBool parseSequenceHeaderFrameMaxDimensions(avifROStream * s, avifSequenceHeader * header)
{
    uint32_t frame_width_bits_minus_1;
    uint32_t frame_height_bits_minus_1;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &frame_width_bits_minus_1, 4));
    AVIF_CHECK(avifROStreamReadBitsU32(s, &frame_height_bits_minus_1, 4));
    const uint32_t frame_width_bits = frame_width_bits_minus_1 + 1;
    const uint32_t frame_height_bits = frame_height_bits_minus_1 + 1;
    uint32_t max_frame_width_minus_1;
    uint32_t max_frame_height_minus_1;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &max_frame_width_minus_1, frame_width_bits));
    AVIF_CHECK(avifROStreamReadBitsU32(s, &max_frame_height_minus_1, frame_height_bits));
    header->maxWidth = max_frame_width_minus_1 + 1;   // max_frame_width
    header->maxHeight = max_frame_height_minus_1 + 1; // max_frame_height
    uint32_t frame_id_numbers_present_flag = 0;
    if (!header->reduced_still_picture_header) {
        AVIF_CHECK(avifROStreamReadBitsU32(s, &frame_id_numbers_present_flag, 1));
    }
    if (frame_id_numbers_present_flag) {
        AVIF_CHECK(avifROStreamSkipBits(s, 7)); // delta_frame_id_length_minus_2, additional_frame_id_length_minus_1
    }
    return AVIF_TRUE;
}

AVIF_NODISCARD static avifBool parseSequenceHeaderEnabledFeatures(avifROStream * s, avifSequenceHeader * header)
{
    AVIF_CHECK(avifROStreamSkipBits(s, 2)); // enable_filter_intra, enable_intra_edge_filter

    if (!header->reduced_still_picture_header) {
        AVIF_CHECK(avifROStreamSkipBits(s, 4)); // enable_interintra_compound, enable_masked_compound, enable_warped_motion, enable_dual_filter
        uint32_t enable_order_hint;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &enable_order_hint, 1));
        if (enable_order_hint) {
            AVIF_CHECK(avifROStreamSkipBits(s, 2)); // enable_jnt_comp, enable_ref_frame_mvs
        }

        uint32_t seq_force_screen_content_tools = 0;
        uint32_t seq_choose_screen_content_tools;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &seq_choose_screen_content_tools, 1));
        if (seq_choose_screen_content_tools) {
            seq_force_screen_content_tools = 2;
        } else {
            AVIF_CHECK(avifROStreamReadBitsU32(s, &seq_force_screen_content_tools, 1));
        }
        if (seq_force_screen_content_tools > 0) {
            uint32_t seq_choose_integer_mv;
            AVIF_CHECK(avifROStreamReadBitsU32(s, &seq_choose_integer_mv, 1));
            if (!seq_choose_integer_mv) {
                AVIF_CHECK(avifROStreamSkipBits(s, 1)); // seq_force_integer_mv
            }
        }
        if (enable_order_hint) {
            AVIF_CHECK(avifROStreamSkipBits(s, 3)); // order_hint_bits_minus_1
        }
    }

    return AVIF_TRUE;
}

// Note: Does not parse separate_uv_delta_q.
AVIF_NODISCARD static avifBool parseAV1SequenceHeaderColorConfig(avifROStream * s, avifSequenceHeader * header)
{
    header->bitDepth = 8;
    header->chromaSamplePosition = AVIF_CHROMA_SAMPLE_POSITION_UNKNOWN;
    header->av1C.chromaSamplePosition = (uint8_t)header->chromaSamplePosition;
    uint32_t high_bitdepth;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &high_bitdepth, 1));
    header->av1C.highBitdepth = (uint8_t)high_bitdepth;
    if ((header->av1C.seqProfile == 2) && high_bitdepth) {
        uint32_t twelve_bit;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &twelve_bit, 1));
        header->bitDepth = twelve_bit ? 12 : 10;
        header->av1C.twelveBit = (uint8_t)twelve_bit;
    } else /* if (seq_profile <= 2) */ {
        header->bitDepth = high_bitdepth ? 10 : 8;
        header->av1C.twelveBit = 0;
    }
    uint32_t mono_chrome = 0;
    if (header->av1C.seqProfile != 1) {
        AVIF_CHECK(avifROStreamReadBitsU32(s, &mono_chrome, 1));
    }
    header->av1C.monochrome = (uint8_t)mono_chrome;
    uint32_t color_description_present_flag;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &color_description_present_flag, 1));
    if (color_description_present_flag) {
        uint32_t color_primaries;
        uint32_t transfer_characteristics;
        uint32_t matrix_coefficients;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &color_primaries, 8));
        AVIF_CHECK(avifROStreamReadBitsU32(s, &transfer_characteristics, 8));
        AVIF_CHECK(avifROStreamReadBitsU32(s, &matrix_coefficients, 8));
        header->colorPrimaries = (avifColorPrimaries)color_primaries;
        header->transferCharacteristics = (avifTransferCharacteristics)transfer_characteristics;
        header->matrixCoefficients = (avifMatrixCoefficients)matrix_coefficients;
    } else {
        header->colorPrimaries = AVIF_COLOR_PRIMARIES_UNSPECIFIED;
        header->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_UNSPECIFIED;
        header->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_UNSPECIFIED;
    }
    if (mono_chrome) {
        uint32_t color_range;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &color_range, 1));
        header->range = color_range ? AVIF_RANGE_FULL : AVIF_RANGE_LIMITED;
        header->av1C.chromaSubsamplingX = 1;
        header->av1C.chromaSubsamplingY = 1;
        header->yuvFormat = AVIF_PIXEL_FORMAT_YUV400;
    } else if (header->colorPrimaries == AVIF_COLOR_PRIMARIES_BT709 &&
               header->transferCharacteristics == AVIF_TRANSFER_CHARACTERISTICS_SRGB &&
               header->matrixCoefficients == AVIF_MATRIX_COEFFICIENTS_IDENTITY) {
        header->range = AVIF_RANGE_FULL;
        header->av1C.chromaSubsamplingX = 0;
        header->av1C.chromaSubsamplingY = 0;
        header->yuvFormat = AVIF_PIXEL_FORMAT_YUV444;
    } else {
        uint32_t subsampling_x = 0;
        uint32_t subsampling_y = 0;
        uint32_t color_range;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &color_range, 1));
        header->range = color_range ? AVIF_RANGE_FULL : AVIF_RANGE_LIMITED;
        switch (header->av1C.seqProfile) {
            case 0:
                subsampling_x = 1;
                subsampling_y = 1;
                header->yuvFormat = AVIF_PIXEL_FORMAT_YUV420;
                break;
            case 1:
                subsampling_x = 0;
                subsampling_y = 0;
                header->yuvFormat = AVIF_PIXEL_FORMAT_YUV444;
                break;
            case 2:
                if (header->bitDepth == 12) {
                    AVIF_CHECK(avifROStreamReadBitsU32(s, &subsampling_x, 1));
                    if (subsampling_x) {
                        AVIF_CHECK(avifROStreamReadBitsU32(s, &subsampling_y, 1));
                    }
                } else {
                    subsampling_x = 1;
                    subsampling_y = 0;
                }
                if (subsampling_x) {
                    header->yuvFormat = subsampling_y ? AVIF_PIXEL_FORMAT_YUV420 : AVIF_PIXEL_FORMAT_YUV422;
                } else {
                    header->yuvFormat = AVIF_PIXEL_FORMAT_YUV444;
                }
                break;
            default:
                return AVIF_FALSE;
        }

        if (subsampling_x && subsampling_y) {
            uint32_t chroma_sample_position;
            AVIF_CHECK(avifROStreamReadBitsU32(s, &chroma_sample_position, 2));
            header->chromaSamplePosition = (avifChromaSamplePosition)chroma_sample_position;
            header->av1C.chromaSamplePosition = (uint8_t)header->chromaSamplePosition;
        }
        header->av1C.chromaSubsamplingX = (uint8_t)subsampling_x;
        header->av1C.chromaSubsamplingY = (uint8_t)subsampling_y;
    }

    return AVIF_TRUE;
}

#if defined(AVIF_CODEC_AVM)
enum
{
    AV2_CHROMA_FORMAT_420 = 0,
    AV2_CHROMA_FORMAT_400 = 1,
    AV2_CHROMA_FORMAT_444 = 2,
    AV2_CHROMA_FORMAT_422 = 3,
};

static avifChromaSamplePosition av2ChromaSamplePositionToAv1ChromaSamplePosition(uint32_t av2ChromaSamplePosition)
{
    if (av2ChromaSamplePosition == 0) {
        // AVM_CSP_LEFT: Horizontal offset 0, vertical offset 0.5
        return AVIF_CHROMA_SAMPLE_POSITION_VERTICAL;
    } else if (av2ChromaSamplePosition == 1) {
        // AVM_CSP_CENTER: Horizontal offset 0.5, vertical offset 0.5
        return AVIF_CHROMA_SAMPLE_POSITION_UNKNOWN;
    } else if (av2ChromaSamplePosition == 2) {
        // AVM_CSP_TOPLEFT: Horizontal offset 0, vertical offset 0
        return AVIF_CHROMA_SAMPLE_POSITION_COLOCATED;
    } else {
        return AVIF_CHROMA_SAMPLE_POSITION_UNKNOWN;
    }
}

AVIF_NODISCARD static avifBool parseAV2ChromaFormatBitdepth(avifROStream * s, avifSequenceHeader * header)
{
    uint32_t chromaFormatIdc;
    uint32_t bitdepthIdx;
    AVIF_CHECK(avifROStreamReadUvlc(s, &chromaFormatIdc));
    AVIF_CHECK(avifROStreamReadUvlc(s, &bitdepthIdx));
    if (bitdepthIdx == 0) {
        header->bitDepth = 10;
    } else if (bitdepthIdx == 1) {
        header->bitDepth = 8;
    } else if (bitdepthIdx == 2) {
        header->bitDepth = 12;
    } else {
        return AVIF_FALSE;
    }
    header->av1C.highBitdepth = header->bitDepth > 8;
    header->av1C.twelveBit = header->bitDepth == 12;
    header->av1C.monochrome = chromaFormatIdc == AV2_CHROMA_FORMAT_400;

    if (header->av1C.monochrome) {
        header->av1C.chromaSubsamplingX = 1;
        header->av1C.chromaSubsamplingY = 1;
        header->yuvFormat = AVIF_PIXEL_FORMAT_YUV400;
    } else if (chromaFormatIdc == AV2_CHROMA_FORMAT_420) {
        header->av1C.chromaSubsamplingX = 1;
        header->av1C.chromaSubsamplingY = 1;
        header->yuvFormat = AVIF_PIXEL_FORMAT_YUV420;
    } else if (chromaFormatIdc == AV2_CHROMA_FORMAT_444) {
        header->av1C.chromaSubsamplingX = 0;
        header->av1C.chromaSubsamplingY = 0;
        header->yuvFormat = AVIF_PIXEL_FORMAT_YUV444;
    } else if (chromaFormatIdc == AV2_CHROMA_FORMAT_422) {
        header->av1C.chromaSubsamplingX = 1;
        header->av1C.chromaSubsamplingY = 0;
        header->yuvFormat = AVIF_PIXEL_FORMAT_YUV422;
    } else {
        return AVIF_FALSE;
    }

    return AVIF_TRUE;
}
#endif // defined(AVIF_CODEC_AVM)

AVIF_NODISCARD static avifBool parseAV1SequenceHeader(avifROStream * s, avifSequenceHeader * header)
{
    AVIF_CHECK(parseAV1SequenceHeaderProfile(s, header));
    AVIF_CHECK(parseSequenceHeaderLevelIdxAndTier(s, header));

    AVIF_CHECK(parseSequenceHeaderFrameMaxDimensions(s, header));
    AVIF_CHECK(avifROStreamSkipBits(s, 1)); // use_128x128_superblock
    AVIF_CHECK(parseSequenceHeaderEnabledFeatures(s, header));

    AVIF_CHECK(avifROStreamSkipBits(s, 3)); // enable_superres, enable_cdef, enable_restoration

    AVIF_CHECK(parseAV1SequenceHeaderColorConfig(s, header));
    if (!header->av1C.monochrome) {
        AVIF_CHECK(avifROStreamSkipBits(s, 1)); // separate_uv_delta_q
    }

    AVIF_CHECK(avifROStreamSkipBits(s, 1)); // film_grain_params_present
    return AVIF_TRUE;
}

#if defined(AVIF_CODEC_AVM)
static uint32_t avifCeilLog2(uint32_t x)
{
    if (x < 2) {
        return 0;
    }
    uint32_t i = 1;
    uint32_t p = 2;
    while (p < x) {
        i++;
        p <<= 1;
    }
    return i;
}

// See read_sequence_header_obu() in av2/decoder/obu.c.
AVIF_NODISCARD static avifBool parseAV2SequenceHeader(avifROStream * s, avifSequenceHeader * header)
{
    uint32_t seqHeaderId;
    AVIF_CHECK(avifROStreamReadUvlc(s, &seqHeaderId));
    if (seqHeaderId >= 16) {
        return AVIF_FALSE;
    }

    AVIF_CHECK(parseAV2SequenceHeaderProfile(s, header));
    uint32_t singlePictureHeaderFlag;
    uint32_t seqLevelIdx0;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &singlePictureHeaderFlag, 1)); // single_picture_header_flag
    AVIF_CHECK(avifROStreamReadBitsU32(s, &seqLevelIdx0, 5));
    header->reduced_still_picture_header = (uint8_t)singlePictureHeaderFlag;
    header->av1C.seqLevelIdx0 = (uint8_t)seqLevelIdx0;
    if (header->av1C.seqLevelIdx0 >= 4 && !header->reduced_still_picture_header) {
        uint32_t seqTier0;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &seqTier0, 1));
        header->av1C.seqTier0 = (uint8_t)seqTier0;
    } else {
        header->av1C.seqTier0 = 0;
    }

    AVIF_CHECK(parseAV2ChromaFormatBitdepth(s, header));

    if (!header->reduced_still_picture_header) {
        AVIF_CHECK(avifROStreamSkipBits(s, 3)); // seq_lcr_id
        AVIF_CHECK(avifROStreamSkipBits(s, 1)); // still_picture
        AVIF_CHECK(avifROStreamSkipBits(s, 2)); // max_tlayer_id
        uint32_t maxMlayerId;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &maxMlayerId, 3)); // max_mlayer_id
        if (maxMlayerId > 0) {
            const uint32_t n = avifCeilLog2(maxMlayerId + 1);
            AVIF_CHECK(avifROStreamSkipBits(s, n)); // seq_max_mlayer_cnt_minus_1
        }
        AVIF_CHECK(avifROStreamSkipBits(s, 1)); // monotonic_output_order_flag
    }

    uint32_t frame_width_bits_minus_1;
    uint32_t frame_height_bits_minus_1;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &frame_width_bits_minus_1, 4));
    AVIF_CHECK(avifROStreamReadBitsU32(s, &frame_height_bits_minus_1, 4));
    const uint32_t frame_width_bits = frame_width_bits_minus_1 + 1;
    const uint32_t frame_height_bits = frame_height_bits_minus_1 + 1;
    uint32_t max_frame_width_minus_1;
    uint32_t max_frame_height_minus_1;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &max_frame_width_minus_1, frame_width_bits));
    AVIF_CHECK(avifROStreamReadBitsU32(s, &max_frame_height_minus_1, frame_height_bits));
    header->maxWidth = max_frame_width_minus_1 + 1;   // max_frame_width
    header->maxHeight = max_frame_height_minus_1 + 1; // max_frame_height

    header->colorPrimaries = AVIF_COLOR_PRIMARIES_UNSPECIFIED;
    header->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_UNSPECIFIED;
    header->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_UNSPECIFIED;
    header->range = AVIF_RANGE_LIMITED;

    header->chromaSamplePosition = AVIF_CHROMA_SAMPLE_POSITION_UNKNOWN;
    header->av1C.chromaSamplePosition = (uint8_t)header->chromaSamplePosition;

    // Other ignored fields.
    return AVIF_TRUE;
}

// See av2_read_content_interpretation_obu() in av2/decoder/obu_ci.c.
AVIF_NODISCARD static avifBool parseAV2ContentInterpretation(avifROStream * s, avifSequenceHeader * header)
{
    uint32_t scanTypeIdc;
    uint32_t colorDescriptionPresent;
    uint32_t chromaSamplePositionPresent;
    AVIF_CHECK(avifROStreamReadBitsU32(s, &scanTypeIdc, 2));                 // ci_scan_type_idc
    AVIF_CHECK(avifROStreamReadBitsU32(s, &colorDescriptionPresent, 1));     // ci_color_description_present_flag
    AVIF_CHECK(avifROStreamReadBitsU32(s, &chromaSamplePositionPresent, 1)); // ci_chroma_sample_position_present_flag
    AVIF_CHECK(avifROStreamSkipBits(s, 1));                                  // ci_aspect_ratio_info_present_flag
    AVIF_CHECK(avifROStreamSkipBits(s, 1));                                  // ci_timing_info_present_flag
    AVIF_CHECK(avifROStreamSkipBits(s, 2));                                  // ci_reserved_2bit

    if (colorDescriptionPresent) {
        // Override the default CICP values.
        uint32_t colorDescriptionIdc;
        AVIF_CHECK(avifROStreamReadRG(s, 2, &colorDescriptionIdc)); // color_description_idc
        if (colorDescriptionIdc > 127) {
            return AVIF_FALSE;
        }
        if (colorDescriptionIdc == 0) {
            // Explicitly signaled
            uint32_t color_primaries;
            uint32_t transfer_characteristics;
            uint32_t matrix_coefficients;
            AVIF_CHECK(avifROStreamReadBitsU32(s, &color_primaries, 8));
            AVIF_CHECK(avifROStreamReadBitsU32(s, &transfer_characteristics, 8));
            AVIF_CHECK(avifROStreamReadBitsU32(s, &matrix_coefficients, 8));
            header->colorPrimaries = (avifColorPrimaries)color_primaries;
            header->transferCharacteristics = (avifTransferCharacteristics)transfer_characteristics;
            header->matrixCoefficients = (avifMatrixCoefficients)matrix_coefficients;
        } else if (colorDescriptionIdc == 1) {
            // BT.709 SDR
            header->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;                   // 1
            header->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_BT709; // 1
            header->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT709;           // 1
        } else if (colorDescriptionIdc == 2) {
            // BT.2100 PQ
            header->colorPrimaries = AVIF_COLOR_PRIMARIES_BT2100;               // 9
            header->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_PQ; // 16
            header->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT2020_NCL;   // 9
        } else if (colorDescriptionIdc == 3) {
            // BT.2100 HLG
            header->colorPrimaries = AVIF_COLOR_PRIMARIES_BT2100;                // 9
            header->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_HLG; // 18
            header->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT2020_NCL;    // 9
        } else if (colorDescriptionIdc == 4) {
            // sRGB
            header->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;                  // 1
            header->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_SRGB; // 13
            header->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;       // 0
        } else if (colorDescriptionIdc == 5) {
            // sYCC
            header->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;                  // 1
            header->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_SRGB; // 13
            header->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT470BG;        // 5
        } else {
            // Reserved
            header->colorPrimaries = AVIF_COLOR_PRIMARIES_UNSPECIFIED;                   // 2
            header->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_UNSPECIFIED; // 2
            header->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_UNSPECIFIED;           // 2
        }
        uint32_t color_range;
        AVIF_CHECK(avifROStreamReadBitsU32(s, &color_range, 1));
        header->range = color_range ? AVIF_RANGE_FULL : AVIF_RANGE_LIMITED;
    } else {
        // Keep the default CICP values.
    }

    if (chromaSamplePositionPresent) {
        uint32_t chromaSamplePositionTop;
        AVIF_CHECK(avifROStreamReadUvlc(s, &chromaSamplePositionTop)); // ci_chroma_sample_position[0]
        if (chromaSamplePositionTop > 5) {
            return AVIF_FALSE;
        }
        if (scanTypeIdc != 1) {
            uint32_t chromaSamplePositionBottom;
            AVIF_CHECK(avifROStreamReadUvlc(s, &chromaSamplePositionBottom)); // ci_chroma_sample_position[1]
            if (chromaSamplePositionBottom > 5) {
                return AVIF_FALSE;
            }
        }
        header->chromaSamplePosition = av2ChromaSamplePositionToAv1ChromaSamplePosition(chromaSamplePositionTop);
        header->av1C.chromaSamplePosition = (uint8_t)header->chromaSamplePosition;
    }

    // Other ignored fields.
    return AVIF_TRUE;
}
#endif // defined(AVIF_CODEC_AVM)

AVIF_NODISCARD static avifBool av1SequenceHeaderParse(avifSequenceHeader * header, const avifROData * sample)
{
    avifROData obus = *sample;
    avifROStream s;
    avifROStreamStart(&s, &obus, NULL, NULL);

    // Find the sequence header OBU
    while (avifROStreamHasBytesLeft(&s, 1)) {
        // obu_header()
        uint32_t obu_forbidden_bit;
        uint32_t obu_type;
        uint32_t obu_extension_flag;
        uint32_t obu_has_size_field;
        AVIF_CHECK(avifROStreamReadBitsU32(&s, &obu_forbidden_bit, 1));
        if (obu_forbidden_bit != 0) {
            return AVIF_FALSE;
        }
        AVIF_CHECK(avifROStreamReadBitsU32(&s, &obu_type, 4));
        AVIF_CHECK(avifROStreamReadBitsU32(&s, &obu_extension_flag, 1));
        AVIF_CHECK(avifROStreamReadBitsU32(&s, &obu_has_size_field, 1));
        AVIF_CHECK(avifROStreamSkipBits(&s, 1)); // obu_reserved_1bit

        if (obu_extension_flag) {                    // obu_extension_header()
            AVIF_CHECK(avifROStreamSkipBits(&s, 8)); // temporal_id, spatial_id, extension_header_reserved_3bits
        }

        size_t obu_size = 0;
        if (obu_has_size_field) {
            uint32_t obu_size_u32;
            AVIF_CHECK(avifROStreamReadUleb128(&s, &obu_size_u32));
            obu_size = obu_size_u32;
        } else {
            obu_size = avifROStreamRemainingBytes(&s);
        }

        avifROData payloadRaw;
        avifROStream payloadStream;
        AVIF_CHECK(avifROStreamReadSubStream(&s, &payloadStream, &payloadRaw, obu_size, NULL));

        if (obu_type == 1) { // Sequence Header
            return parseAV1SequenceHeader(&payloadStream, header);
        }
    }
    return AVIF_FALSE;
}

#if defined(AVIF_CODEC_AVM)
AVIF_NODISCARD static avifBool av2SequenceHeaderParse(avifSequenceHeader * header, const avifROData * sample)
{
    avifBool sequenceHeaderFound = AVIF_FALSE;
    avifROData firstSeqHdrRaw = AVIF_DATA_EMPTY;
    avifROData obus = *sample;
    avifROStream s;
    avifROStreamStart(&s, &obus, NULL, NULL);

    // Find the Sequence Header OBU, and the Content Interpretation OBU (mlayer_id == 0) if any.
    while (avifROStreamHasBytesLeft(&s, 1)) {
        uint32_t obuSize;
        AVIF_CHECK(avifROStreamReadUleb128(&s, &obuSize));

        // obuSize covers obu_header() plus the OBU payload.
        avifROData obuRaw;
        avifROStream obuStream;
        AVIF_CHECK(avifROStreamReadSubStream(&s, &obuStream, &obuRaw, obuSize, NULL));

        // obu_header()
        uint32_t obuHeaderExtensionFlag;
        uint32_t obuType;
        AVIF_CHECK(avifROStreamReadBitsU32(&obuStream, &obuHeaderExtensionFlag, 1));
        AVIF_CHECK(avifROStreamReadBitsU32(&obuStream, &obuType, 5));
        AVIF_CHECK(avifROStreamSkipBits(&obuStream, 2)); // obu_tlayer_id

        uint32_t obuMlayerId = 0;
        if (obuHeaderExtensionFlag) {
            AVIF_CHECK(avifROStreamReadBitsU32(&obuStream, &obuMlayerId, 3)); // obu_mlayer_id
            AVIF_CHECK(avifROStreamSkipBits(&obuStream, 5));                  // obu_xlayer_id
        }

        if (obuType == OBU_SEQUENCE_HEADER) {
            if (sequenceHeaderFound) {
                // AV2 section 7.5 allows repeated byte-identical Sequence Header OBUs within a CVS.
                if (obuRaw.size != firstSeqHdrRaw.size || memcmp(firstSeqHdrRaw.data, obuRaw.data, obuRaw.size) != 0) {
                    return AVIF_FALSE;
                }
            } else {
                AVIF_CHECK(parseAV2SequenceHeader(&obuStream, header));
                firstSeqHdrRaw = obuRaw;
                sequenceHeaderFound = AVIF_TRUE;
            }
        } else if (obuType == OBU_CONTENT_INTERPRETATION) { // optional
            if (!sequenceHeaderFound) {
                return AVIF_FALSE;
            }
            if (obuMlayerId == 0) {
                AVIF_CHECK(parseAV2ContentInterpretation(&obuStream, header));
                break;
            }
        }
    }
    return sequenceHeaderFound;
}
#endif // defined(AVIF_CODEC_AVM)

avifBool avifSequenceHeaderParse(avifSequenceHeader * header, const avifROData * sample, avifCodecType codecType)
{
    switch (codecType) {
        case AVIF_CODEC_TYPE_AV1:
            return av1SequenceHeaderParse(header, sample);
#if defined(AVIF_CODEC_AVM)
        case AVIF_CODEC_TYPE_AV2:
            return av2SequenceHeaderParse(header, sample);
#endif
        default:
            return AVIF_FALSE;
    }
}
