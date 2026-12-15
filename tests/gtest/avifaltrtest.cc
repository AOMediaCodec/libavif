// Copyright 2025 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <algorithm>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "avif/avif.h"
#include "avif/avif_cxx.h"
#include "avifincrtest_helpers.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

//------------------------------------------------------------------------------

// Verifies that avifDecoderParse() takes the 'sato' image item from the same
// 'atlr' group as the primary item into account.
TEST(AltrTest, SampleTransformDepthEqualToInput) {
  const ImagePtr image =
      testutil::ReadImage(data_path, "weld_16bit.png", AVIF_PIXEL_FORMAT_YUV444,
                          /*requested_depth=*/16);
  ASSERT_NE(image, nullptr);

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->quality = 0;  // Generate a tiny file as pixel values do not matter.
  encoder->speed = AVIF_SPEED_FASTEST;
  encoder->sampleTransformRecipe =
      AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_12B_8B_OVERLAP_4B;
  testutil::AvifRwData encoded;
  ASSERT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded),
            AVIF_RESULT_OK);

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode |= AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ASSERT_EQ(avifDecoderSetIOMemory(decoder.get(), encoded.data, encoded.size),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(decoder->image->depth, image->depth);
  ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(decoder->image->depth, image->depth);

  // Uncomment the following to generate the image used as input below.
  // std::ofstream("weld_sato_12B_8B_q0.avif", std::ios::binary)
  //     .write(reinterpret_cast<char*>(encoded.data), encoded.size);
}

// Verifies that avifDecoderNextImage() returns the same sample bit depth as
// avifDecoderParse().
TEST(AltrTest, SampleTransformDepthParseNextEqual) {
  const testutil::AvifRwData encoded =
      testutil::ReadFile(std::string(data_path) + "weld_sato_12B_8B_q0.avif");

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode |= AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ASSERT_EQ(avifDecoderSetIOMemory(decoder.get(), encoded.data, encoded.size),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
  const uint32_t depth = decoder->image->depth;
  EXPECT_EQ(depth, 16);

  ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(decoder->image->depth, depth);
}

TEST(AltrTest, SampleTransformDecoderReset) {
  const testutil::AvifRwData encoded =
      testutil::ReadFile(std::string(data_path) + "weld_sato_12B_8B_q0.avif");

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode |= AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ASSERT_EQ(avifDecoderSetIOMemory(decoder.get(), encoded.data, encoded.size),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderReset(decoder.get()), AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(decoder->image->depth, 16u);

  // avifDecoderSetSource() automatically resets an already parsed decoder.
  ASSERT_EQ(avifDecoderSetSource(decoder.get(), AVIF_DECODER_SOURCE_AUTO),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(decoder->image->depth, 16u);
}

// Verifies the fix for https://github.com/AOMediaCodec/libavif/issues/2979.
TEST(AltrTest, ZeroImageContentToDecode) {
  const std::string file_path =
      std::string(data_path) + "weld_sato_12B_8B_q0.avif";

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode = AVIF_IMAGE_CONTENT_NONE;
  ImagePtr image(avifImageCreateEmpty());
  ASSERT_NE(image, nullptr);
  ASSERT_EQ(avifDecoderReadFile(decoder.get(), image.get(), file_path.c_str()),
            AVIF_RESULT_NO_CONTENT);
}

TEST(AltrTest, OnlySampleTransformContentToDecode) {
  const std::string file_path =
      std::string(data_path) + "weld_sato_12B_8B_q0.avif";

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  // Has no effect without AVIF_IMAGE_CONTENT_COLOR_AND_ALPHA.
  decoder->imageContentToDecode = AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ImagePtr image(avifImageCreateEmpty());
  ASSERT_NE(image, nullptr);
  ASSERT_EQ(avifDecoderReadFile(decoder.get(), image.get(), file_path.c_str()),
            AVIF_RESULT_NO_CONTENT);
}

// A 'sato' derived image item that references zero input image items must be
// rejected at parse time. Otherwise it would reach an AVIF_ASSERT_OR_RETURN in
// avifDecoderApplySampleTransformForPlanesImpl() and surface as
// AVIF_RESULT_INTERNAL_ERROR.
TEST(AltrTest, SampleTransformZeroInputItemsRejected) {
  const std::string file_path =
      std::string(data_path) + "weld_sato_12B_8B_q0.avif";
  testutil::AvifRwData encoded = testutil::ReadFile(file_path);
  ASSERT_GE(encoded.size, size_t{0x7f1 + 17});

  // Sanity check: the fixture is the version this test was authored against.
  ASSERT_EQ(std::memcmp(encoded.data + 0x111, "dimg", 4), 0);
  ASSERT_EQ(encoded.data[0x7f1], 0x02);
  ASSERT_EQ(encoded.data[0x7f2], 0x07);

  // Demote the iref's inner reference type from 'dimg' to a type libavif does
  // not interpret, so no item gets dimgForID == sato.id (i.e. the 'sato' item
  // ends up with zero input image items).
  std::memcpy(encoded.data + 0x111, "xxxx", 4);
  // Rewrite the 17-byte 'sato' payload to a constants-only expression that
  // passes avifSampleTransformExpressionIsValid(_, /*numInputImageItems=*/0):
  //   token_count = 11, [CONSTANT(16), NEGATION x 10] -> stack stays at 1.
  encoded.data[0x7f2] = 0x0b;
  encoded.data[0x7f3] = 0x00;
  encoded.data[0x7f4] = 0x00;
  encoded.data[0x7f5] = 0x00;
  encoded.data[0x7f6] = 0x00;
  encoded.data[0x7f7] = 0x10;
  for (int i = 0; i < 10; ++i) {
    encoded.data[0x7f8 + i] = 0x40;
  }

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode |= AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ImagePtr image(avifImageCreateEmpty());
  ASSERT_NE(image, nullptr);
  const avifResult result = avifDecoderReadMemory(decoder.get(), image.get(),
                                                  encoded.data, encoded.size);
  EXPECT_NE(result, AVIF_RESULT_OK);
  EXPECT_NE(result, AVIF_RESULT_INTERNAL_ERROR);
}

void EncodeSampleTransform2x1Grid(testutil::AvifRwData* encoded) {
  const ImagePtr image =
      testutil::CreateImage(/*width=*/128, /*height=*/64, /*depth=*/16,
                            AVIF_PIXEL_FORMAT_YUV444, AVIF_PLANES_YUV);
  ASSERT_NE(image, nullptr);
  const uint32_t yuva[4] = {0, 32768, 32768, 65535};
  testutil::FillImagePlain(image.get(), yuva);

  const std::vector<ImagePtr> cells = testutil::ImageToGrid(image.get(), 2, 1);
  ASSERT_EQ(cells.size(), 2u);
  const std::vector<const avifImage*> cell_ptrs =
      testutil::UniquePtrToRawPtr(cells);

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->speed = AVIF_SPEED_FASTEST;
  encoder->quality = AVIF_QUALITY_WORST;
  encoder->sampleTransformRecipe =
      AVIF_SAMPLE_TRANSFORM_BIT_DEPTH_EXTENSION_8B_8B;
  ASSERT_EQ(avifEncoderAddImageGrid(encoder.get(), /*gridCols=*/2,
                                    /*gridRows=*/1, cell_ptrs.data(),
                                    AVIF_ADD_IMAGE_FLAG_SINGLE),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifEncoderFinish(encoder.get(), encoded), AVIF_RESULT_OK);
}

// A 'sato' input grid whose first tile has an unknown codec type must be
// rejected during parse instead of passing avifDecoderItemReadAndParse() and
// triggering an assert failure in
// avifDecoderItemCodecConfigOrFirstCellCodecConfig().
TEST(AltrTest, SampleTransformGridUnknownFirstTileCodecRejected) {
  testutil::AvifRwData encoded;
  ASSERT_NO_FATAL_FAILURE(EncodeSampleTransform2x1Grid(&encoded));

  // Replace the item type of the first tile of the residual grid from "av01" to
  // an unknown type "xxxx", while leaving the second tile as "av01".
  constexpr char kTarget[] = "av01SampleTransform";
  uint8_t* tile_type = std::search(encoded.data, encoded.data + encoded.size,
                                   kTarget, kTarget + sizeof(kTarget) - 1);
  ASSERT_NE(tile_type, encoded.data + encoded.size);
  std::memcpy(tile_type, "xxxx", 4);

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode |= AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  EXPECT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            AVIF_RESULT_INVALID_IMAGE_GRID);
}

// Even when the first tile in 'dimg' order has a valid codec type, a later tile
// with an unknown codec type that precedes it in 'meta->items' order must not
// cause avifDecoderItemCodecConfigOrFirstCellCodecConfig() to assert.
TEST(AltrTest, SampleTransformGridUnknownSecondTileCodecReversedDimgRejected) {
  testutil::AvifRwData encoded;
  ASSERT_NO_FATAL_FAILURE(EncodeSampleTransform2x1Grid(&encoded));

  // Find the two residual tile 'infe' boxes ("av01SampleTransform") and read
  // their 16-bit big-endian item_IDs (4 bytes before item_type in infe v2).
  constexpr char kTarget[] = "av01SampleTransform";
  constexpr size_t kTargetLen = sizeof(kTarget) - 1;
  uint8_t* first_tile_type = std::search(
      encoded.data, encoded.data + encoded.size, kTarget, kTarget + kTargetLen);
  ASSERT_NE(first_tile_type, encoded.data + encoded.size);
  ASSERT_GE(first_tile_type - encoded.data, 4);
  uint8_t* second_tile_type =
      std::search(first_tile_type + kTargetLen, encoded.data + encoded.size,
                  kTarget, kTarget + kTargetLen);
  ASSERT_NE(second_tile_type, encoded.data + encoded.size);
  ASSERT_GE(second_tile_type - encoded.data, 4);

  // Swap the two tile IDs in the residual grid's 'dimg' reference list inside
  // 'iref' so the valid tile comes first in 'dimg' order while the unknown tile
  // comes first in 'meta->items' order.
  constexpr char kIref[] = "iref";
  uint8_t* iref = std::search(encoded.data, encoded.data + encoded.size, kIref,
                              kIref + sizeof(kIref) - 1);
  ASSERT_NE(iref, encoded.data + encoded.size);
  const uint8_t dimg_pair[6] = {0x00,
                                0x02,
                                first_tile_type[-4],
                                first_tile_type[-3],
                                second_tile_type[-4],
                                second_tile_type[-3]};
  uint8_t* dimg_refs = std::search(iref, encoded.data + encoded.size, dimg_pair,
                                   dimg_pair + sizeof(dimg_pair));
  ASSERT_NE(dimg_refs, encoded.data + encoded.size);
  dimg_refs[2] = dimg_pair[4];
  dimg_refs[3] = dimg_pair[5];
  dimg_refs[4] = dimg_pair[2];
  dimg_refs[5] = dimg_pair[3];

  std::memcpy(first_tile_type, "xxxx", 4);

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  decoder->imageContentToDecode |= AVIF_IMAGE_CONTENT_SAMPLE_TRANSFORMS;
  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  EXPECT_EQ(avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                  encoded.size),
            AVIF_RESULT_INVALID_IMAGE_GRID);
}

//------------------------------------------------------------------------------

}  // namespace
}  // namespace avif

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc < 2) {
    std::cerr
        << "The path to the test data folder must be provided as an argument"
        << std::endl;
    return 1;
  }
  avif::data_path = argv[1];
  return RUN_ALL_TESTS();
}
