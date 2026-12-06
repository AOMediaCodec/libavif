// Copyright 2026 Mike
// SPDX-License-Identifier: BSD-2-Clause

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include "avif/internal.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

//------------------------------------------------------------------------------

TEST(BoundsTest, SafeAddU64) {
  uint64_t out = 0xDEADBEEFu;
  EXPECT_TRUE(avifSafeAddU64(0, 0, &out));
  EXPECT_EQ(out, uint64_t{0});

  EXPECT_TRUE(avifSafeAddU64(UINT64_MAX, 0, &out));
  EXPECT_EQ(out, UINT64_MAX);

  EXPECT_TRUE(avifSafeAddU64(0, UINT64_MAX, &out));
  EXPECT_EQ(out, UINT64_MAX);

  out = 42;
  EXPECT_FALSE(avifSafeAddU64(UINT64_MAX, 1, &out));
  EXPECT_EQ(out, uint64_t{42});

  EXPECT_FALSE(avifSafeAddU64(1, UINT64_MAX, &out));
  EXPECT_EQ(out, uint64_t{42});

  const uint64_t half_plus_one = (UINT64_MAX / 2) + 1;
  EXPECT_FALSE(avifSafeAddU64(half_plus_one, half_plus_one, &out));
  EXPECT_EQ(out, uint64_t{42});
}

TEST(BoundsTest, SafeAddSize) {
  size_t out = 123;
  EXPECT_TRUE(avifSafeAddSize(0, 0, &out));
  EXPECT_EQ(out, size_t{0});

  EXPECT_TRUE(avifSafeAddSize(SIZE_MAX, 0, &out));
  EXPECT_EQ(out, SIZE_MAX);

  EXPECT_TRUE(avifSafeAddSize(SIZE_MAX - 5, 5, &out));
  EXPECT_EQ(out, SIZE_MAX);

  out = 99;
  EXPECT_FALSE(avifSafeAddSize(SIZE_MAX, 1, &out));
  EXPECT_EQ(out, size_t{99});

  EXPECT_FALSE(avifSafeAddSize(SIZE_MAX - 5, 6, &out));
  EXPECT_EQ(out, size_t{99});
}

TEST(BoundsTest, SafeMulSize) {
  size_t out = 77;
  EXPECT_TRUE(avifSafeMulSize(0, SIZE_MAX, &out));
  EXPECT_EQ(out, size_t{0});

  EXPECT_TRUE(avifSafeMulSize(SIZE_MAX, 0, &out));
  EXPECT_EQ(out, size_t{0});

  EXPECT_TRUE(avifSafeMulSize(1, SIZE_MAX, &out));
  EXPECT_EQ(out, SIZE_MAX);

  const size_t max_u32_elems = SIZE_MAX / sizeof(uint32_t);
  EXPECT_TRUE(avifSafeMulSize(max_u32_elems, sizeof(uint32_t), &out));
  EXPECT_EQ(out, max_u32_elems * sizeof(uint32_t));

  out = 55;
  EXPECT_FALSE(avifSafeMulSize(max_u32_elems + 1, sizeof(uint32_t), &out));
  EXPECT_EQ(out, size_t{55});

  EXPECT_FALSE(avifSafeMulSize(SIZE_MAX, 2, &out));
  EXPECT_EQ(out, size_t{55});

  const size_t half_bits_power = size_t{1} << (sizeof(size_t) * 4);
  EXPECT_FALSE(avifSafeMulSize(half_bits_power, half_bits_power, &out));
  EXPECT_EQ(out, size_t{55});
}

TEST(BoundsTest, CheckedU64ToSize) {
  size_t out = 11;
  EXPECT_TRUE(avifCheckedU64ToSize(0, &out));
  EXPECT_EQ(out, size_t{0});

  EXPECT_TRUE(avifCheckedU64ToSize(UINT32_MAX, &out));
  EXPECT_EQ(out, static_cast<size_t>(UINT32_MAX));

  EXPECT_TRUE(avifCheckedU64ToSize(SIZE_MAX, &out));
  EXPECT_EQ(out, SIZE_MAX);

#if UINT64_MAX > SIZE_MAX
  out = 33;
  EXPECT_FALSE(avifCheckedU64ToSize(static_cast<uint64_t>(SIZE_MAX) + 1, &out));
  EXPECT_EQ(out, size_t{33});

  EXPECT_FALSE(avifCheckedU64ToSize(UINT64_MAX, &out));
  EXPECT_EQ(out, size_t{33});
#endif
}

TEST(BoundsTest, AllocArrayOverflowAndZeroRejected) {
  EXPECT_EQ(avifAllocArray(0, sizeof(uint32_t)), nullptr);
  EXPECT_EQ(avifAllocArray(16, 0), nullptr);

  // Overflowing multiplications must be rejected before reaching avifAlloc().
  EXPECT_EQ(avifAllocArray((SIZE_MAX / sizeof(uint32_t)) + 1, sizeof(uint32_t)),
            nullptr);
  EXPECT_EQ(avifAllocArray(SIZE_MAX, 2), nullptr);
  const size_t half_bits_power = size_t{1} << (sizeof(size_t) * 4);
  EXPECT_EQ(avifAllocArray(half_bits_power, half_bits_power), nullptr);

  uint32_t* arr = static_cast<uint32_t*>(avifAllocArray(16, sizeof(uint32_t)));
  ASSERT_NE(arr, nullptr);
  for (uint32_t i = 0; i < 16; ++i) {
    arr[i] = i;
  }
  EXPECT_EQ(arr[15], 15u);
  avifFree(arr);
}

TEST(BoundsTest, ExtentMergeNormalAndOverflow) {
  // Merging two empty extents overwrites dst with src (existing upstream
  // semantics for !dst->size).
  avifExtent both_empty_dst = {0, 0};
  const avifExtent both_empty_src = {0, 0};
  EXPECT_EQ(avifExtentMerge(&both_empty_dst, &both_empty_src), AVIF_RESULT_OK);
  EXPECT_EQ(both_empty_dst.offset, uint64_t{0});
  EXPECT_EQ(both_empty_dst.size, size_t{0});

  avifExtent nonzero_offset_empty_dst = {123, 0};
  const avifExtent nonzero_offset_empty_src = {456, 0};
  EXPECT_EQ(
      avifExtentMerge(&nonzero_offset_empty_dst, &nonzero_offset_empty_src),
      AVIF_RESULT_OK);
  EXPECT_EQ(nonzero_offset_empty_dst.offset, uint64_t{456});
  EXPECT_EQ(nonzero_offset_empty_dst.size, size_t{0});

  // Merging into an empty dst adopts src.
  avifExtent dst = {0, 0};
  const avifExtent src1 = {100, 50};
  EXPECT_EQ(avifExtentMerge(&dst, &src1), AVIF_RESULT_OK);
  EXPECT_EQ(dst.offset, uint64_t{100});
  EXPECT_EQ(dst.size, size_t{50});

  // Merging an empty src is a no-op.
  const avifExtent empty = {999, 0};
  EXPECT_EQ(avifExtentMerge(&dst, &empty), AVIF_RESULT_OK);
  EXPECT_EQ(dst.offset, uint64_t{100});
  EXPECT_EQ(dst.size, size_t{50});

  // Merging a disjoint earlier extent expands the bounding range.
  const avifExtent src2 = {40, 20};
  EXPECT_EQ(avifExtentMerge(&dst, &src2), AVIF_RESULT_OK);
  EXPECT_EQ(dst.offset, uint64_t{40});
  EXPECT_EQ(dst.size, size_t{110});

  // Boundary non-overflow at UINT64_MAX succeeds.
  avifExtent high_dst = {UINT64_MAX - 10, 10};
  const avifExtent high_src = {UINT64_MAX - 20, 5};
  EXPECT_EQ(avifExtentMerge(&high_dst, &high_src), AVIF_RESULT_OK);
  EXPECT_EQ(high_dst.offset, UINT64_MAX - 20);
  EXPECT_EQ(high_dst.size, size_t{20});

  // Overflowing src when dst is empty must fail without modifying dst.
  avifExtent empty_dst = {0, 0};
  const avifExtent bad_src = {UINT64_MAX - 4, 5};
  EXPECT_EQ(avifExtentMerge(&empty_dst, &bad_src),
            AVIF_RESULT_BMFF_PARSE_FAILED);
  EXPECT_EQ(empty_dst.offset, uint64_t{0});
  EXPECT_EQ(empty_dst.size, size_t{0});

  // Overflowing src when dst is non-empty must fail without modifying dst.
  avifExtent valid_dst = {10, 20};
  EXPECT_EQ(avifExtentMerge(&valid_dst, &bad_src),
            AVIF_RESULT_BMFF_PARSE_FAILED);
  EXPECT_EQ(valid_dst.offset, uint64_t{10});
  EXPECT_EQ(valid_dst.size, size_t{20});

  // Overflowing dst must also fail without modifying dst.
  avifExtent bad_dst = {UINT64_MAX - 3, 4};
  const avifExtent valid_src = {0, 10};
  EXPECT_EQ(avifExtentMerge(&bad_dst, &valid_src),
            AVIF_RESULT_BMFF_PARSE_FAILED);
  EXPECT_EQ(bad_dst.offset, UINT64_MAX - 3);
  EXPECT_EQ(bad_dst.size, size_t{4});
}

TEST(BoundsTest, PeekCompatibleFileTypeTruncatedFtypRejected) {
  // Header declares a 32-byte ftyp box, but only 16 bytes are present.
  const uint8_t truncated_ftyp[] = {
      0x00, 0x00, 0x00, 0x20,  // size = 32
      'f',  't',  'y',  'p',   // type = ftyp
      'a',  'v',  'i',  'f',   // major_brand
      0x00, 0x00, 0x00, 0x00,  // minor_version
  };
  const avifROData input = {truncated_ftyp, sizeof(truncated_ftyp)};
  EXPECT_FALSE(avifPeekCompatibleFileType(&input));
}

TEST(BoundsTest, TruncatedVisualSampleEntryDiagnosticPreserved) {
  // Build a minimal ftyp('avis') + moov/trak/mdia/minf/stbl/stsd containing an
  // av01 SampleEntry shorter than VISUALSAMPLEENTRY_SIZE (78 bytes).
  testutil::AvifRwData file_data;
  avifRWStream s;
  avifRWStreamStart(&s, &file_data);

  avifBoxMarker ftyp;
  ASSERT_EQ(avifRWStreamWriteBox(&s, "ftyp", AVIF_BOX_SIZE_TBD, &ftyp),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteChars(&s, "avis", 4), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteU32(&s, 0), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteChars(&s, "avis", 4), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamFinishBox(&s, ftyp), AVIF_RESULT_OK);

  avifBoxMarker moov, trak, mdia, minf, stbl, stsd, av01;
  ASSERT_EQ(avifRWStreamWriteBox(&s, "moov", AVIF_BOX_SIZE_TBD, &moov),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteBox(&s, "trak", AVIF_BOX_SIZE_TBD, &trak),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteBox(&s, "mdia", AVIF_BOX_SIZE_TBD, &mdia),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteBox(&s, "minf", AVIF_BOX_SIZE_TBD, &minf),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteBox(&s, "stbl", AVIF_BOX_SIZE_TBD, &stbl),
            AVIF_RESULT_OK);
  ASSERT_EQ(
      avifRWStreamWriteFullBox(&s, "stsd", AVIF_BOX_SIZE_TBD, 0, 0, &stsd),
      AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteU32(&s, 1), AVIF_RESULT_OK);  // entry_count = 1
  ASSERT_EQ(avifRWStreamWriteBox(&s, "av01", AVIF_BOX_SIZE_TBD, &av01),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamWriteZeros(&s, 16), AVIF_RESULT_OK);  // < 78 bytes
  ASSERT_EQ(avifRWStreamFinishBox(&s, av01), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamFinishBox(&s, stsd), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamFinishBox(&s, stbl), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamFinishBox(&s, minf), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamFinishBox(&s, mdia), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamFinishBox(&s, trak), AVIF_RESULT_OK);
  ASSERT_EQ(avifRWStreamFinishBox(&s, moov), AVIF_RESULT_OK);
  avifRWStreamFinishWrite(&s);

  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(
      avifDecoderSetIOMemory(decoder.get(), file_data.data, file_data.size),
      AVIF_RESULT_OK);
  EXPECT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_BMFF_PARSE_FAILED);
  EXPECT_STREQ(decoder->diag.error,
               "Not enough bytes to parse VisualSampleEntry");
}

//------------------------------------------------------------------------------

}  // namespace
}  // namespace avif
