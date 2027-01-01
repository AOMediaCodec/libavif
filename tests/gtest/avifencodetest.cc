// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <climits>
#include <iostream>

#include "avif/avif.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

//------------------------------------------------------------------------------

TEST(BasicTest, Encode) {
  ImagePtr image = testutil::ReadImage(data_path, "paris_exif_xmp_icc.jpg");
  ASSERT_NE(image, nullptr);

  EncoderPtr encoder(avifEncoderCreate());
  ASSERT_NE(encoder, nullptr);
  testutil::AvifRwData encoded;
  ASSERT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded),
            AVIF_RESULT_OK);

  // Uncomment to save the generated file to disk.
  // std::ofstream(testing::TempDir() + "avifencodetest.avif", std::ios::binary)
  //     .write(reinterpret_cast<char*>(encoded.data), encoded.size);
}

//------------------------------------------------------------------------------

TEST(BasicTest, EncodeWithOutOfRangeQuantizers) {
  ImagePtr image = testutil::ReadImage(data_path, "paris_exif_xmp_icc.jpg");
  ASSERT_NE(image, nullptr);

  const int quantizer_pairs[][2] = {{INT_MIN, INT_MIN},
                                    {INT_MAX, INT_MAX},
                                    {INT_MIN, INT_MAX}};
  for (const auto& quantizer_pair : quantizer_pairs) {
    EncoderPtr encoder(avifEncoderCreate());
    ASSERT_NE(encoder, nullptr);
    // quality/qualityAlpha are AVIF_QUALITY_DEFAULT, so they are derived
    // from the quantizers. Averaging extreme out-of-range quantizers must
    // not overflow.
    encoder->minQuantizer = quantizer_pair[0];
    encoder->maxQuantizer = quantizer_pair[1];
    encoder->minQuantizerAlpha = quantizer_pair[0];
    encoder->maxQuantizerAlpha = quantizer_pair[1];
    testutil::AvifRwData encoded;
    ASSERT_EQ(avifEncoderWrite(encoder.get(), image.get(), &encoded),
              AVIF_RESULT_OK);
  }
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
