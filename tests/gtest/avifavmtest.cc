// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include "avif/avif.h"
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
