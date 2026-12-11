// Copyright 2024 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "avif/avif.h"
#include "avif/avif_cxx.h"
#include "avif/internal.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

//------------------------------------------------------------------------------

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

class SampleTransformTest
    : public testing::TestWithParam<
          std::tuple<avifSampleTransformRecipe, avifPixelFormat, avifRange,
                     /*create_alpha=*/bool, /*use_grid=*/bool, /*quality=*/int,
                     /*add_xmp=*/bool>> {};

//------------------------------------------------------------------------------

TEST_P(SampleTransformTest, Avif16bit) {
  const avifSampleTransformRecipe recipe = std::get<0>(GetParam());
  const avifPixelFormat yuv_format = std::get<1>(GetParam());
  const avifRange yuv_range = std::get<2>(GetParam());
  const bool create_alpha = std::get<3>(GetParam());
  const bool use_grid = std::get<4>(GetParam());
  const int quality = std::get<5>(GetParam());
  const bool add_xmp = std::get<6>(GetParam());

  const ImagePtr image = testutil::ReadImage(
      data_path, "weld_16bit.png", yuv_format, /*requested_depth=*/16);
  ASSERT_NE(image, nullptr);
  // Speed test up.
  image->width = 128;
  image->height = 128;
  image->yuvRange = yuv_range;  // Some pixel values are out-of-range.
  if (create_alpha && !image->alphaPlane) {
    // Simulate alpha plane with a view on luma.
    image->alphaPlane = image->yuvPlanes[AVIF_CHAN_Y];
    image->alphaRowBytes = image->yuvRowBytes[AVIF_CHAN_Y];
    image->imageOwnsAlphaPlane = false;
  }
  if (add_xmp) {
    const uint8_t xmp[] = {1, 2, 3, 4};
    ASSERT_EQ(avifImageSetMetadataXMP(image.get(), xmp, sizeof(xmp)),
              AVIF_RESULT_OK);
  }

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->speed = AVIF_SPEED_FASTEST;
  encoder->quality = quality;
  encoder->qualityAlpha = quality;
  encoder->sampleTransformRecipe = recipe;
  testutil::AvifRwData encoded;
  const uint64_t kDurationInTimescales = 1;
  const avifAddImageFlags kAddImageFlags = AVIF_ADD_IMAGE_FLAG_SINGLE;
  if (use_grid) {
    const uint32_t kGridCols = 2, kGridRows = 1;
    const ImagePtr cell0{avifImageCreateEmpty()};
    const ImagePtr cell1{avifImageCreateEmpty()};
    ASSERT_NE(cell0, nullptr);
    ASSERT_NE(cell1, nullptr);
    const avifCropRect rect0{0, 0, image->width / kGridCols, image->height};
    const avifCropRect rect1{rect0.width, 0, image->width - rect0.width,
                             image->height};
    ASSERT_EQ(avifImageSetViewRect(cell0.get(), image.get(), &rect0),
              AVIF_RESULT_OK);
    ASSERT_EQ(avifImageSetViewRect(cell1.get(), image.get(), &rect1),
              AVIF_RESULT_OK);
    ASSERT_EQ(
        avifImageSetMetadataXMP(cell0.get(), image->xmp.data, image->xmp.size),
        AVIF_RESULT_OK);
    const avifImage* cells[] = {cell0.get(), cell1.get()};
    ASSERT_EQ(avifEncoderAddImageGrid(encoder.get(), kGridCols, kGridRows,
                                      cells, kAddImageFlags),
              AVIF_RESULT_OK);
  } else {
    ASSERT_EQ(avifEncoderAddImage(encoder.get(), image.get(),
                                  kDurationInTimescales, kAddImageFlags),
              AVIF_RESULT_OK);
  }
  ASSERT_EQ(avifEncoderFinish(encoder.get(), &encoded), AVIF_RESULT_OK);

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode =
      AVIF_IMAGE_CONTENT_COLOR_AND_ALPHA | AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            AVIF_RESULT_OK);

  ASSERT_EQ(image->depth, decoded->depth);
  ASSERT_EQ(image->width, decoded->width);
  ASSERT_EQ(image->height, decoded->height);
  if (create_alpha) {
    ASSERT_NE(decoded->alphaPlane, nullptr);
    ASSERT_GT(decoded->alphaRowBytes, 0);
  } else {
    ASSERT_EQ(decoded->alphaPlane, nullptr);
    ASSERT_EQ(decoded->alphaRowBytes, 0);
  }

  if (quality == AVIF_QUALITY_LOSSLESS) {
    EXPECT_TRUE(testutil::AreImagesEqual(*image, *decoded));
  } else {
    EXPECT_GE(testutil::GetPsnr(*image, *decoded), 15.0);
  }

  // Replace all 'sato' box types by "zzzz" garbage. This simulates an old
  // decoder that does not recognize the Sample Transform feature.
  for (size_t i = 0; i + 4 <= encoded.size; ++i) {
    if (!std::memcmp(&encoded.data[i], "sato", 4)) {
      std::memcpy(&encoded.data[i], "zzzz", 4);
    }
  }
  ImagePtr decoded_no_sato(avifImageCreateEmpty());
  ASSERT_NE(decoded_no_sato, nullptr);
  DecoderPtr decoder_no_sato(avifDecoderCreate());
  ASSERT_NE(decoder_no_sato, nullptr);
  decoder_no_sato->imageContentToDecode = decoder->imageContentToDecode;
  ASSERT_EQ(avifDecoderReadMemory(decoder_no_sato.get(), decoded_no_sato.get(),
                                  encoded.data, encoded.size),
            AVIF_RESULT_OK);

  uint32_t base_depth;
  switch (recipe) {
    case AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B:
      base_depth = 8;
      break;
    case AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_4B:
      base_depth = 12;
      break;
    case AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B:
      base_depth = 12;
      break;
    default:
      FAIL() << "Invalid sample transform recipe";
  }
  ASSERT_EQ(base_depth, decoded_no_sato->depth);
  ASSERT_EQ(image->width, decoded_no_sato->width);
  ASSERT_EQ(image->height, decoded_no_sato->height);
  if (create_alpha) {
    ASSERT_NE(decoded_no_sato->alphaPlane, nullptr);
    ASSERT_GT(decoded_no_sato->alphaRowBytes, 0);
  } else {
    ASSERT_EQ(decoded_no_sato->alphaPlane, nullptr);
    ASSERT_EQ(decoded_no_sato->alphaRowBytes, 0);
  }

  // Only the most significant bits of each sample can be retrieved.
  ImagePtr image_no_sato = testutil::CreateImage(
      static_cast<int>(image->width), static_cast<int>(image->height),
      static_cast<int>(decoded_no_sato->depth), image->yuvFormat,
      image->alphaPlane ? AVIF_PLANES_ALL : AVIF_PLANES_YUV, AVIF_RANGE_FULL);
  ASSERT_NE(image_no_sato, nullptr);

  if (recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B ||
      recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_4B) {
    // These recipes always encode the primary item losslessly. Check that.
    const uint32_t shift =
        recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B ? 8 : 4;
    const avifImage* inputImage = image.get();
    // Postfix notation.
    const avifSampleTransformToken tokens[] = {
        {AVIF_SAMPLE_TRANSFORM_INPUT_IMAGE_ITEM_INDEX, 0,
         /*inputImageItemIndex=*/1},
        {AVIF_SAMPLE_TRANSFORM_CONSTANT, 1 << shift, 0},
        {AVIF_SAMPLE_TRANSFORM_QUOTIENT, 0, 0}};
    ASSERT_EQ(avifImageApplyOperations(
                  image_no_sato.get(), AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_32,
                  /*numTokens=*/3, tokens, /*numInputImageItems=*/1,
                  &inputImage, AVIF_PLANES_ALL),
              AVIF_RESULT_OK);
    image_no_sato->yuvRange = image->yuvRange;
    ASSERT_EQ(avifImageSetMetadataXMP(image_no_sato.get(), image->xmp.data,
                                      image->xmp.size),
              AVIF_RESULT_OK);
    EXPECT_TRUE(testutil::AreImagesEqual(*image_no_sato, *decoded_no_sato));
  }
}

TEST_P(SampleTransformTest, Avif16bitIgnoreAlpha) {
  const avifSampleTransformRecipe recipe = std::get<0>(GetParam());
  const avifPixelFormat yuv_format = std::get<1>(GetParam());
  const avifRange yuv_range = std::get<2>(GetParam());
  const bool create_alpha = std::get<3>(GetParam());
  const bool use_grid = std::get<4>(GetParam());
  const int quality = std::get<5>(GetParam());
  const bool add_xmp = std::get<6>(GetParam());

  const ImagePtr image = testutil::ReadImage(
      data_path, "weld_16bit.png", yuv_format, /*requested_depth=*/16);
  ASSERT_NE(image, nullptr);
  image->yuvRange = yuv_range;  // Some pixel values are out-of-range.
  if (create_alpha && !image->alphaPlane) {
    // Simulate alpha plane with a view on luma.
    image->alphaPlane = image->yuvPlanes[AVIF_CHAN_Y];
    image->alphaRowBytes = image->yuvRowBytes[AVIF_CHAN_Y];
    image->imageOwnsAlphaPlane = false;
  }
  if (add_xmp) {
    const uint8_t xmp[] = {1, 2, 3, 4};
    ASSERT_EQ(avifImageSetMetadataXMP(image.get(), xmp, sizeof(xmp)),
              AVIF_RESULT_OK);
  }

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->speed = AVIF_SPEED_FASTEST;
  encoder->quality = quality;
  encoder->qualityAlpha = quality;
  encoder->sampleTransformRecipe = recipe;
  testutil::AvifRwData encoded;
  const uint64_t kDurationInTimescales = 1;
  const avifAddImageFlags kAddImageFlags = AVIF_ADD_IMAGE_FLAG_SINGLE;
  if (use_grid) {
    const uint32_t kGridCols = 2, kGridRows = 1;
    const ImagePtr cell0{avifImageCreateEmpty()};
    const ImagePtr cell1{avifImageCreateEmpty()};
    ASSERT_NE(cell0, nullptr);
    ASSERT_NE(cell1, nullptr);
    const avifCropRect rect0{0, 0, image->width / kGridCols, image->height};
    const avifCropRect rect1{rect0.width, 0, image->width - rect0.width,
                             image->height};
    ASSERT_EQ(avifImageSetViewRect(cell0.get(), image.get(), &rect0),
              AVIF_RESULT_OK);
    ASSERT_EQ(avifImageSetViewRect(cell1.get(), image.get(), &rect1),
              AVIF_RESULT_OK);
    ASSERT_EQ(
        avifImageSetMetadataXMP(cell0.get(), image->xmp.data, image->xmp.size),
        AVIF_RESULT_OK);
    const avifImage* cells[] = {cell0.get(), cell1.get()};
    ASSERT_EQ(avifEncoderAddImageGrid(encoder.get(), kGridCols, kGridRows,
                                      cells, kAddImageFlags),
              AVIF_RESULT_OK);
  } else {
    ASSERT_EQ(avifEncoderAddImage(encoder.get(), image.get(),
                                  kDurationInTimescales, kAddImageFlags),
              AVIF_RESULT_OK);
  }
  ASSERT_EQ(avifEncoderFinish(encoder.get(), &encoded), AVIF_RESULT_OK);

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode =
      AVIF_IMAGE_CONTENT_COLOR | AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            AVIF_RESULT_OK);

  ASSERT_EQ(image->depth, decoded->depth);
  ASSERT_EQ(image->width, decoded->width);
  ASSERT_EQ(image->height, decoded->height);
  ASSERT_EQ(decoded->alphaPlane, nullptr);
  ASSERT_EQ(decoded->alphaRowBytes, 0);

  const bool ignore_alpha = create_alpha;
  if (quality == AVIF_QUALITY_LOSSLESS) {
    EXPECT_TRUE(testutil::AreImagesEqual(*image, *decoded, ignore_alpha));
  } else {
    EXPECT_GE(testutil::GetPsnr(*image, *decoded), 15.0);
  }

  // Replace all 'sato' box types by "zzzz" garbage. This simulates an old
  // decoder that does not recognize the Sample Transform feature.
  for (size_t i = 0; i + 4 <= encoded.size; ++i) {
    if (!std::memcmp(&encoded.data[i], "sato", 4)) {
      std::memcpy(&encoded.data[i], "zzzz", 4);
    }
  }
  ImagePtr decoded_no_sato(avifImageCreateEmpty());
  ASSERT_NE(decoded_no_sato, nullptr);
  DecoderPtr decoder_no_sato(avifDecoderCreate());
  ASSERT_NE(decoder_no_sato, nullptr);
  decoder_no_sato->imageContentToDecode = decoder->imageContentToDecode;
  ASSERT_EQ(avifDecoderReadMemory(decoder_no_sato.get(), decoded_no_sato.get(),
                                  encoded.data, encoded.size),
            AVIF_RESULT_OK);

  uint32_t base_depth;
  switch (recipe) {
    case AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B:
      base_depth = 8;
      break;
    case AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_4B:
      base_depth = 12;
      break;
    case AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B:
      base_depth = 12;
      break;
    default:
      FAIL() << "Invalid sample transform recipe";
  }
  ASSERT_EQ(base_depth, decoded_no_sato->depth);
  ASSERT_EQ(image->width, decoded_no_sato->width);
  ASSERT_EQ(image->height, decoded_no_sato->height);
  ASSERT_EQ(decoded_no_sato->alphaPlane, nullptr);
  ASSERT_EQ(decoded_no_sato->alphaRowBytes, 0);

  // Only the most significant bits of each sample can be retrieved.
  ImagePtr image_no_sato = testutil::CreateImage(
      static_cast<int>(image->width), static_cast<int>(image->height),
      static_cast<int>(decoded_no_sato->depth), image->yuvFormat,
      image->alphaPlane ? AVIF_PLANES_ALL : AVIF_PLANES_YUV, AVIF_RANGE_FULL);
  ASSERT_NE(image_no_sato, nullptr);

  if (recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B ||
      recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_4B) {
    // These recipes always encode the primary item losslessly. Check that.
    const uint32_t shift =
        recipe == AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B ? 8 : 4;
    const avifImage* inputImage = image.get();
    // Postfix notation.
    const avifSampleTransformToken tokens[] = {
        {AVIF_SAMPLE_TRANSFORM_INPUT_IMAGE_ITEM_INDEX, 0,
         /*inputImageItemIndex=*/1},
        {AVIF_SAMPLE_TRANSFORM_CONSTANT, 1 << shift, 0},
        {AVIF_SAMPLE_TRANSFORM_QUOTIENT, 0, 0}};
    ASSERT_EQ(avifImageApplyOperations(
                  image_no_sato.get(), AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_32,
                  /*numTokens=*/3, tokens, /*numInputImageItems=*/1,
                  &inputImage, AVIF_PLANES_ALL),
              AVIF_RESULT_OK);
    image_no_sato->yuvRange = image->yuvRange;
    ASSERT_EQ(avifImageSetMetadataXMP(image_no_sato.get(), image->xmp.data,
                                      image->xmp.size),
              AVIF_RESULT_OK);
    EXPECT_TRUE(testutil::AreImagesEqual(*image_no_sato, *decoded_no_sato,
                                         ignore_alpha));
  }
}

//------------------------------------------------------------------------------

INSTANTIATE_TEST_SUITE_P(
    Formats, SampleTransformTest,
    testing::Combine(
        testing::Values(AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B),
        testing::Values(AVIF_PIXEL_FORMAT_YUV444, AVIF_PIXEL_FORMAT_YUV420,
                        AVIF_PIXEL_FORMAT_YUV400),
        testing::Values(AVIF_RANGE_FULL),
        /*create_alpha=*/testing::Values(false),
        /*use_grid=*/testing::Values(false),
        testing::Values(AVIF_QUALITY_DEFAULT),
        /*add_xmp=*/testing::Values(false)));

INSTANTIATE_TEST_SUITE_P(
    LimitedRange, SampleTransformTest,
    testing::Combine(
        testing::Values(AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B),
        testing::Values(AVIF_PIXEL_FORMAT_YUV444),
        testing::Values(AVIF_RANGE_LIMITED),
        /*create_alpha=*/testing::Values(false),
        /*use_grid=*/testing::Values(false),
        testing::Values(AVIF_QUALITY_LOSSLESS),
        /*add_xmp=*/testing::Values(false)));

INSTANTIATE_TEST_SUITE_P(
    BitDepthExtensions, SampleTransformTest,
    testing::Combine(
        testing::Values(AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B,
                        AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_4B),
        testing::Values(AVIF_PIXEL_FORMAT_YUV444),
        testing::Values(AVIF_RANGE_FULL),
        /*create_alpha=*/testing::Values(false),
        /*use_grid=*/testing::Values(false),
        testing::Values(AVIF_QUALITY_LOSSLESS),
        /*add_xmp=*/testing::Values(false)));

INSTANTIATE_TEST_SUITE_P(
    ResidualBitDepthExtension, SampleTransformTest,
    testing::Combine(
        testing::Values(
            AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B),
        testing::Values(AVIF_PIXEL_FORMAT_YUV444),
        testing::Values(AVIF_RANGE_FULL),
        /*create_alpha=*/testing::Values(false),
        /*use_grid=*/testing::Values(false),
        testing::Values(AVIF_QUALITY_DEFAULT),
        /*add_xmp=*/testing::Values(false)));

INSTANTIATE_TEST_SUITE_P(
    Alpha, SampleTransformTest,
    testing::Combine(
        testing::Values(AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B),
        testing::Values(AVIF_PIXEL_FORMAT_YUV444),
        testing::Values(AVIF_RANGE_FULL),
        /*create_alpha=*/testing::Values(true),
        /*use_grid=*/testing::Values(false),
        testing::Values(AVIF_QUALITY_LOSSLESS),
        /*add_xmp=*/testing::Values(false)));

INSTANTIATE_TEST_SUITE_P(
    WithXmp, SampleTransformTest,
    testing::Combine(
        testing::Values(
            AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B),
        testing::Values(AVIF_PIXEL_FORMAT_YUV444),
        testing::Values(AVIF_RANGE_FULL),
        /*create_alpha=*/testing::Values(false),
        /*use_grid=*/testing::Values(false),
        testing::Values(AVIF_QUALITY_LOSSLESS),
        /*add_xmp=*/testing::Values(true)));

INSTANTIATE_TEST_SUITE_P(
    WithGrid, SampleTransformTest,
    testing::Combine(
        testing::Values(AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B),
        testing::Values(AVIF_PIXEL_FORMAT_YUV444),
        testing::Values(AVIF_RANGE_FULL),
        /*create_alpha=*/testing::Values(false),
        /*use_grid=*/testing::Values(false),
        testing::Values(AVIF_QUALITY_DEFAULT),
        /*add_xmp=*/testing::Values(true)));

INSTANTIATE_TEST_SUITE_P(
    WithGridAndEverything, SampleTransformTest,
    testing::Combine(
        testing::Values(
            AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B),
        testing::Values(AVIF_PIXEL_FORMAT_YUV420),
        testing::Values(AVIF_RANGE_LIMITED),
        /*create_alpha=*/testing::Values(true),
        /*use_grid=*/testing::Values(true),
        testing::Values(AVIF_QUALITY_LOSSLESS),
        /*add_xmp=*/testing::Values(true)));

//------------------------------------------------------------------------------

void CreateGainMap(avifImage* image) {
  avifGainMap* gainmap = avifGainMapCreate();
  ASSERT_NE(gainmap, nullptr);
  gainmap->image = avifImageCreateEmpty();
  ASSERT_NE(gainmap->image, nullptr);
  const avifCropRect rect{0, 0, image->width, image->height};
  ASSERT_EQ(avifImageSetViewRect(gainmap->image, image, &rect), AVIF_RESULT_OK);
  gainmap->image->depth = 8;  // 'sato' gain maps are not supported.
  image->gainMap = gainmap;
}

class GainmapSampleTransformTest
    : public testing::TestWithParam<
          std::tuple<avifSampleTransformRecipe, /*create_alpha=*/bool,
                     /*create_gainmap=*/bool, /*use_grid=*/bool,
                     avifImageContentTypeFlags>> {};

TEST_P(GainmapSampleTransformTest, ImageContentToDecode) {
  const avifSampleTransformRecipe recipe = std::get<0>(GetParam());
  const bool create_alpha = std::get<1>(GetParam());
  const bool create_gainmap = std::get<2>(GetParam());
  const bool use_grid = std::get<3>(GetParam());
  const avifImageContentTypeFlags content_to_decode = std::get<4>(GetParam());

  const ImagePtr image =
      testutil::ReadImage(data_path, "weld_16bit.png", AVIF_PIXEL_FORMAT_YUV444,
                          /*requested_depth=*/16);
  // Speed test up.
  image->width = 128;
  image->height = 128;
  ASSERT_NE(image, nullptr);
  if (create_alpha && !image->alphaPlane) {
    // Simulate alpha plane with a view on luma.
    image->alphaPlane = image->yuvPlanes[AVIF_CHAN_Y];
    image->alphaRowBytes = image->yuvRowBytes[AVIF_CHAN_Y];
    image->imageOwnsAlphaPlane = false;
  }
  if (create_gainmap && !image->gainMap) {
    // Simulate a gainmap with a view on the base image.
    CreateGainMap(image.get());
  }

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->speed = AVIF_SPEED_FASTEST;
  encoder->sampleTransformRecipe = recipe;
  testutil::AvifRwData encoded;
  const uint64_t kDurationInTimescales = 1;
  const avifAddImageFlags kAddImageFlags = AVIF_ADD_IMAGE_FLAG_SINGLE;
  if (use_grid) {
    const uint32_t kGridCols = 2, kGridRows = 1;
    const ImagePtr cell0{avifImageCreateEmpty()};
    const ImagePtr cell1{avifImageCreateEmpty()};
    ASSERT_NE(cell0, nullptr);
    ASSERT_NE(cell1, nullptr);
    const avifCropRect rect0{0, 0, image->width / kGridCols, image->height};
    const avifCropRect rect1{rect0.width, 0, image->width - rect0.width,
                             image->height};
    ASSERT_EQ(avifImageSetViewRect(cell0.get(), image.get(), &rect0),
              AVIF_RESULT_OK);
    ASSERT_EQ(avifImageSetViewRect(cell1.get(), image.get(), &rect1),
              AVIF_RESULT_OK);
    ASSERT_EQ(
        avifImageSetMetadataXMP(cell0.get(), image->xmp.data, image->xmp.size),
        AVIF_RESULT_OK);
    if (create_gainmap) {
      CreateGainMap(cell0.get());
      CreateGainMap(cell1.get());
    }
    const avifImage* cells[] = {cell0.get(), cell1.get()};
    ASSERT_EQ(avifEncoderAddImageGrid(encoder.get(), kGridCols, kGridRows,
                                      cells, kAddImageFlags),
              AVIF_RESULT_OK);
  } else {
    ASSERT_EQ(avifEncoderAddImage(encoder.get(), image.get(),
                                  kDurationInTimescales, kAddImageFlags),
              AVIF_RESULT_OK);
  }
  ASSERT_EQ(avifEncoderFinish(encoder.get(), &encoded), AVIF_RESULT_OK);

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode =
      content_to_decode | AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            (content_to_decode & AVIF_IMAGE_CONTENT_COLOR_AND_ALPHA) ||
                    (create_gainmap &&
                     (content_to_decode & AVIF_IMAGE_CONTENT_GAIN_MAP))
                ? AVIF_RESULT_OK
                : AVIF_RESULT_NO_CONTENT);

  if (content_to_decode & AVIF_IMAGE_CONTENT_COLOR_AND_ALPHA) {
    ASSERT_EQ(image->depth, decoded->depth);
    ASSERT_EQ(image->width, decoded->width);
    ASSERT_EQ(image->height, decoded->height);
    EXPECT_EQ(decoder->alphaPresent, create_alpha);
    const bool ignore_alpha =
        (content_to_decode & AVIF_IMAGE_CONTENT_ALPHA) == 0;
    if (create_alpha && !ignore_alpha) {
      EXPECT_NE(decoded->alphaPlane, nullptr);
      EXPECT_NE(decoded->alphaRowBytes, 0);
    } else {
      EXPECT_EQ(decoded->alphaPlane, nullptr);
      EXPECT_EQ(decoded->alphaRowBytes, 0);
    }
    EXPECT_GE(testutil::GetPsnr(*image, *decoded, ignore_alpha), 20.0);
  }
  if (create_gainmap && content_to_decode & AVIF_IMAGE_CONTENT_GAIN_MAP) {
    ASSERT_NE(image->gainMap, nullptr);
    ASSERT_NE(image->gainMap->image, nullptr);
    ASSERT_NE(decoded->gainMap, nullptr);
    ASSERT_NE(decoded->gainMap->image, nullptr);
    EXPECT_GE(
        testutil::GetPsnr(*image->gainMap->image, *decoded->gainMap->image),
        20.0);
  }
}

INSTANTIATE_TEST_SUITE_P(
    ImageContentNone, GainmapSampleTransformTest,
    testing::Combine(
        testing::Values(AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B),
        /*create_alpha=*/testing::Values(true),
        // Gain maps are not supported in the same file as 'sato' items.
        /*create_gainmap=*/testing::Values(false),
        /*use_grid=*/testing::Values(true),
        // AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS is always set in this test.
        testing::Values(AVIF_IMAGE_CONTENT_NONE,
                        AVIF_IMAGE_CONTENT_COLOR_AND_ALPHA,
                        AVIF_IMAGE_CONTENT_COLOR, AVIF_IMAGE_CONTENT_GAIN_MAP,
                        AVIF_IMAGE_CONTENT_COLOR | AVIF_IMAGE_CONTENT_GAIN_MAP,
                        AVIF_IMAGE_CONTENT_ALL)));

//------------------------------------------------------------------------------

TEST(Avif16bitTest, SampleTransformWithOtherBitDepths) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }

  const std::string file_path =
      std::string(data_path) + "weld_sato_12B_8B_q0.avif";
  std::vector<uint8_t> encoded_16bit(std::filesystem::file_size(file_path));
  std::ifstream(file_path, std::ios::binary)
      .read(reinterpret_cast<char*>(encoded_16bit.data()),
            encoded_16bit.size());

  ImagePtr reference(avifImageCreateEmpty());
  ASSERT_NE(reference, nullptr);
  DecoderPtr decoder_reference(avifDecoderCreate());
  ASSERT_NE(decoder_reference, nullptr);
  decoder_reference->imageContentToDecode |=
      AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ASSERT_EQ(avifDecoderReadMemory(decoder_reference.get(), reference.get(),
                                  encoded_16bit.data(), encoded_16bit.size()),
            AVIF_RESULT_OK);

  for (uint8_t num_bits = 0; num_bits <= 32; ++num_bits) {
    if (num_bits == reference->depth) {
      continue;
    }
    std::vector<uint8_t> encoded(encoded_16bit);
    // Replace 'pixi' 3-channel 16-bit by another bit depth.
    bool found_subsequence_to_replace = false;
    for (size_t i = 0; i + 4 <= encoded.size(); ++i) {
      if (!std::memcmp(&encoded[i],
                       "pixi"       // PixelInformationProperty 4CC
                       "\0\0\0\0"   // version and flags
                       "\3"         // num_channels
                       "\20\20\20"  // bits_per_channels (16 is 20 in octal)
                       ,
                       4 + 4 + 1 + 3)) {
        encoded[i + 9] = encoded[i + 10] = encoded[i + 11] = num_bits;
        found_subsequence_to_replace = true;
        break;
      }
    }
    ASSERT_TRUE(found_subsequence_to_replace);

    ImagePtr decoded(avifImageCreateEmpty());
    ASSERT_NE(decoded, nullptr);
    DecoderPtr decoder(avifDecoderCreate());
    ASSERT_NE(decoder, nullptr);
    decoder->imageContentToDecode |= AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
    const avifResult result = avifDecoderReadMemory(
        decoder.get(), decoded.get(), encoded.data(), encoded.size());
    const avifResult expected_result =
        num_bits == 0 ? AVIF_RESULT_BMFF_PARSE_FAILED
        : (num_bits == 8 || num_bits == 10 || num_bits == 12 || num_bits == 16)
            ? AVIF_RESULT_OK
            : AVIF_RESULT_NOT_IMPLEMENTED;
    ASSERT_EQ(result, expected_result) << "bits_per_channels " << num_bits;
    if (result == AVIF_RESULT_OK) {
      // The output image should be highly distorted because of the pixel value
      // clamping to (1<<num_bits)-1.
      EXPECT_LE(testutil::GetPsnr(*reference, *decoded), 10.0);
    }
  }
}

//------------------------------------------------------------------------------

class SampleTransformGridTest
    : public testing::TestWithParam<avifSampleTransformRecipe> {};

TEST_P(SampleTransformGridTest, SmallerLastCells) {
  const avifSampleTransformRecipe recipe = GetParam();

  const ImagePtr image =
      testutil::ReadImage(data_path, "weld_16bit.png", AVIF_PIXEL_FORMAT_YUV444,
                          /*requested_depth=*/16);
  ASSERT_NE(image, nullptr);
  // Speed test up.
  image->width = 100;
  image->height = 100;
  // Simulate alpha plane with a view on luma.
  image->alphaPlane = image->yuvPlanes[AVIF_CHAN_Y];
  image->alphaRowBytes = image->yuvRowBytes[AVIF_CHAN_Y];
  image->imageOwnsAlphaPlane = false;

  // The right-most column and the bottom-most row are smaller than the other
  // cells, so they are padded by the encoder.
  const uint32_t kGridCols = 2, kGridRows = 2;
  const uint32_t cell_width = 64, cell_height = 64;
  std::vector<ImagePtr> cells;
  std::vector<const avifImage*> cell_ptrs;
  for (uint32_t row = 0; row < kGridRows; ++row) {
    for (uint32_t col = 0; col < kGridCols; ++col) {
      const avifCropRect rect{
          col * cell_width, row * cell_height,
          col + 1 < kGridCols ? cell_width : image->width - col * cell_width,
          row + 1 < kGridRows ? cell_height
                              : image->height - row * cell_height};
      cells.emplace_back(avifImageCreateEmpty());
      ASSERT_NE(cells.back(), nullptr);
      ASSERT_EQ(avifImageSetViewRect(cells.back().get(), image.get(), &rect),
                AVIF_RESULT_OK);
      cell_ptrs.push_back(cells.back().get());
    }
  }

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->speed = AVIF_SPEED_FASTEST;
  encoder->quality = AVIF_QUALITY_LOSSLESS;
  encoder->qualityAlpha = AVIF_QUALITY_LOSSLESS;
  encoder->sampleTransformRecipe = recipe;
  testutil::AvifRwData encoded;
  ASSERT_EQ(
      avifEncoderAddImageGrid(encoder.get(), kGridCols, kGridRows,
                              cell_ptrs.data(), AVIF_ADD_IMAGE_FLAG_SINGLE),
      AVIF_RESULT_OK);
  ASSERT_EQ(avifEncoderFinish(encoder.get(), &encoded), AVIF_RESULT_OK);

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode |= AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ASSERT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            AVIF_RESULT_OK);
  EXPECT_TRUE(testutil::AreImagesEqual(*image, *decoded));
}

INSTANTIATE_TEST_SUITE_P(
    Recipes, SampleTransformGridTest,
    testing::Values(
        AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B,
        AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_4B,
        AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B));

//------------------------------------------------------------------------------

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
