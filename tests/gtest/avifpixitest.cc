// Copyright 2025 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <cstring>
#include <iostream>
#include <string>

#include "avif/avif.h"
#include "avif/avif_cxx.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

//------------------------------------------------------------------------------

#if defined(AVIF_ENABLE_EXPERIMENTAL_EXTENDED_PIXI)
TEST(AvifPixiTest, SameOutput) {
  ImagePtr image =
      testutil::CreateImage(4, 4, 8, AVIF_PIXEL_FORMAT_YUV420, AVIF_PLANES_YUV);
  ASSERT_NE(image, nullptr);
  image->yuvChromaSamplePosition = AVIF_CHROMA_SAMPLE_POSITION_VERTICAL;
  testutil::FillImageGradient(image.get());  // The pixels do not matter.

  // Encode.

  testutil::AvifRwData encoded_regular_pixi;
  EncoderPtr encoder_regular_pixi(avifEncoderCreate());
  ASSERT_NE(encoder_regular_pixi, nullptr);
  encoder_regular_pixi->speed = AVIF_SPEED_FASTEST;
  encoder_regular_pixi->headerFormat = AVIF_HEADER_DEFAULT;
  ASSERT_EQ(avifEncoderWrite(encoder_regular_pixi.get(), image.get(),
                             &encoded_regular_pixi),
            AVIF_RESULT_OK);

  testutil::AvifRwData encoded_extended_pixi;
  EncoderPtr encoder_extended_pixi(avifEncoderCreate());
  ASSERT_NE(encoder_extended_pixi, nullptr);
  encoder_extended_pixi->speed = AVIF_SPEED_FASTEST;
  encoder_extended_pixi->headerFormat = AVIF_HEADER_EXTENDED_PIXI;
  ASSERT_EQ(avifEncoderWrite(encoder_extended_pixi.get(), image.get(),
                             &encoded_extended_pixi),
            AVIF_RESULT_OK);
  EXPECT_LT(encoded_regular_pixi.size, encoded_extended_pixi.size);

  // Decode.

  ImagePtr decoded_regular_pixi(avifImageCreateEmpty());
  ASSERT_NE(decoded_regular_pixi, nullptr);
  DecoderPtr decoder_regular_pixi(avifDecoderCreate());
  ASSERT_NE(decoder_regular_pixi, nullptr);
  decoder_regular_pixi->imageContentToDecode |= AVIF_IMAGE_CONTENT_GAIN_MAP;
  ASSERT_EQ(avifDecoderReadMemory(
                decoder_regular_pixi.get(), decoded_regular_pixi.get(),
                encoded_regular_pixi.data, encoded_regular_pixi.size),
            AVIF_RESULT_OK);

  ImagePtr decoded_extended_pixi(avifImageCreateEmpty());
  ASSERT_NE(decoded_extended_pixi, nullptr);
  DecoderPtr decoder_extended_pixi(avifDecoderCreate());
  ASSERT_NE(decoder_extended_pixi, nullptr);
  decoder_extended_pixi->imageContentToDecode |= AVIF_IMAGE_CONTENT_GAIN_MAP;
  ASSERT_EQ(avifDecoderReadMemory(
                decoder_extended_pixi.get(), decoded_extended_pixi.get(),
                encoded_extended_pixi.data, encoded_extended_pixi.size),
            AVIF_RESULT_OK);

  EXPECT_TRUE(
      testutil::AreImagesEqual(*decoded_regular_pixi, *decoded_extended_pixi));
}
#endif  // AVIF_ENABLE_EXPERIMENTAL_EXTENDED_PIXI

TEST(AvifPixiTest, ExtendedPixiWorksEvenWithoutCMakeFlagOn) {
  const testutil::AvifRwData avif =
      testutil::ReadFile(std::string(data_path) + "extended_pixi.avif");
  ASSERT_NE(avif.size, 0u);
  ImagePtr image(avifImageCreateEmpty());
  ASSERT_NE(image, nullptr);
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(
      avifDecoderReadMemory(decoder.get(), image.get(), avif.data, avif.size),
      AVIF_RESULT_OK);
  EXPECT_EQ(image->yuvFormat, AVIF_PIXEL_FORMAT_YUV420);
  EXPECT_EQ(image->yuvChromaSamplePosition,
            AVIF_CHROMA_SAMPLE_POSITION_VERTICAL);
}

TEST(AvifPixiTest, UnassociatedUnsupportedVersion) {
  testutil::AvifRwData encoded = testutil::ReadFile(
      std::string(data_path) + "circle_custom_properties.avif");
  ASSERT_GT(encoded.size, 475u);
  // Remove both 'ipma' associations to property 2 ('1234'). The color and
  // alpha items use the 'pixi' properties at indices 5 and 8, respectively.
  ASSERT_EQ(std::memcmp(encoded.data + 267, "1234", 4), 0);
  ASSERT_EQ(encoded.data[465], 2);
  ASSERT_EQ(encoded.data[475], 2);
  encoded.data[465] = encoded.data[475] = 0;
  const ImagePtr reference = testutil::Decode(encoded.data, encoded.size);
  ASSERT_NE(reference, nullptr);

  // Changing the unused property must not shift any later property indices.
  std::memcpy(encoded.data + 267, "pixi", 4);
  encoded.data[271] = 1;  // version
  const ImagePtr decoded = testutil::Decode(encoded.data, encoded.size);
  ASSERT_NE(decoded, nullptr);
  EXPECT_TRUE(testutil::AreImagesEqual(*reference, *decoded));
}

TEST(AvifPixiTest, AssociatedUnsupportedVersion) {
  testutil::AvifRwData encoded =
      testutil::ReadFile(std::string(data_path) + "extended_pixi.avif");
  ASSERT_GT(encoded.size, 270u);
  ASSERT_EQ(std::memcmp(encoded.data + 201, "pixi", 4), 0);
  ASSERT_EQ(encoded.data[270], 2);  // 'ipma' association to 'pixi'
  const ImagePtr reference = testutil::Decode(encoded.data, encoded.size);
  ASSERT_NE(reference, nullptr);

  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  const auto decode = [&](bool require_pixi) {
    DecoderPtr decoder(avifDecoderCreate());
    if (!decoder) return AVIF_RESULT_OUT_OF_MEMORY;
    if (!require_pixi) decoder->strictFlags &= ~AVIF_STRICT_PIXI_REQUIRED;
    return avifDecoderReadMemory(decoder.get(), decoded.get(), encoded.data,
                                 encoded.size);
  };

  encoded.data[205] = 2;  // version
  EXPECT_EQ(decode(/*require_pixi=*/true), AVIF_RESULT_BMFF_PARSE_FAILED);
  ASSERT_EQ(decode(/*require_pixi=*/false), AVIF_RESULT_OK);
  EXPECT_TRUE(testutil::AreImagesEqual(*reference, *decoded));

  encoded.data[270] |= 0x80;  // essential
  EXPECT_EQ(decode(/*require_pixi=*/false), AVIF_RESULT_MISSING_IMAGE_ITEM);
}

TEST(AvifPixiTest, UnsupportedVersionInTrack) {
  testutil::AvifRwData encoded =
      testutil::ReadFile(std::string(data_path) + "colors-animated-8bpc.avif");
  ASSERT_GT(encoded.size, 875u);
  // Replace 'ccst' in the visual sample entry, leaving 'ipco' untouched.
  ASSERT_EQ(std::memcmp(encoded.data + 871, "ccst", 4), 0);
  std::memcpy(encoded.data + 871, "pixi", 4);
  encoded.data[875] = 1;  // version
  const ImagePtr decoded = testutil::Decode(encoded.data, encoded.size);
  ASSERT_NE(decoded, nullptr);
  EXPECT_EQ(decoded->numProperties, 0u);
}

TEST(AvifHeaderFormatTest, ABI) {
  // avifEncoder::headerFormat was of type avifHeaderFormat in libavif
  // version 1.1.1:
  //   https://github.com/AOMediaCodec/libavif/blob/v1.1.1/include/avif/avif.h#L1498
  // It was later changed to avifHeaderFormatFlags to be able to combine
  // multiple avifHeaderFormat features. Check that it was not an ABI
  // incompatible change.
  EXPECT_EQ(sizeof(avifEncoder::headerFormat), sizeof(avifHeaderFormat));

#if defined(AVIF_ENABLE_EXPERIMENTAL_EXTENDED_PIXI)
  // Check that the field can be assigned with a combination of flags without
  // compile errors:
  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  encoder->headerFormat = AVIF_HEADER_DEFAULT | AVIF_HEADER_EXTENDED_PIXI;
#endif  // AVIF_ENABLE_EXPERIMENTAL_EXTENDED_PIXI
}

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
