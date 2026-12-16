// Copyright 2024 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <cstring>
#include <vector>

#include "avif/avif.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

//------------------------------------------------------------------------------

void WriteBE32(uint8_t* dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v >> 24);
  dst[1] = static_cast<uint8_t>(v >> 16);
  dst[2] = static_cast<uint8_t>(v >> 8);
  dst[3] = static_cast<uint8_t>(v);
}

void WriteBE64(uint8_t* dst, uint64_t v) {
  WriteBE32(dst, static_cast<uint32_t>(v >> 32));
  WriteBE32(dst + 4, static_cast<uint32_t>(v));
}

struct NullOnZeroReadIO {
  avifIO io;
  const uint8_t* data;
  size_t size;
  size_t zero_byte_reads;
};

avifResult NullOnZeroRead(struct avifIO* io, uint32_t readFlags,
                          uint64_t offset, size_t size, avifROData* out) {
  if (readFlags != 0) {
    return AVIF_RESULT_IO_ERROR;
  }
  auto* reader = reinterpret_cast<NullOnZeroReadIO*>(io);
  if (size == 0) {
    ++reader->zero_byte_reads;
    out->data = nullptr;
    out->size = 0;
    return AVIF_RESULT_OK;
  }
  if (offset > reader->size) {
    out->data = nullptr;
    out->size = 0;
    return AVIF_RESULT_OK;
  }
  const uint64_t available = reader->size - offset;
  out->data = reader->data + offset;
  out->size = (size > available) ? static_cast<size_t>(available) : size;
  return AVIF_RESULT_OK;
}

TEST(IlocTest, TwoExtents) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }

  const ImagePtr source =
      testutil::ReadImage(data_path, "ArcTriomphe-cHRM-orig.png");
  const ImagePtr decoded =
      testutil::DecodeFile(std::string(data_path) +
                           "arc_triomphe_extent1000_nullbyte_extent1310.avif");
  ASSERT_NE(source, nullptr);
  ASSERT_NE(decoded, nullptr);
  const double psnr = testutil::GetPsnr(*source, *decoded);
  EXPECT_GT(psnr, 30.0);
  EXPECT_LT(psnr, 45.0);
}

// Prepend a zero-length iloc extent with an arbitrary 64-bit offset before the
// two real extents of arc_triomphe_extent1000_nullbyte_extent1310.avif.
// avifDecoderNthImageMaxExtent() must ignore zero-length extents instead of
// stretching outExtent->size across ~2^64 bytes, and decoding must succeed.
TEST(IlocTest, ZeroLengthExtentWithFarOffsetIgnored) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }

  const testutil::AvifRwData orig =
      testutil::ReadFile(std::string(data_path) +
                         "arc_triomphe_extent1000_nullbyte_extent1310.avif");
  ASSERT_EQ(orig.size, size_t{2601});
  // Verify original box layout: meta @32 (size 250), iloc @98 (size 38).
  ASSERT_EQ(std::memcmp(orig.data + 36, "meta", 4), 0);
  ASSERT_EQ(std::memcmp(orig.data + 102, "iloc", 4), 0);

  // Rewrite iloc with offset_size=8, length_size=4 and 3 extents:
  //   extent 0: { offset = 0xFFFFFFFFFFFFFF00ULL, length = 0 }
  //   extent 1: { offset = 290 + delta,           length = 1000 }
  //   extent 2: { offset = 1291 + delta,          length = 1310 }
  // Original iloc payload had 2 extents * 8 bytes = 16 bytes; new iloc has
  // 3 extents * 12 bytes = 36 bytes (+20 bytes).
  constexpr uint32_t kDelta = 20;
  std::vector<uint8_t> data;
  data.reserve(orig.size + kDelta);
  data.insert(data.end(), orig.data, orig.data + 98);

  uint8_t new_iloc[38 + kDelta] = {};
  WriteBE32(new_iloc + 0, sizeof(new_iloc));
  std::memcpy(new_iloc + 4, "iloc", 4);
  new_iloc[12] = 0x84;  // offset_size=8, length_size=4
  new_iloc[13] = 0x00;  // base_offset_size=0, reserved=0
  new_iloc[15] = 0x01;  // item_count=1
  new_iloc[17] = 0x01;  // item_ID=1
  new_iloc[21] = 0x03;  // extent_count=3
  // Extent 0: 0-byte extent with huge offset.
  WriteBE64(new_iloc + 22, 0xFFFFFFFFFFFFFF00ULL);
  WriteBE32(new_iloc + 30, 0);
  // Extent 1: first real extent (shifted by kDelta).
  WriteBE64(new_iloc + 34, 290 + kDelta);
  WriteBE32(new_iloc + 42, 1000);
  // Extent 2: second real extent (shifted by kDelta).
  WriteBE64(new_iloc + 46, 1291 + kDelta);
  WriteBE32(new_iloc + 54, 1310);

  data.insert(data.end(), new_iloc, new_iloc + sizeof(new_iloc));
  data.insert(data.end(), orig.data + 136, orig.data + orig.size);
  WriteBE32(data.data() + 32, 250 + kDelta);  // grow meta box size

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderSetIOMemory(decoder.get(), data.data(), data.size()),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);

  avifExtent extent;
  ASSERT_EQ(avifDecoderNthImageMaxExtent(decoder.get(), 0, &extent),
            AVIF_RESULT_OK);
  EXPECT_EQ(extent.offset, uint64_t{290 + kDelta});
  EXPECT_EQ(extent.size, size_t{(1291 + kDelta + 1310) - (290 + kDelta)});
  EXPECT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
}

// Prepend a zero-length iloc extent at offset 0 and decode using a compliant
// custom avifIO that returns {nullptr, 0} on 0-byte reads.
// avifDecoderItemRead() must skip zero-length extents rather than invoking
// io->read(..., 0, ...) and passing NULL to memcpy(..., 0) (UBSan crash).
TEST(IlocTest, ZeroLengthExtentWithCustomIONoNullMemcpyUB) {
  if (!testutil::Av1DecoderAvailable()) {
    GTEST_SKIP() << "AV1 Codec unavailable, skip test.";
  }

  const testutil::AvifRwData orig =
      testutil::ReadFile(std::string(data_path) +
                         "arc_triomphe_extent1000_nullbyte_extent1310.avif");
  ASSERT_EQ(orig.size, size_t{2601});
  ASSERT_EQ(std::memcmp(orig.data + 36, "meta", 4), 0);
  ASSERT_EQ(std::memcmp(orig.data + 102, "iloc", 4), 0);

  constexpr uint32_t kDelta = 8;
  std::vector<uint8_t> data;
  data.reserve(orig.size + kDelta);
  data.insert(data.end(), orig.data, orig.data + 98);

  uint8_t new_iloc[38 + kDelta] = {};
  WriteBE32(new_iloc + 0, sizeof(new_iloc));
  std::memcpy(new_iloc + 4, "iloc", 4);
  new_iloc[12] = 0x44;  // offset_size=4, length_size=4
  new_iloc[13] = 0x00;
  new_iloc[15] = 0x01;  // item_count=1
  new_iloc[17] = 0x01;  // item_ID=1
  new_iloc[21] = 0x03;  // extent_count=3
  // Extent 0: 0-byte extent at offset 0.
  WriteBE32(new_iloc + 22, 0);
  WriteBE32(new_iloc + 26, 0);
  // Extent 1 & 2: original extents shifted by kDelta.
  WriteBE32(new_iloc + 30, 290 + kDelta);
  WriteBE32(new_iloc + 34, 1000);
  WriteBE32(new_iloc + 38, 1291 + kDelta);
  WriteBE32(new_iloc + 42, 1310);

  data.insert(data.end(), new_iloc, new_iloc + sizeof(new_iloc));
  data.insert(data.end(), orig.data + 136, orig.data + orig.size);
  WriteBE32(data.data() + 32, 250 + kDelta);  // grow meta box size

  NullOnZeroReadIO custom_io = {};
  custom_io.io.read = NullOnZeroRead;
  custom_io.io.sizeHint = data.size();
  custom_io.io.persistent = AVIF_FALSE;
  custom_io.data = data.data();
  custom_io.size = data.size();

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  avifDecoderSetIO(decoder.get(), &custom_io.io);
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK);

  avifExtent extent;
  ASSERT_EQ(avifDecoderNthImageMaxExtent(decoder.get(), 0, &extent),
            AVIF_RESULT_OK);
  EXPECT_EQ(extent.offset, uint64_t{290 + kDelta});
  EXPECT_EQ(extent.size, size_t{(1291 + kDelta + 1310) - (290 + kDelta)});

  ASSERT_EQ(avifDecoderNextImage(decoder.get()), AVIF_RESULT_OK);
  EXPECT_EQ(custom_io.zero_byte_reads, size_t{0});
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
