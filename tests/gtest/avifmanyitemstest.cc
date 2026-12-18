// Copyright 2026 the libavif contributors
// SPDX-License-Identifier: BSD-2-Clause

#include <cstdint>
#include <cstring>
#include <vector>

#include "avif/avif.h"
#include "avif/avif_cxx.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Minimal BMFF box writer for building a 'meta' box with many items.
class BoxWriter {
 public:
  void FourCC(const char* type) {
    data_.insert(data_.end(), type, type + 4);
  }
  void U8(uint8_t value) { data_.push_back(value); }
  void U16(uint16_t value) {
    U8(static_cast<uint8_t>(value >> 8));
    U8(static_cast<uint8_t>(value));
  }
  void U32(uint32_t value) {
    U16(static_cast<uint16_t>(value >> 16));
    U16(static_cast<uint16_t>(value));
  }
  // Starts a box and returns the offset of its size field.
  size_t BeginBox(const char* type) {
    const size_t offset = data_.size();
    U32(0);
    FourCC(type);
    return offset;
  }
  void EndBox(size_t offset) {
    const uint32_t size = static_cast<uint32_t>(data_.size() - offset);
    data_[offset] = static_cast<uint8_t>(size >> 24);
    data_[offset + 1] = static_cast<uint8_t>(size >> 16);
    data_[offset + 2] = static_cast<uint8_t>(size >> 8);
    data_[offset + 3] = static_cast<uint8_t>(size);
  }
  const std::vector<uint8_t>& data() const { return data_; }

 private:
  std::vector<uint8_t> data_;
};

void WriteFileTypeAndMetaHeader(BoxWriter* writer) {
  size_t box = writer->BeginBox("ftyp");
  writer->FourCC("avif");
  writer->U32(0);
  writer->FourCC("avif");
  writer->FourCC("mif1");
  writer->EndBox(box);
}

size_t BeginMeta(BoxWriter* writer) {
  const size_t meta = writer->BeginBox("meta");
  writer->U32(0);  // version and flags
  const size_t hdlr = writer->BeginBox("hdlr");
  writer->U32(0);  // version and flags
  writer->U32(0);  // pre_defined
  writer->FourCC("pict");
  writer->U32(0);
  writer->U32(0);
  writer->U32(0);  // reserved
  writer->U8(0);   // name
  writer->EndBox(hdlr);
  return meta;
}

avifResult Parse(const std::vector<uint8_t>& encoded) {
  DecoderPtr decoder(avifDecoderCreate());
  if (decoder == nullptr) return AVIF_RESULT_UNKNOWN_ERROR;
  const avifResult result =
      avifDecoderSetIOMemory(decoder.get(), encoded.data(), encoded.size());
  if (result != AVIF_RESULT_OK) return result;
  return avifDecoderParse(decoder.get());
}

// Item lookup by ID used to scan every item parsed so far, so a file
// declaring many items (5 bytes per 'ipma' entry) took quadratic time to
// parse: 100000 entries in a 500 kB file took over 20 seconds. The items
// below have no primary item, so parsing must still fail the same way,
// just without the quadratic scan. The 'iinf' box then refers to the same
// items in reverse order, exercising lookups of existing items.
TEST(ManyItemsTest, IpmaEntriesAndReverseIinf) {
  constexpr uint32_t kItemCount = 20000;
  BoxWriter writer;
  WriteFileTypeAndMetaHeader(&writer);
  const size_t meta = BeginMeta(&writer);

  const size_t iprp = writer.BeginBox("iprp");
  const size_t ipco = writer.BeginBox("ipco");
  writer.EndBox(ipco);
  const size_t ipma = writer.BeginBox("ipma");
  writer.U32(0x01000000);  // version 1, flags 0
  writer.U32(kItemCount);
  for (uint32_t item_id = 1; item_id <= kItemCount; ++item_id) {
    writer.U32(item_id);
    writer.U8(0);  // association_count
  }
  writer.EndBox(ipma);
  writer.EndBox(iprp);

  const size_t iinf = writer.BeginBox("iinf");
  writer.U32(0x01000000);  // version 1, flags 0
  writer.U32(kItemCount);
  for (uint32_t item_id = kItemCount; item_id >= 1; --item_id) {
    const size_t infe = writer.BeginBox("infe");
    writer.U32(0x03000000);  // version 3, flags 0
    writer.U32(item_id);
    writer.U16(0);  // item_protection_index
    writer.FourCC("av01");
    writer.U8(0);  // item_name
    writer.EndBox(infe);
    if (item_id == 1) break;
  }
  writer.EndBox(iinf);
  writer.EndBox(meta);

  EXPECT_EQ(Parse(writer.data()), AVIF_RESULT_MISSING_IMAGE_ITEM);
}

// A second 'ipma' association for the same item must still be rejected,
// which relies on finding the item created by the first association.
TEST(ManyItemsTest, DuplicateIpmaAssociationRejected) {
  BoxWriter writer;
  WriteFileTypeAndMetaHeader(&writer);
  const size_t meta = BeginMeta(&writer);

  const size_t iprp = writer.BeginBox("iprp");
  const size_t ipco = writer.BeginBox("ipco");
  writer.EndBox(ipco);
  size_t ipma = writer.BeginBox("ipma");
  writer.U32(0x01000000);  // version 1, flags 0
  writer.U32(1);           // entry_count
  writer.U32(7);           // item_ID
  writer.U8(0);            // association_count
  writer.EndBox(ipma);
  ipma = writer.BeginBox("ipma");
  writer.U32(0);   // version 0, flags 0
  writer.U32(1);   // entry_count
  writer.U16(7);   // item_ID
  writer.U8(0);    // association_count
  writer.EndBox(ipma);
  writer.EndBox(iprp);
  writer.EndBox(meta);

  EXPECT_EQ(Parse(writer.data()), AVIF_RESULT_BMFF_PARSE_FAILED);
}

}  // namespace
}  // namespace avif
