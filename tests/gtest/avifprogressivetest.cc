// Copyright 2022 Yuan Tong. All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause

#include "avif/avif.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

class ProgressiveTest : public testing::Test {
 protected:
  static constexpr uint32_t kImageSize = 256;

  void SetUp() override {
    if (avifCodecName(AVIF_CODEC_CHOICE_AOM, AVIF_CODEC_FLAG_CAN_ENCODE) ==
        nullptr) {
      GTEST_SKIP() << "ProgressiveTest requires the AOM encoder.";
    }

    ASSERT_NE(encoder_, nullptr);
    encoder_->codecChoice = AVIF_CODEC_CHOICE_AOM;
    // The fastest speed that uses AOM_USAGE_GOOD_QUALITY.
    encoder_->speed = 6;

    ASSERT_NE(decoder_, nullptr);
    decoder_->allowProgressive = true;

    ASSERT_NE(image_, nullptr);
    testutil::FillImageGradient(image_.get());
  }

  void TestDecode(uint8_t* data, size_t size, uint32_t expect_width,
                  uint32_t expect_height, bool expect_alpha = false) {
    ASSERT_EQ(avifDecoderSetIOMemory(decoder_.get(), data, size),
              AVIF_RESULT_OK);
    ASSERT_EQ(avifDecoderParse(decoder_.get()), AVIF_RESULT_OK);
    ASSERT_EQ(decoder_->progressiveState, AVIF_PROGRESSIVE_STATE_ACTIVE);
    ASSERT_EQ(static_cast<uint32_t>(decoder_->imageCount),
              encoder_->extraLayerCount + 1);
    EXPECT_EQ(decoder_->alphaPresent, expect_alpha);

    for (uint32_t layer = 0; layer < encoder_->extraLayerCount + 1; ++layer) {
      ASSERT_EQ(avifDecoderNextImage(decoder_.get()), AVIF_RESULT_OK);
      // libavif scales frame automatically.
      ASSERT_EQ(decoder_->image->width, expect_width);
      ASSERT_EQ(decoder_->image->height, expect_height);
      if (expect_alpha) {
        ASSERT_NE(decoder_->image->alphaPlane, nullptr);
      }
      // TODO(wtc): Check avifDecoderNthImageMaxExtent().
    }
  }

  void TestDecode(uint32_t expect_width, uint32_t expect_height,
                  bool expect_alpha = false) {
    TestDecode(encoded_avif_.data, encoded_avif_.size, expect_width,
               expect_height, expect_alpha);

    // TODO(wtc): Check decoder_->image and image_ are similar, and better
    // quality layer is more similar.
  }

  EncoderPtr encoder_{avifEncoderCreate()};
  DecoderPtr decoder_{avifDecoderCreate()};

  ImagePtr image_ =
      testutil::CreateImage(kImageSize, kImageSize, 8, AVIF_PIXEL_FORMAT_YUV444,
                            AVIF_PLANES_YUV, AVIF_RANGE_FULL);

  testutil::AvifRwData encoded_avif_;
};

TEST_F(ProgressiveTest, QualityChange) {
  encoder_->extraLayerCount = 1;
  encoder_->quality = 21;

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  encoder_->quality = 100;
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_), AVIF_RESULT_OK);

  TestDecode(kImageSize, kImageSize);
}

// NOTE: This test requires libaom v3.12.0 or later, as this was the first
// version where tune IQ was available
TEST_F(ProgressiveTest, TuneIq) {
  encoder_->extraLayerCount = 1;
  // Tune IQ requires all-intra mode, which libavif determines when the first
  // layer is encoded at a very low quality (e.g. quality 10)
  encoder_->quality = 10;
  encoder_->codecChoice = AVIF_CODEC_CHOICE_AOM;

  ASSERT_EQ(avifEncoderSetCodecSpecificOption(encoder_.get(), "tune", "iq"),
            AVIF_RESULT_OK);
  avifResult result = avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                          AVIF_ADD_IMAGE_FLAG_NONE);

  if (result == AVIF_RESULT_INVALID_CODEC_SPECIFIC_OPTION) {
    // The aom version that libavif was built with likely does not support
    // AOM_TUNE_IQ.
    return;
  }

  ASSERT_EQ(result, AVIF_RESULT_OK);
  encoder_->quality = 50;
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_), AVIF_RESULT_OK);

  TestDecode(kImageSize, kImageSize);
}

// NOTE: This test requires libaom v3.6.0 or later, otherwise the following
// assertion in libaom fails:
//   av1/encoder/mcomp.c:1717: av1_full_pixel_search: Assertion
//   `ms_params->ms_buffers.ref->stride == ms_params->search_sites->stride'
//   failed.
// See https://aomedia.googlesource.com/aom/+/945edd671.
TEST_F(ProgressiveTest, ResolutionChange) {
  if (avifLibYUVVersion() == 0) {
    GTEST_SKIP() << "libyuv not available, skip test.";
  }

  encoder_->extraLayerCount = 1;
  encoder_->quality = 100;
  encoder_->scalingMode = {{1, 2}, {1, 2}};

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  encoder_->scalingMode = {{1, 1}, {1, 1}};
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_), AVIF_RESULT_OK);

  TestDecode(kImageSize, kImageSize);
}

TEST_F(ProgressiveTest, ResolutionChangeWithAlpha) {
  if (avifLibYUVVersion() == 0) {
    GTEST_SKIP() << "libyuv not available, skip test.";
  }

  ImagePtr image =
      testutil::CreateImage(kImageSize, kImageSize, 8, AVIF_PIXEL_FORMAT_YUV444,
                            AVIF_PLANES_ALL, AVIF_RANGE_FULL);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  encoder_->extraLayerCount = 2;
  encoder_->quality = 100;
  encoder_->scalingMode = {{1, 2}, {1, 2}};

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  // Encode the scaled image twice to verify frame buffer reallocation
  // behavior during decode
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  encoder_->scalingMode = {{1, 1}, {1, 1}};
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_), AVIF_RESULT_OK);

  TestDecode(kImageSize, kImageSize, /*expect_alpha=*/true);
}

TEST_F(ProgressiveTest, ResolutionChangeExternal) {
  encoder_->extraLayerCount = 1;
  encoder_->width = kImageSize;
  encoder_->height = kImageSize;

  ImagePtr smallImage = testutil::CreateImage(kImageSize / 2, kImageSize / 2, 8,
                                              AVIF_PIXEL_FORMAT_YUV444,
                                              AVIF_PLANES_YUV, AVIF_RANGE_FULL);
  ASSERT_NE(smallImage, nullptr);
  testutil::FillImageGradient(smallImage.get(), /*offset=*/17);

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), smallImage.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_), AVIF_RESULT_OK);

  TestDecode(256, 256);
}

TEST_F(ProgressiveTest, ResolutionChangeExternalWithAlpha) {
  ImagePtr image =
      testutil::CreateImage(kImageSize, kImageSize, 8, AVIF_PIXEL_FORMAT_YUV444,
                            AVIF_PLANES_ALL, AVIF_RANGE_FULL);
  ASSERT_NE(image, nullptr);
  testutil::FillImageGradient(image.get());

  encoder_->extraLayerCount = 2;
  encoder_->width = kImageSize;
  encoder_->height = kImageSize;

  ImagePtr smallImage = testutil::CreateImage(kImageSize / 2, kImageSize / 2, 8,
                                              AVIF_PIXEL_FORMAT_YUV444,
                                              AVIF_PLANES_ALL, AVIF_RANGE_FULL);
  ASSERT_NE(smallImage, nullptr);
  testutil::FillImageGradient(smallImage.get(), /*offset=*/17);

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), smallImage.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), smallImage.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_), AVIF_RESULT_OK);

  TestDecode(kImageSize, kImageSize, /*expect_alpha=*/true);
}

TEST_F(ProgressiveTest, ResolutionChangeExternalBadSize) {
  encoder_->extraLayerCount = 1;
  encoder_->width = kImageSize * 2;
  encoder_->height = kImageSize * 2;

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  // Last layer does not match the pre-declared size
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_INCOMPATIBLE_IMAGE);
}

// Reject mixed usage of internal and external resolution change.
TEST_F(ProgressiveTest, ResolutionChangeMixedRejected) {
  encoder_->extraLayerCount = 1;
  encoder_->width = kImageSize;
  encoder_->height = kImageSize;
  encoder_->scalingMode = {{1, 2}, {1, 2}};

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_INVALID_ARGUMENT);
}

TEST_F(ProgressiveTest, ResolutionChangeMixedDuringEncodingRejected) {
  encoder_->extraLayerCount = 2;
  encoder_->width = kImageSize;
  encoder_->height = kImageSize;

  ImagePtr smallImage = testutil::CreateImage(kImageSize / 2, kImageSize / 2, 8,
                                              AVIF_PIXEL_FORMAT_YUV444,
                                              AVIF_PLANES_YUV, AVIF_RANGE_FULL);
  ASSERT_NE(smallImage, nullptr);
  testutil::FillImageGradient(smallImage.get(), /*offset=*/17);

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), smallImage.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  encoder_->scalingMode = {{1, 2}, {1, 2}};
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_INVALID_ARGUMENT);
}

TEST_F(ProgressiveTest, LayeredGrid) {
  encoder_->extraLayerCount = 1;
  encoder_->quality = 21;

  avifImage* image_grid[2] = {image_.get(), image_.get()};
  ASSERT_EQ(avifEncoderAddImageGrid(encoder_.get(), 2, 1, image_grid,
                                    AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  encoder_->quality = 100;
  ASSERT_EQ(avifEncoderAddImageGrid(encoder_.get(), 2, 1, image_grid,
                                    AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_), AVIF_RESULT_OK);

  TestDecode(2 * kImageSize, kImageSize);
}

TEST_F(ProgressiveTest, SameLayers) {
  encoder_->extraLayerCount = 3;
  for (uint32_t layer = 0; layer < encoder_->extraLayerCount + 1; ++layer) {
    ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                  AVIF_ADD_IMAGE_FLAG_NONE),
              AVIF_RESULT_OK);
  }
  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_), AVIF_RESULT_OK);

  TestDecode(kImageSize, kImageSize);
}

TEST_F(ProgressiveTest, TooManyLayers) {
  encoder_->extraLayerCount = 1;

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_INVALID_ARGUMENT);
}

TEST_F(ProgressiveTest, TooFewLayers) {
  encoder_->extraLayerCount = 1;

  ASSERT_EQ(avifEncoderAddImage(encoder_.get(), image_.get(), 1,
                                AVIF_ADD_IMAGE_FLAG_NONE),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifEncoderFinish(encoder_.get(), &encoded_avif_),
            AVIF_RESULT_INVALID_ARGUMENT);
}

// Test progressive decoding with files that use 'idat' (inside the 'meta') box
// instead of 'mdat' to store the image data. Note that for now (as of v1.1.1)
// the decoder waits to have the full meta box available before parsing it, so
// incremental decoding is not really possible and progressive decoding makes
// little sense. But this checks that the files are still processed correctly.
TEST(DecodeProgressiveTest, DecodeIdat) {
  const ImagePtr original = testutil::ReadImage(data_path, "draw_points.png");

  for (const std::string file_name :
       {"draw_points_idat_progressive.avif",
        "draw_points_idat_progressive_metasize0.avif"}) {
    SCOPED_TRACE(file_name);
    const int expected_layer_count = 2;

    DecoderPtr decoder(avifDecoderCreate());
    decoder->allowProgressive = true;
    ASSERT_EQ(avifDecoderSetIOFile(
                  decoder.get(), (std::string(data_path) + file_name).c_str()),
              AVIF_RESULT_OK);
    ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
    ASSERT_EQ(decoder->progressiveState, AVIF_PROGRESSIVE_STATE_ACTIVE);
    ASSERT_EQ(static_cast<uint32_t>(decoder->imageCount), expected_layer_count);

    for (uint32_t layer = 0; layer < expected_layer_count; ++layer) {
      ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
      ASSERT_EQ(decoder->image->width, original->width);
      ASSERT_EQ(decoder->image->height, original->height);
    }
    ASSERT_EQ(avifDecoderNextImage(decoder.get()),
              AVIF_RESULT_NO_IMAGES_REMAINING);
  }
}

// Regression test: avifDecoderReset() used to read the first color tile
// whenever the primary item was progressive, without checking that any
// color tiles exist. Parsing a progressive file sets the item's
// progressive flag; if imageContentToDecode is then changed to exclude
// color, Reset() clears all tiles and generates none, so the progressive
// check ran on an empty tile list and dereferenced a null tile input.
// white_1x1_a1lx_progressive.avif is white_1x1.avif with an 'a1lx'
// property (and no 'lsel' property) on the primary item, which makes the
// item progressive.
TEST(DecodeProgressiveTest, ResetAfterExcludingColor) {
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode = AVIF_IMAGE_CONTENT_COLOR_AND_ALPHA;
  ASSERT_EQ(
      avifDecoderSetIOFile(
          decoder.get(),
          (std::string(data_path) + "white_1x1_a1lx_progressive.avif").c_str()),
      AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
  ASSERT_EQ(decoder->progressiveState, AVIF_PROGRESSIVE_STATE_AVAILABLE);

  decoder->imageContentToDecode = AVIF_IMAGE_CONTENT_GAIN_MAP;
  EXPECT_EQ(avifDecoderReset(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(decoder->progressiveState, AVIF_PROGRESSIVE_STATE_UNAVAILABLE);
}

// Regression test: after decoding all layers of a progressive image,
// item->partialMergedExtents becomes AVIF_FALSE. Seeking back to layer 0 via
// avifDecoderNthImage(0) or calling avifDecoderReset() must still honor
// partialByteCount in avifDecoderItemRead() instead of returning all layers
// concatenated into layer 0's sample.
TEST(DecodeProgressiveTest, SeekBackAndResetAfterFullDecode) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }

  for (const std::string file_name :
       {"draw_points_idat_progressive.avif",
        "draw_points_idat_progressive_metasize0.avif"}) {
    SCOPED_TRACE(file_name);

    DecoderPtr decoder(avifDecoderCreate());
    ASSERT_NE(decoder, nullptr);
    decoder->allowProgressive = AVIF_TRUE;
    ASSERT_EQ(avifDecoderSetIOFile(
                  decoder.get(), (std::string(data_path) + file_name).c_str()),
              AVIF_RESULT_OK);
    ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
    ASSERT_EQ(decoder->progressiveState, AVIF_PROGRESSIVE_STATE_ACTIVE);
    ASSERT_EQ(decoder->imageCount, 2);

    // First pass: capture layer 0 and layer 1.
    ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
    ImagePtr layer0(avifImageCreateEmpty());
    ASSERT_NE(layer0, nullptr);
    ASSERT_EQ(avifImageCopy(layer0.get(), decoder->image, AVIF_PLANES_ALL),
              AVIF_RESULT_OK);

    ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
    ImagePtr layer1(avifImageCreateEmpty());
    ASSERT_NE(layer1, nullptr);
    ASSERT_EQ(avifImageCopy(layer1.get(), decoder->image, AVIF_PLANES_ALL),
              AVIF_RESULT_OK);

    // Seek back to layer 0 via avifDecoderNthImage(0), then decode layer 1.
    EXPECT_EQ(avifDecoderNthImage(decoder.get(), 0), AVIF_RESULT_OK);
    EXPECT_TRUE(testutil::AreImagesEqual(*decoder->image, *layer0));
    EXPECT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
    EXPECT_TRUE(testutil::AreImagesEqual(*decoder->image, *layer1));

    // Reset and decode both layers again.
    ASSERT_EQ(avifDecoderReset(decoder.get()), AVIF_RESULT_OK);
    EXPECT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
    EXPECT_TRUE(testutil::AreImagesEqual(*decoder->image, *layer0));
    EXPECT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
    EXPECT_TRUE(testutil::AreImagesEqual(*decoder->image, *layer1));
  }
}

// Verify that resetting a fully decoded image without a 'colr' box (which
// performs a 64-byte partial CICP harvest in avifDecoderReset()) still marks
// sample->partialData so the subsequent avifDecoderNextImage() reads the full
// sample instead of only the harvested 64 bytes.
TEST(DecodeProgressiveTest, ResetAfterFullDecodeWithCicpHarvest) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->strictFlags = AVIF_STRICT_DISABLED;
  ASSERT_EQ(avifDecoderSetIOFile(
                decoder.get(),
                (std::string(data_path) + "alpha_noispe.avif").c_str()),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
  ImagePtr first(avifImageCreateEmpty());
  ASSERT_NE(first, nullptr);
  ASSERT_EQ(avifImageCopy(first.get(), decoder->image, AVIF_PLANES_ALL),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifDecoderReset(decoder.get()), AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
  EXPECT_TRUE(testutil::AreImagesEqual(*decoder->image, *first));
}

}  // namespace
}  // namespace avif

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc != 2) {
    std::cerr << "There must be exactly one argument containing the path to "
                 "the test data folder"
              << std::endl;
    return 1;
  }
  avif::data_path = argv[1];
  return RUN_ALL_TESTS();
}
