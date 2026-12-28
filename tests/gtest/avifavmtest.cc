// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <iterator>
#include <vector>

#include "avif/avif.h"
#include "avif/internal.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

using testing::Combine;
using testing::Values;

namespace avif {
namespace {

class AvmTest : public testing::TestWithParam<
                    std::tuple</*width=*/int, /*height=*/int, /*depth=*/int,
                               avifPixelFormat, /*alpha=*/bool>> {};

TEST_P(AvmTest, EncodeDecode) {
  const int width = std::get<0>(GetParam());
  const int height = std::get<1>(GetParam());
  const int depth = std::get<2>(GetParam());
  const avifPixelFormat format = std::get<3>(GetParam());
  const bool alpha = std::get<4>(GetParam());

  ImagePtr image = testutil::CreateImage(
      width, height, depth, format, alpha ? AVIF_PLANES_ALL : AVIF_PLANES_YUV);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->codecChoice = AVIF_CODEC_CHOICE_AVM;
  testutil::AvifRwData encoded;
  ASSERT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded),
            AVIF_RESULT_OK);

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  // No need to set AVIF_CODEC_CHOICE_AVM. The decoder should recognize AV2.
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            AVIF_RESULT_OK);

  // Verify that the input and decoded images are close.
  EXPECT_GT(testutil::GetPsnr(*image, *decoded), 36.4);

  // Forcing an AV1 decoding codec should fail.
  for (avifCodecChoice av1_codec :
       {AVIF_CODEC_CHOICE_AOM, AVIF_CODEC_CHOICE_DAV1D,
        AVIF_CODEC_CHOICE_LIBGAV1}) {
    decoder->codecChoice = av1_codec;
    // An error is expected because av1_codec is not enabled or because we are
    // trying to decode an AV2 file with an AV1 codec.
    ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                    encoded.size),
              avifCodecName(av1_codec, AVIF_CODEC_FLAG_CAN_DECODE)
                  ? AVIF_RESULT_DECODE_COLOR_FAILED
                  : AVIF_RESULT_NO_CODEC_AVAILABLE);
  }
}

INSTANTIATE_TEST_SUITE_P(Basic, AvmTest,
                         Combine(/*width=*/Values(12), /*height=*/Values(34),
                                 /*depth=*/Values(8),
                                 Values(AVIF_PIXEL_FORMAT_YUV400,
                                        AVIF_PIXEL_FORMAT_YUV420,
                                        AVIF_PIXEL_FORMAT_YUV444),
                                 /*alpha=*/Values(false, true)));

INSTANTIATE_TEST_SUITE_P(Tiny, AvmTest,
                         Combine(/*width=*/Values(1), /*height=*/Values(1),
                                 /*depth=*/Values(8, 10),
                                 Values(AVIF_PIXEL_FORMAT_YUV444),
                                 /*alpha=*/Values(false)));

// avm does not support 12-bit as of today.
INSTANTIATE_TEST_SUITE_P(DISABLED_Tiny12bit, AvmTest,
                         Combine(/*width=*/Values(1), /*height=*/Values(1),
                                 /*depth=*/Values(12),
                                 Values(AVIF_PIXEL_FORMAT_YUV444),
                                 /*alpha=*/Values(false)));

INSTANTIATE_TEST_SUITE_P(HighBitDepthAndEvenDimensions, AvmTest,
                         Combine(/*width=*/Values(5), /*height=*/Values(34),
                                 /*depth=*/Values(10),
                                 Values(AVIF_PIXEL_FORMAT_YUV400,
                                        AVIF_PIXEL_FORMAT_YUV420,
                                        AVIF_PIXEL_FORMAT_YUV444),
                                 /*alpha=*/Values(true)));

// avm does not support 12-bit as of today.
INSTANTIATE_TEST_SUITE_P(DISABLED_HighBitDepthAndEvenDimensions12bit, AvmTest,
                         Combine(/*width=*/Values(5), /*height=*/Values(34),
                                 /*depth=*/Values(12),
                                 Values(AVIF_PIXEL_FORMAT_YUV400,
                                        AVIF_PIXEL_FORMAT_YUV420,
                                        AVIF_PIXEL_FORMAT_YUV444),
                                 /*alpha=*/Values(true)));

// Triggers "Fatal: Unsupported image conversion" in aom/src/aom_image.c.
// TODO(yguyon): Implement or fix in avm then test the following combinations.
INSTANTIATE_TEST_SUITE_P(DISABLED_Broken, AvmTest,
                         Combine(/*width=*/Values(1), /*height=*/Values(34),
                                 /*depth=*/Values(8, 10, 12),
                                 Values(AVIF_PIXEL_FORMAT_YUV400,
                                        AVIF_PIXEL_FORMAT_YUV420,
                                        AVIF_PIXEL_FORMAT_YUV444),
                                 /*alpha=*/Values(true)));

TEST(AvmTest, Av1StillWorksWhenAvmIsEnabled) {
  if (!testutil::Av1EncoderAvailable() || !testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 codec unavailable, skip test.";
  }
  // avm is the only AV2 codec, so the default codec will be an AV1 one.

  ImagePtr image =
      testutil::CreateImage(/*width=*/64, /*height=*/64, /*depth=*/8,
                            AVIF_PIXEL_FORMAT_YUV420, AVIF_PLANES_ALL);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  testutil::AvifRwData encoded;
  ASSERT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded),
            AVIF_RESULT_OK);

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            AVIF_RESULT_OK);

  // Verify that the input and decoded images are close.
  EXPECT_GT(testutil::GetPsnr(*image, *decoded), 40.0);

  // Forcing an AV2 decoding codec should fail.
  decoder->codecChoice = AVIF_CODEC_CHOICE_AVM;
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            AVIF_RESULT_DECODE_COLOR_FAILED);
}

TEST(AvmTest, Av2SequenceHeaderAndCiParsing) {
  // Minimal valid AV2 Sequence Header OBU (obu_type = 1, seq_header_id = 0,
  // profile = 1, single_picture = 1, level = 0, chroma = 0 [420], bd = 1 [8b],
  // width_bits = 3 [4b], height_bits = 3 [4b], max_w = 15 [16], max_h = 15
  // [16]).
  const uint8_t sh_obu[] = {0x05, 0x04, 0x86, 0x0A, 0x33, 0xFF};

  // Identical repeated Sequence Header OBU must be accepted.
  std::vector<uint8_t> repeated_sh;
  repeated_sh.insert(repeated_sh.end(), std::begin(sh_obu), std::end(sh_obu));
  repeated_sh.insert(repeated_sh.end(), std::begin(sh_obu), std::end(sh_obu));
  avifSequenceHeader hdr = {};
  avifROData ro_rep = {repeated_sh.data(), repeated_sh.size()};
  EXPECT_TRUE(avifSequenceHeaderParse(&hdr, &ro_rep, AVIF_CODEC_TYPE_AV2));
  EXPECT_EQ(hdr.maxWidth, 16u);
  EXPECT_EQ(hdr.maxHeight, 16u);

  // Conflicting repeated Sequence Header OBU must be rejected.
  std::vector<uint8_t> conflicting_sh = repeated_sh;
  conflicting_sh.back() = 0xEE;
  hdr = {};
  avifROData ro_conf = {conflicting_sh.data(), conflicting_sh.size()};
  EXPECT_FALSE(avifSequenceHeaderParse(&hdr, &ro_conf, AVIF_CODEC_TYPE_AV2));

  // Repeated Sequence Header OBU with identical payload but different OBU
  // header (obu_tlayer_id = 1) must be rejected.
  std::vector<uint8_t> diff_header_sh(std::begin(sh_obu), std::end(sh_obu));
  std::vector<uint8_t> sh_tlayer1(std::begin(sh_obu), std::end(sh_obu));
  sh_tlayer1[1] |= 0x01;  // Set obu_tlayer_id = 1 in first OBU header byte.
  diff_header_sh.insert(diff_header_sh.end(), sh_tlayer1.begin(),
                        sh_tlayer1.end());
  hdr = {};
  avifROData ro_diff_hdr = {diff_header_sh.data(), diff_header_sh.size()};
  EXPECT_FALSE(
      avifSequenceHeaderParse(&hdr, &ro_diff_hdr, AVIF_CODEC_TYPE_AV2));

  // CI OBU with mlayer_id == 1 must be ignored rather than overwriting layer 0.
  const uint8_t ci_mlayer1[] = {0x04, 0xE0, 0x20, 0x60, 0x50};
  const uint8_t ci_mlayer0[] = {0x03, 0x60, 0x70, 0x38};
  std::vector<uint8_t> sh_ci1_ci0;
  sh_ci1_ci0.insert(sh_ci1_ci0.end(), std::begin(sh_obu), std::end(sh_obu));
  sh_ci1_ci0.insert(sh_ci1_ci0.end(), std::begin(ci_mlayer1),
                    std::end(ci_mlayer1));
  sh_ci1_ci0.insert(sh_ci1_ci0.end(), std::begin(ci_mlayer0),
                    std::end(ci_mlayer0));
  hdr = {};
  avifROData ro_ci = {sh_ci1_ci0.data(), sh_ci1_ci0.size()};
  EXPECT_TRUE(avifSequenceHeaderParse(&hdr, &ro_ci, AVIF_CODEC_TYPE_AV2));
  EXPECT_EQ(hdr.colorPrimaries, AVIF_COLOR_PRIMARIES_BT709);
  EXPECT_EQ(hdr.transferCharacteristics, AVIF_TRANSFER_CHARACTERISTICS_BT709);
  EXPECT_EQ(hdr.chromaSamplePosition, AVIF_CHROMA_SAMPLE_POSITION_VERTICAL);

  // Interlaced (scan_type_idc == 0) CI OBU with bottom CSP > 5 must fail.
  const uint8_t ci_bad_bottom[] = {0x03, 0x60, 0x10, 0x9C};
  std::vector<uint8_t> sh_bad_csp;
  sh_bad_csp.insert(sh_bad_csp.end(), std::begin(sh_obu), std::end(sh_obu));
  sh_bad_csp.insert(sh_bad_csp.end(), std::begin(ci_bad_bottom),
                    std::end(ci_bad_bottom));
  hdr = {};
  avifROData ro_bad = {sh_bad_csp.data(), sh_bad_csp.size()};
  EXPECT_FALSE(avifSequenceHeaderParse(&hdr, &ro_bad, AVIF_CODEC_TYPE_AV2));

  // Progressive (scan_type_idc == 1) CI OBU with top CSP > 5 must fail.
  const uint8_t ci_bad_top[] = {0x03, 0x60, 0x50, 0x38};
  std::vector<uint8_t> sh_bad_top;
  sh_bad_top.insert(sh_bad_top.end(), std::begin(sh_obu), std::end(sh_obu));
  sh_bad_top.insert(sh_bad_top.end(), std::begin(ci_bad_top),
                    std::end(ci_bad_top));
  hdr = {};
  avifROData ro_bad_top = {sh_bad_top.data(), sh_bad_top.size()};
  EXPECT_FALSE(avifSequenceHeaderParse(&hdr, &ro_bad_top, AVIF_CODEC_TYPE_AV2));

  // CI OBU with overflowing Rice-Golomb color_description_idc must fail.
  const uint8_t ci_bad_color_desc[] = {0x06, 0x60, 0x60, 0xFF,
                                       0xFF, 0xFF, 0xFF};
  std::vector<uint8_t> sh_bad_color_desc;
  sh_bad_color_desc.insert(sh_bad_color_desc.end(), std::begin(sh_obu),
                           std::end(sh_obu));
  sh_bad_color_desc.insert(sh_bad_color_desc.end(),
                           std::begin(ci_bad_color_desc),
                           std::end(ci_bad_color_desc));
  hdr = {};
  avifROData ro_bad_cd = {sh_bad_color_desc.data(), sh_bad_color_desc.size()};
  EXPECT_FALSE(avifSequenceHeaderParse(&hdr, &ro_bad_cd, AVIF_CODEC_TYPE_AV2));
}

// Caller codec-specific options must not be overwritten by post-init defaults.
TEST(AvmTest, CodecSpecificOptionOverride) {
  ImagePtr image = testutil::CreateImage(
      /*width=*/16, /*height=*/16, /*depth=*/8, AVIF_PIXEL_FORMAT_YUV420,
      AVIF_PLANES_YUV, AVIF_RANGE_FULL);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  // Use speed 1 (< 2) so libavm does not unconditionally disable extended/4-way
  // partitions.
  EncoderPtr default_encoder(avifEncoderCreate());
  ASSERT_NE(default_encoder, nullptr);
  default_encoder->codecChoice = AVIF_CODEC_CHOICE_AVM;
  default_encoder->speed = 1;
  testutil::AvifRwData encoded_default;
  ASSERT_EQ(
      avifEncoderWrite(default_encoder.get(), image.get(), &encoded_default),
      AVIF_RESULT_OK);
  ASSERT_GT(encoded_default.size, 0u);

  EncoderPtr override_encoder(avifEncoderCreate());
  ASSERT_NE(override_encoder, nullptr);
  override_encoder->codecChoice = AVIF_CODEC_CHOICE_AVM;
  override_encoder->speed = 1;
  ASSERT_EQ(avifEncoderSetCodecSpecificOption(override_encoder.get(),
                                              "enable-ext-partitions", "1"),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifEncoderSetCodecSpecificOption(
                override_encoder.get(), "enable-uneven-4way-partitions", "1"),
            AVIF_RESULT_OK);
  testutil::AvifRwData encoded_override;
  ASSERT_EQ(
      avifEncoderWrite(override_encoder.get(), image.get(), &encoded_override),
      AVIF_RESULT_OK);
  ASSERT_GT(encoded_override.size, 0u);
  EXPECT_NE(
      std::vector<uint8_t>(encoded_default.data,
                           encoded_default.data + encoded_default.size),
      std::vector<uint8_t>(encoded_override.data,
                           encoded_override.data + encoded_override.size));

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(),
                                  encoded_override.data, encoded_override.size),
            AVIF_RESULT_OK);
}

TEST(AvmTest, CodecSpecificOptionRejectsEqualsInKey) {
  ImagePtr image = testutil::CreateImage(
      /*width=*/16, /*height=*/16, /*depth=*/8, AVIF_PIXEL_FORMAT_YUV420,
      AVIF_PLANES_YUV, AVIF_RANGE_FULL);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->codecChoice = AVIF_CODEC_CHOICE_AVM;
  encoder->speed = 9;
  ASSERT_EQ(avifEncoderSetCodecSpecificOption(encoder.get(), "tune=ssim", "1"),
            AVIF_RESULT_OK);
  testutil::AvifRwData encoded;
  EXPECT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded),
            AVIF_RESULT_INVALID_CODEC_SPECIFIC_OPTION);
}

// 10-bit quality=100 must enable AV2 lossless mode (min_qp = -48), and lossy
// quality=84 (10-bit quantizer == 0) must not be treated as lossless.
TEST(AvmTest, HighBitDepthLosslessAndQuality84) {
  ImagePtr image = testutil::CreateImage(
      /*width=*/16, /*height=*/16, /*depth=*/10, AVIF_PIXEL_FORMAT_YUV444,
      AVIF_PLANES_YUV, AVIF_RANGE_FULL);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->codecChoice = AVIF_CODEC_CHOICE_AVM;
  encoder->speed = 9;
  encoder->quality = AVIF_QUALITY_LOSSLESS;
  testutil::AvifRwData encoded_lossless;
  ASSERT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded_lossless),
            AVIF_RESULT_OK);

  ImagePtr decoded_lossless(avifImageCreateEmpty());
  ASSERT_NE(decoded_lossless, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded_lossless.get(),
                                  encoded_lossless.data, encoded_lossless.size),
            AVIF_RESULT_OK);
  EXPECT_TRUE(testutil::AreImagesEqual(*image, *decoded_lossless));

  // 10-bit quality=84 maps to quantizer=0 (lossy in AV2 10-bit, since lossless
  // is -48). Verify it does not trigger lossless mode.
  ImagePtr grad10 = testutil::CreateImage(
      /*width=*/32, /*height=*/32, /*depth=*/10, AVIF_PIXEL_FORMAT_YUV444,
      AVIF_PLANES_YUV, AVIF_RANGE_FULL);
  ASSERT_NE(grad10, nullptr);
  testutil::FillImageGradient(grad10.get());

  EncoderPtr enc84(avifEncoderCreate());
  ASSERT_NE(enc84, nullptr);
  enc84->codecChoice = AVIF_CODEC_CHOICE_AVM;
  enc84->speed = 9;
  enc84->quality = 84;
  testutil::AvifRwData encoded84;
  ASSERT_EQ(avifEncoderWrite(enc84.get(), grad10.get(), &encoded84),
            AVIF_RESULT_OK);

  EncoderPtr enc100(avifEncoderCreate());
  ASSERT_NE(enc100, nullptr);
  enc100->codecChoice = AVIF_CODEC_CHOICE_AVM;
  enc100->speed = 9;
  enc100->quality = AVIF_QUALITY_LOSSLESS;
  testutil::AvifRwData encoded100;
  ASSERT_EQ(avifEncoderWrite(enc100.get(), grad10.get(), &encoded100),
            AVIF_RESULT_OK);
  EXPECT_LT(encoded84.size, encoded100.size);
}

// ChromaSamplePosition VERTICAL and COLOCATED must translate to AVM_CSP_LEFT
// and AVM_CSP_TOPLEFT and round-trip cleanly.
TEST(AvmTest, ChromaSamplePositionRoundTrip) {
  for (avifChromaSamplePosition csp : {AVIF_CHROMA_SAMPLE_POSITION_VERTICAL,
                                       AVIF_CHROMA_SAMPLE_POSITION_COLOCATED}) {
    ImagePtr image = testutil::CreateImage(
        /*width=*/16, /*height=*/16, /*depth=*/8, AVIF_PIXEL_FORMAT_YUV420,
        AVIF_PLANES_YUV, AVIF_RANGE_FULL);
    ASSERT_NE(image, nullptr);
    image->yuvChromaSamplePosition = csp;
    testutil::FillImageGradient(image.get());

    EncoderPtr encoder(avifEncoderCreate());
    ASSERT_NE(encoder, nullptr);
    encoder->codecChoice = AVIF_CODEC_CHOICE_AVM;
    encoder->speed = 9;
    testutil::AvifRwData encoded;
    ASSERT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded),
              AVIF_RESULT_OK);

    ImagePtr decoded(avifImageCreateEmpty());
    ASSERT_NE(decoded, nullptr);
    DecoderPtr decoder(avifDecoderCreate());
    ASSERT_NE(decoder, nullptr);
    ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                    encoded.size),
              AVIF_RESULT_OK);
    EXPECT_EQ(decoded->yuvChromaSamplePosition, csp);
  }
}

}  // namespace
}  // namespace avif
