// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <vector>

#include "avif/internal.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

//------------------------------------------------------------------------------

TEST(StreamTest, Roundtrip) {
  // Write some fields.
  testutil::AvifRwData rw_data;
  avifRWStream rw_stream;
  avifRWStreamStart(&rw_stream, &rw_data);
  EXPECT_EQ(avifRWStreamOffset(&rw_stream), size_t{0});

  const uint8_t rw_somedata[] = {3, 1, 4};
  EXPECT_EQ(avifRWStreamWrite(&rw_stream, rw_somedata, sizeof(rw_somedata)),
            AVIF_RESULT_OK);

  const char rw_somechars[] = "somechars";
  EXPECT_EQ(
      avifRWStreamWriteChars(&rw_stream, rw_somechars, sizeof(rw_somechars)),
      AVIF_RESULT_OK);

  const char rw_box_type[] = "type";
  avifBoxMarker rw_box_marker;
  EXPECT_EQ(avifRWStreamWriteBox(&rw_stream, rw_box_type, /*contentSize=*/0,
                                 &rw_box_marker),
            AVIF_RESULT_OK);

  const uint8_t rw_someu8 = 0xAA;
  EXPECT_EQ(avifRWStreamWriteU8(&rw_stream, rw_someu8), AVIF_RESULT_OK);

  const int rw_full_box_version = 7;
  const uint32_t rw_full_box_flags = 0x555;
  avifBoxMarker rw_full_box_marker;
  EXPECT_EQ(avifRWStreamWriteFullBox(&rw_stream, rw_box_type, /*contentSize=*/0,
                                     rw_full_box_version, rw_full_box_flags,
                                     &rw_full_box_marker),
            AVIF_RESULT_OK);

  const uint16_t rw_someu16 = 0xAABB;
  EXPECT_EQ(avifRWStreamWriteU16(&rw_stream, rw_someu16), AVIF_RESULT_OK);

  ASSERT_EQ(avifRWStreamFinishBox(&rw_stream, rw_full_box_marker),
            AVIF_RESULT_OK);

  ASSERT_EQ(avifRWStreamFinishBox(&rw_stream, rw_box_marker), AVIF_RESULT_OK);

  const uint32_t rw_someu32 = 0xAABBCCDD;
  EXPECT_EQ(avifRWStreamWriteU32(&rw_stream, rw_someu32), AVIF_RESULT_OK);

  const uint64_t rw_someu64 = 0xAABBCCDDEEFF0011;
  EXPECT_EQ(avifRWStreamWriteU64(&rw_stream, rw_someu64), AVIF_RESULT_OK);

  const size_t rw_somebitcount = 6;
  const uint32_t rw_somebits = (1 << rw_somebitcount) - 2;
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, rw_somebits, rw_somebitcount),
            AVIF_RESULT_OK);
  const size_t rw_maxbitcount = sizeof(uint32_t) * 8;
  const uint32_t rw_maxbits = std::numeric_limits<uint32_t>::max();
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, rw_maxbits, rw_maxbitcount),
            AVIF_RESULT_OK);

  const uint32_t skipbitcount = 23;
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 0, skipbitcount), AVIF_RESULT_OK);

  const uint32_t rw_somebit = 1;
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, rw_somebit, /*bitCount=*/1),
            AVIF_RESULT_OK);

  // Pad till byte alignment.
  EXPECT_NE(rw_stream.numUsedBitsInPartialByte, 0);
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 0,
                                  8 - rw_stream.numUsedBitsInPartialByte),
            AVIF_RESULT_OK);

  const size_t num_zeros = 10000;
  EXPECT_EQ(avifRWStreamWriteZeros(&rw_stream, /*byteCount=*/num_zeros),
            AVIF_RESULT_OK);

  avifRWStreamFinishWrite(&rw_stream);

  // Read and compare the fields.
  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);
  avifROData ro_data = {rw_data.data, rw_data.size};
  avifROStream ro_stream;
  avifROStreamStart(&ro_stream, &ro_data, &diag, "diagContext");
  EXPECT_EQ(avifROStreamCurrent(&ro_stream), ro_data.data);
  EXPECT_EQ(avifROStreamOffset(&ro_stream), size_t{0});
  EXPECT_TRUE(avifROStreamHasBytesLeft(&ro_stream, rw_data.size));
  EXPECT_FALSE(avifROStreamHasBytesLeft(&ro_stream, rw_data.size + 1));
  EXPECT_EQ(avifROStreamRemainingBytes(&ro_stream), rw_data.size);

  std::vector<uint8_t> ro_somedata(sizeof(rw_somedata));
  EXPECT_TRUE(
      avifROStreamRead(&ro_stream, ro_somedata.data(), ro_somedata.size()));
  EXPECT_TRUE(std::equal(rw_somedata, rw_somedata + sizeof(rw_somedata),
                         ro_somedata.data()));

  std::vector<char> ro_somechars(sizeof(rw_somechars));
  EXPECT_TRUE(avifROStreamReadString(&ro_stream, ro_somechars.data(),
                                     ro_somechars.size()));
  EXPECT_TRUE(std::equal(rw_somechars, rw_somechars + sizeof(rw_somechars),
                         ro_somechars.data()));

  avifBoxHeader ro_box_header;
  EXPECT_TRUE(avifROStreamReadBoxHeader(&ro_stream, &ro_box_header));
  EXPECT_TRUE(std::equal(rw_box_type, rw_box_type + 4, ro_box_header.type));

  uint8_t ro_someu8;
  EXPECT_TRUE(avifROStreamRead(&ro_stream, &ro_someu8, /*size=*/1));
  EXPECT_EQ(rw_someu8, ro_someu8);

  avifBoxHeader ro_full_box_header;
  EXPECT_TRUE(avifROStreamReadBoxHeader(&ro_stream, &ro_full_box_header));
  EXPECT_TRUE(
      std::equal(rw_box_type, rw_box_type + 4, ro_full_box_header.type));
  uint8_t ro_full_box_version;
  uint32_t ro_full_box_flags;
  EXPECT_TRUE(avifROStreamReadVersionAndFlags(&ro_stream, &ro_full_box_version,
                                              &ro_full_box_flags));
  EXPECT_EQ(rw_full_box_version, ro_full_box_version);
  EXPECT_EQ(rw_full_box_flags, ro_full_box_flags);

  uint16_t ro_someu16;
  EXPECT_TRUE(avifROStreamReadU16(&ro_stream, &ro_someu16));
  EXPECT_EQ(rw_someu16, ro_someu16);

  uint32_t ro_someu32;
  EXPECT_TRUE(avifROStreamReadU32(&ro_stream, &ro_someu32));
  EXPECT_EQ(rw_someu32, ro_someu32);

  uint64_t ro_someu64;
  EXPECT_TRUE(avifROStreamReadU64(&ro_stream, &ro_someu64));
  EXPECT_EQ(rw_someu64, ro_someu64);

  uint32_t ro_somebits;
  EXPECT_TRUE(
      avifROStreamReadBitsU32(&ro_stream, &ro_somebits, rw_somebitcount));
  EXPECT_EQ(rw_somebits, ro_somebits);
  uint32_t ro_maxbits;
  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &ro_maxbits, rw_maxbitcount));
  EXPECT_EQ(rw_maxbits, ro_maxbits);

  EXPECT_TRUE(avifROStreamSkipBits(&ro_stream, skipbitcount));

  uint8_t ro_somebit;
  EXPECT_TRUE(avifROStreamReadBitsU8(&ro_stream, &ro_somebit, /*bitCount=*/1));
  EXPECT_EQ(rw_somebit, ro_somebit);

  // Pad till byte alignment.
  EXPECT_TRUE(
      avifROStreamSkipBits(&ro_stream, 8 - ro_stream.numUsedBitsInPartialByte));

  EXPECT_TRUE(avifROStreamSkip(&ro_stream, /*byteCount=*/num_zeros));
  EXPECT_FALSE(avifROStreamSkip(&ro_stream, /*byteCount=*/1));
}

TEST(StreamTest, SkipBits) {
  const uint8_t data[40] = {};
  avifROData ro_data = {data, sizeof(data)};
  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);
  avifROStream ro_stream;
  avifROStreamStart(&ro_stream, &ro_data, &diag, "diagContext");

  EXPECT_TRUE(avifROStreamSkip(&ro_stream, 32));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), 32);
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, 0);

  uint32_t unused;
  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &unused, 5));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), 33);
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, 5);

  EXPECT_TRUE(avifROStreamSkipBits(&ro_stream, 1));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), 33);
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, 6);

  EXPECT_TRUE(avifROStreamSkipBits(&ro_stream, 2));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), 33);
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, 0);
}

TEST(StreamTest, WriteBitsLimit) {
  testutil::AvifRwData rw_data;
  avifRWStream rw_stream;
  avifRWStreamStart(&rw_stream, &rw_data);
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 7, 3), AVIF_RESULT_OK);
  EXPECT_EQ(avifRWStreamWriteBits(&rw_stream, 8, 3),
            AVIF_RESULT_INVALID_ARGUMENT);
}

// Test the overflow checks in the makeRoom() function in src/stream.c.
TEST(StreamTest, OverflowChecksInMakeRoom) {
  testutil::AvifRwData rw_data;
  avifRWStream rw_stream;
  avifRWStreamStart(&rw_stream, &rw_data);
  const char ten_bytes[10] = {0};
  EXPECT_EQ(avifRWStreamWrite(&rw_stream, ten_bytes, 10), AVIF_RESULT_OK);
  EXPECT_EQ(avifRWStreamWrite(&rw_stream, ten_bytes, SIZE_MAX - 9),
            AVIF_RESULT_OUT_OF_MEMORY);
  EXPECT_EQ(avifRWStreamWrite(&rw_stream, ten_bytes, SIZE_MAX - 10),
            AVIF_RESULT_OUT_OF_MEMORY);
}

TEST(StreamTest, SkipBitsOverflowRejected) {
  const uint8_t data[16] = {};
  avifROData ro_data = {data, sizeof(data)};
  avifDiagnostics diag;
  avifROStream ro_stream;

  // Overflowing bit counts from byte-aligned offset must fail without mutating
  // stream state.
  for (const size_t huge_bits :
       {SIZE_MAX, SIZE_MAX - 1, SIZE_MAX - 6, SIZE_MAX - 7, SIZE_MAX - 8}) {
    avifDiagnosticsClearError(&diag);
    avifROStreamStart(&ro_stream, &ro_data, &diag, "SkipBitsOverflow");
    EXPECT_FALSE(avifROStreamSkipBits(&ro_stream, huge_bits));
    EXPECT_EQ(avifROStreamOffset(&ro_stream), size_t{0});
    EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, size_t{0});
    EXPECT_NE(diag.error[0], '\0');
  }

  // Overflowing bit counts when a partial byte is active must also fail and
  // preserve both offset and numUsedBitsInPartialByte.
  avifDiagnosticsClearError(&diag);
  avifROStreamStart(&ro_stream, &ro_data, &diag, "SkipBitsPartialOverflow");
  uint32_t bits = 0;
  ASSERT_TRUE(avifROStreamReadBitsU32(&ro_stream, &bits, 3));
  ASSERT_EQ(avifROStreamOffset(&ro_stream), size_t{1});
  ASSERT_EQ(ro_stream.numUsedBitsInPartialByte, size_t{3});

  EXPECT_FALSE(avifROStreamSkipBits(&ro_stream, SIZE_MAX));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), size_t{1});
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, size_t{3});

  // Skipping exactly to the end of the buffer succeeds; one extra bit fails.
  const size_t remaining_bits = (sizeof(data) - 1) * 8 + 5;
  EXPECT_TRUE(avifROStreamSkipBits(&ro_stream, remaining_bits));
  EXPECT_EQ(avifROStreamOffset(&ro_stream), sizeof(data));
  EXPECT_EQ(ro_stream.numUsedBitsInPartialByte, size_t{0});
  EXPECT_FALSE(avifROStreamSkipBits(&ro_stream, 1));
}

TEST(StreamTest, ReadBitsU32Boundaries) {
  const uint8_t data[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xAA, 0x55, 0xAA, 0x55, 0x81};
  avifROData ro_data = {data, sizeof(data)};
  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);
  avifROStream ro_stream;
  avifROStreamStart(&ro_stream, &ro_data, &diag, "ReadBitsU32Boundaries");

  uint32_t v = 0x12345678u;
  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &v, 0));
  EXPECT_EQ(v, 0u);
  EXPECT_EQ(avifROStreamOffset(&ro_stream), size_t{0});

  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &v, 32));
  EXPECT_EQ(v, 0xFFFFFFFFu);

  // Unaligned 1-bit + 31-bit split across 4 bytes (0xAA55AA55).
  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &v, 1));
  EXPECT_EQ(v, 1u);
  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &v, 31));
  EXPECT_EQ(v, 0x2A55AA55u);

  // Full 8-bit single-byte read using unsigned mask.
  EXPECT_TRUE(avifROStreamReadBitsU32(&ro_stream, &v, 8));
  EXPECT_EQ(v, 0x81u);

  // Out-of-range bit count and truncated read must be rejected.
  EXPECT_FALSE(avifROStreamReadBitsU32(&ro_stream, &v, 33));
  EXPECT_FALSE(avifROStreamReadBitsU32(&ro_stream, &v, 1));
}

TEST(StreamTest, ReadSubstreamNormalAndTruncated) {
  const uint8_t data[] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
  avifROData ro_data = {data, sizeof(data)};
  avifDiagnostics diag;
  avifDiagnosticsClearError(&diag);
  avifROStream parent;
  avifROStreamStart(&parent, &ro_data, &diag, "Parent");

  // Slice first 2 bytes into a child substream.
  avifROData sub_data;
  avifROStream sub_stream;
  ASSERT_TRUE(
      avifROStreamReadSubstream(&parent, &sub_data, &sub_stream, 2, "Child1"));
  EXPECT_EQ(avifROStreamOffset(&parent), size_t{2});
  EXPECT_EQ(avifROStreamRemainingBytes(&parent), size_t{4});
  EXPECT_EQ(sub_data.data, data);
  EXPECT_EQ(sub_data.size, size_t{2});
  EXPECT_EQ(avifROStreamRemainingBytes(&sub_stream), size_t{2});

  uint16_t v16 = 0;
  ASSERT_TRUE(avifROStreamReadU16(&sub_stream, &v16));
  EXPECT_EQ(v16, 0x1020u);
  // Child substream cannot read into parent's remaining bytes.
  uint8_t extra = 0;
  EXPECT_FALSE(avifROStreamRead(&sub_stream, &extra, 1));

  // Nested substream from remaining 4 bytes.
  avifROData sub2_data;
  avifROStream sub2_stream;
  ASSERT_TRUE(
      avifROStreamReadSubstream(&parent, &sub2_data, &sub2_stream, 4, nullptr));
  EXPECT_EQ(avifROStreamOffset(&parent), sizeof(data));
  EXPECT_EQ(sub2_stream.diagContext, parent.diagContext);

  avifROData grand_data;
  avifROStream grand_stream;
  ASSERT_TRUE(avifROStreamReadSubstream(&sub2_stream, &grand_data,
                                        &grand_stream, 2, "Grandchild"));
  ASSERT_TRUE(avifROStreamReadU16(&grand_stream, &v16));
  EXPECT_EQ(v16, 0x3040u);
  ASSERT_TRUE(avifROStreamReadU16(&sub2_stream, &v16));
  EXPECT_EQ(v16, 0x5060u);

  // Zero-byte substream on exhausted stream and NULL-backed empty stream.
  avifROData empty_sub_data;
  avifROStream empty_sub_stream;
  EXPECT_TRUE(avifROStreamReadSubstream(&parent, &empty_sub_data,
                                        &empty_sub_stream, 0, "Empty"));
  EXPECT_EQ(empty_sub_data.size, size_t{0});

  avifROData null_data = {nullptr, 0};
  avifROStream null_stream;
  avifROStreamStart(&null_stream, &null_data, &diag, "NullParent");
  EXPECT_TRUE(avifROStreamReadSubstream(&null_stream, &empty_sub_data,
                                        &empty_sub_stream, 0, "NullEmpty"));
  EXPECT_EQ(empty_sub_data.data, nullptr);
  EXPECT_EQ(empty_sub_data.size, size_t{0});
  EXPECT_EQ(avifROStreamCurrent(&empty_sub_stream), nullptr);
  uint8_t dummy_byte = 0xAB;
  EXPECT_TRUE(avifROStreamRead(&empty_sub_stream, &dummy_byte, 0));
  EXPECT_EQ(dummy_byte, 0xAB);
  EXPECT_EQ(avifROStreamOffset(&empty_sub_stream), size_t{0});
  char str_buf[8] = "keep";
  EXPECT_FALSE(
      avifROStreamReadString(&empty_sub_stream, str_buf, sizeof(str_buf)));
  EXPECT_STREQ(str_buf, "keep");

  // Truncated substream requests fail and leave parent offset and output
  // objects untouched.
  avifDiagnosticsClearError(&diag);
  avifROStreamStart(&parent, &ro_data, &diag, "ParentTrunc");
  ASSERT_TRUE(avifROStreamSkip(&parent, 2));

  avifROData sentinel_data = {data + 1, 3};
  avifROStream sentinel_stream;
  avifROStreamStart(&sentinel_stream, &sentinel_data, &diag, "Sentinel");
  ASSERT_TRUE(avifROStreamSkip(&sentinel_stream, 1));
  avifROData out_data = sentinel_data;
  avifROStream out_stream = sentinel_stream;

  EXPECT_FALSE(
      avifROStreamReadSubstream(&parent, &out_data, &out_stream, 5, "TooBig"));
  EXPECT_EQ(avifROStreamOffset(&parent), size_t{2});
  EXPECT_NE(diag.error[0], '\0');
  EXPECT_EQ(out_data.data, sentinel_data.data);
  EXPECT_EQ(out_data.size, sentinel_data.size);
  EXPECT_EQ(out_stream.raw, sentinel_stream.raw);
  EXPECT_EQ(out_stream.offset, sentinel_stream.offset);
  EXPECT_EQ(out_stream.numUsedBitsInPartialByte,
            sentinel_stream.numUsedBitsInPartialByte);
  EXPECT_EQ(out_stream.diag, sentinel_stream.diag);
  EXPECT_EQ(out_stream.diagContext, sentinel_stream.diagContext);

  EXPECT_FALSE(avifROStreamReadSubstream(&parent, &out_data, &out_stream,
                                         SIZE_MAX, "Huge"));
  EXPECT_EQ(avifROStreamOffset(&parent), size_t{2});
  EXPECT_EQ(out_data.data, sentinel_data.data);
  EXPECT_EQ(out_data.size, sentinel_data.size);
  EXPECT_EQ(out_stream.raw, sentinel_stream.raw);
  EXPECT_EQ(out_stream.offset, sentinel_stream.offset);
  EXPECT_EQ(out_stream.diagContext, sentinel_stream.diagContext);
}

//------------------------------------------------------------------------------

}  // namespace
}  // namespace avif
