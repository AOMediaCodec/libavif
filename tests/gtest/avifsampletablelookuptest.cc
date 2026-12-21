// Copyright 2026 the libavif contributors
// SPDX-License-Identifier: BSD-2-Clause

// Tests the lookups in the 'stts' and 'stsc' boxes of an image sequence track.
// The files are colors-animated-8bpc.avif with rewritten sample tables. Every
// sample points at the first frame of the original file, and the codec never
// runs because only avifDecoderParse() and avifDecoderNthImageTiming() are
// called.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "avif/avif.h"
#include "avif/avif_cxx.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

//------------------------------------------------------------------------------

using Bytes = std::vector<uint8_t>;

struct Box {
  std::string type;
  Bytes payload;
  std::vector<Box> children;
};

bool IsContainer(const std::string& type) {
  return type == "moov" || type == "trak" || type == "mdia" || type == "minf" ||
         type == "stbl";
}

uint32_t ReadU32(const uint8_t* p) {
  return (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) |
         (uint32_t{p[2]} << 8) | uint32_t{p[3]};
}

void AppendU32(Bytes* bytes, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) {
    bytes->push_back(static_cast<uint8_t>(value >> shift));
  }
}

std::vector<Box> ParseBoxes(const uint8_t* data, size_t size) {
  std::vector<Box> boxes;
  size_t offset = 0;
  while (offset + 8 <= size) {
    const uint32_t box_size = ReadU32(data + offset);
    EXPECT_GE(box_size, 8u);
    EXPECT_LE(box_size, size - offset);
    if (box_size < 8 || box_size > size - offset) break;
    Box box;
    box.type.assign(reinterpret_cast<const char*>(data + offset + 4), 4);
    if (IsContainer(box.type)) {
      box.children = ParseBoxes(data + offset + 8, box_size - 8);
    } else {
      box.payload.assign(data + offset + 8, data + offset + box_size);
    }
    boxes.push_back(std::move(box));
    offset += box_size;
  }
  return boxes;
}

Bytes Serialize(const std::vector<Box>& boxes) {
  Bytes out;
  for (const Box& box : boxes) {
    const Bytes payload =
        IsContainer(box.type) ? Serialize(box.children) : box.payload;
    AppendU32(&out, static_cast<uint32_t>(8 + payload.size()));
    out.insert(out.end(), box.type.begin(), box.type.end());
    out.insert(out.end(), payload.begin(), payload.end());
  }
  return out;
}

Box* Find(std::vector<Box>* boxes, const std::string& type) {
  for (Box& box : *boxes) {
    if (box.type == type) return &box;
    Box* found = Find(&box.children, type);
    if (found != nullptr) return found;
  }
  return nullptr;
}

// {sample_count, sample_delta}
using SttsEntry = std::array<uint32_t, 2>;
// {first_chunk, samples_per_chunk}
using StscEntry = std::array<uint32_t, 2>;

struct SampleTable {
  // One 'stts' box per element. The entries of the later boxes are appended to
  // the entries of the first one.
  std::vector<std::vector<SttsEntry>> stts_boxes;
  // One 'stsc' box per element.
  std::vector<std::vector<StscEntry>> stsc_boxes;
  uint32_t chunk_count;
  uint32_t sample_count;
};

Bytes FullBox(const std::vector<uint32_t>& fields) {
  Bytes payload;
  AppendU32(&payload, 0);  // version and flags
  for (uint32_t field : fields) AppendU32(&payload, field);
  return payload;
}

// Returns colors-animated-8bpc.avif with the sample table of its track
// replaced by 'table'. Every sample is the first one of the original file.
Bytes MakeSequence(const Bytes& original, const SampleTable& table) {
  std::vector<Box> top = ParseBoxes(original.data(), original.size());
  const Box* stco = Find(&top, "stco");
  const Box* stsz = Find(&top, "stsz");
  EXPECT_NE(stco, nullptr);
  EXPECT_NE(stsz, nullptr);
  if (stco == nullptr || stsz == nullptr) return {};
  // Skip the version and flags, and the entry count.
  uint32_t first_chunk_offset = ReadU32(stco->payload.data() + 8);
  const uint32_t sample_size = ReadU32(stsz->payload.data() + 4) != 0
                                   ? ReadU32(stsz->payload.data() + 4)
                                   : ReadU32(stsz->payload.data() + 12);
  const size_t moov_index =
      std::find_if(top.begin(), top.end(),
                   [](const Box& box) { return box.type == "moov"; }) -
      top.begin();
  const size_t mdat_index =
      std::find_if(top.begin(), top.end(),
                   [](const Box& box) { return box.type == "mdat"; }) -
      top.begin();

  Bytes result;
  // The second pass has the final size of the 'moov' box, so that the chunk
  // offsets are right when 'mdat' follows it.
  for (int pass = 0; pass < 2; ++pass) {
    std::vector<Box> boxes = top;
    Box* stts = Find(&boxes, "stts");
    Box* stsc = Find(&boxes, "stsc");
    Box* stss = Find(&boxes, "stss");
    Box* stbl_stco = Find(&boxes, "stco");
    Box* stbl_stsz = Find(&boxes, "stsz");
    EXPECT_TRUE(stts != nullptr && stsc != nullptr && stss != nullptr);
    if (stts == nullptr || stsc == nullptr || stss == nullptr) return {};
    // Find the parent 'stbl' of the 'stts' box to add the extra boxes to it.
    Box* stbl = Find(&boxes, "stbl");
    EXPECT_NE(stbl, nullptr);

    auto make_stts = [](const std::vector<SttsEntry>& entries) {
      Bytes payload = FullBox({static_cast<uint32_t>(entries.size())});
      for (const SttsEntry& entry : entries) {
        AppendU32(&payload, entry[0]);
        AppendU32(&payload, entry[1]);
      }
      return payload;
    };
    auto make_stsc = [](const std::vector<StscEntry>& entries) {
      Bytes payload = FullBox({static_cast<uint32_t>(entries.size())});
      for (const StscEntry& entry : entries) {
        AppendU32(&payload, entry[0]);
        AppendU32(&payload, entry[1]);
        AppendU32(&payload, 1);  // sample_description_index
      }
      return payload;
    };

    stts->payload =
        make_stts(table.stts_boxes.empty() ? std::vector<SttsEntry>()
                                           : table.stts_boxes[0]);
    stsc->payload = make_stsc(table.stsc_boxes[0]);
    stbl_stco->payload = FullBox({table.chunk_count});
    for (uint32_t i = 0; i < table.chunk_count; ++i) {
      AppendU32(&stbl_stco->payload, first_chunk_offset);
    }
    stbl_stsz->payload = FullBox({sample_size, table.sample_count});
    stss->payload = FullBox({1, 1});  // Only the first sample is a keyframe.

    std::vector<Box> extra_boxes;
    for (size_t i = 1; i < table.stts_boxes.size(); ++i) {
      extra_boxes.push_back({"stts", make_stts(table.stts_boxes[i]), {}});
    }
    for (size_t i = 1; i < table.stsc_boxes.size(); ++i) {
      extra_boxes.push_back({"stsc", make_stsc(table.stsc_boxes[i]), {}});
    }
    stbl->children.insert(stbl->children.end(), extra_boxes.begin(),
                          extra_boxes.end());

    result = Serialize(boxes);
    if (pass == 0) {
      if (moov_index < mdat_index) {
        first_chunk_offset += static_cast<uint32_t>(result.size()) -
                              static_cast<uint32_t>(original.size());
      } else {
        break;
      }
    }
  }
  return result;
}

//------------------------------------------------------------------------------

struct Timing {
  uint64_t pts;
  uint64_t duration;
};

// Walks the frames and the 'stts' entries one by one, with 64-bit sums. The
// last entry extends past the end of the table, and no entry means a delta
// of 1.
std::vector<Timing> ReferenceTimings(const std::vector<SttsEntry>& entries,
                                     uint32_t frame_count) {
  std::vector<Timing> timings;
  timings.reserve(frame_count);
  size_t entry_index = 0;
  uint64_t samples_used_of_entry = 0;
  uint64_t pts = 0;
  for (uint32_t frame = 0; frame < frame_count; ++frame) {
    uint64_t delta = 1;
    if (!entries.empty()) {
      while (entry_index + 1 < entries.size() &&
             samples_used_of_entry == entries[entry_index][0]) {
        ++entry_index;
        samples_used_of_entry = 0;
      }
      delta = entries[entry_index][1];
      ++samples_used_of_entry;
    }
    timings.push_back({pts, delta});
    pts += delta;
  }
  return timings;
}

// Parses 'avif' and compares the timing of every frame with 'expected'.
void ExpectTimings(const Bytes& avif, const std::vector<Timing>& expected) {
  ASSERT_FALSE(avif.empty());
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderSetSource(decoder.get(), AVIF_DECODER_SOURCE_TRACKS),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderSetIOMemory(decoder.get(), avif.data(), avif.size()),
            AVIF_RESULT_OK);
  ASSERT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_OK)
      << decoder->diag.error;
  ASSERT_EQ(static_cast<size_t>(decoder->imageCount), expected.size());
  for (uint32_t frame = 0; frame < expected.size(); ++frame) {
    avifImageTiming timing;
    ASSERT_EQ(avifDecoderNthImageTiming(decoder.get(), frame, &timing),
              AVIF_RESULT_OK);
    // Stop at the first mismatch to keep the output short.
    ASSERT_EQ(timing.ptsInTimescales, expected[frame].pts) << "frame " << frame;
    ASSERT_EQ(timing.durationInTimescales, expected[frame].duration)
        << "frame " << frame;
  }
}

class AvifSampleTableLookupTest : public testing::Test {
 protected:
  void SetUp() override {
    const testutil::AvifRwData original = testutil::ReadFile(
        std::string(data_path) + "colors-animated-8bpc.avif");
    ASSERT_GT(original.size, 0u);
    original_.assign(original.data, original.data + original.size);
  }

  // One chunk per frame, one sample per chunk.
  SampleTable OneSamplePerChunk(uint32_t frame_count,
                                std::vector<SttsEntry> stts) const {
    SampleTable table;
    table.stts_boxes = {std::move(stts)};
    table.stsc_boxes = {{{1, 1}}};
    table.chunk_count = frame_count;
    table.sample_count = frame_count;
    return table;
  }

  void ExpectSttsLayout(uint32_t frame_count,
                        const std::vector<SttsEntry>& stts) const {
    ExpectTimings(MakeSequence(original_, OneSamplePerChunk(frame_count, stts)),
                  ReferenceTimings(stts, frame_count));
  }

  Bytes original_;
};

TEST_F(AvifSampleTableLookupTest, OneSttsEntry) {
  ExpectSttsLayout(8, {{8, 3}});
}

TEST_F(AvifSampleTableLookupTest, SeveralSttsEntries) {
  ExpectSttsLayout(10, {{3, 10}, {4, 25}, {3, 7}});
}

TEST_F(AvifSampleTableLookupTest, SttsEntriesWithZeroCount) {
  // Zero count entries at the start, in the middle and at the end.
  ExpectSttsLayout(8, {{0, 9}, {3, 10}, {0, 11}, {3, 20}, {0, 12}});
  ExpectSttsLayout(8, {{0, 9}, {0, 11}});
}

TEST_F(AvifSampleTableLookupTest, SttsFramesPastTheEntriesUseTheLastEntry) {
  ExpectSttsLayout(9, {{2, 10}, {3, 20}});
}

TEST_F(AvifSampleTableLookupTest, NoSttsEntry) { ExpectSttsLayout(6, {}); }

TEST_F(AvifSampleTableLookupTest, SttsSampleCountsAddUpPastTwoToThe32) {
  // The sample counts add up to 2^32 + 2, so the sum must not wrap around to
  // select the last entry for frame 5.
  const std::vector<SttsEntry> stts = {{2, 10}, {0xFFFFFFFF, 20}, {1, 30}};
  const std::vector<Timing> expected = ReferenceTimings(stts, 8);
  EXPECT_EQ(expected[5].pts, 2u * 10 + 3u * 20);
  EXPECT_EQ(expected[5].duration, 20u);
  ExpectTimings(MakeSequence(original_, OneSamplePerChunk(8, stts)), expected);
}

TEST_F(AvifSampleTableLookupTest, SttsLargeDeltas) {
  // The timestamps of the first frames exceed 32 bits.
  ExpectSttsLayout(6, {{2, 0xFFFFFFFF}, {2, 0xFFFFFFFE}});
}

TEST_F(AvifSampleTableLookupTest, SeveralSttsBoxesContinueTheFirstOne) {
  SampleTable table = OneSamplePerChunk(9, {{2, 10}, {1, 15}});
  table.stts_boxes.push_back({{3, 20}});
  table.stts_boxes.push_back({{0, 99}, {3, 30}});
  ExpectTimings(
      MakeSequence(original_, table),
      ReferenceTimings({{2, 10}, {1, 15}, {3, 20}, {0, 99}, {3, 30}}, 9));
}

TEST_F(AvifSampleTableLookupTest, StscEntries) {
  SampleTable table;
  table.stts_boxes = {{{6, 1}}};
  table.stsc_boxes = {{{1, 2}, {3, 1}}};
  table.chunk_count = 4;
  table.sample_count = 6;
  ExpectTimings(MakeSequence(original_, table), ReferenceTimings({{6, 1}}, 6));
}

TEST_F(AvifSampleTableLookupTest, StscEntriesPastTheLastChunkAreIgnored) {
  SampleTable table;
  table.stts_boxes = {{{5, 1}}};
  table.stsc_boxes = {{{1, 1}, {2, 2}, {100, 7}, {101, 8}}};
  table.chunk_count = 3;
  table.sample_count = 5;
  ExpectTimings(MakeSequence(original_, table), ReferenceTimings({{5, 1}}, 5));
}

// The entries of the 'stsc' boxes of a track are searched as one table, so a
// second box cannot restart the chunk numbers.
void ExpectStscParseFailure(const std::vector<std::vector<StscEntry>>& boxes,
                            const Bytes& original) {
  SampleTable table;
  table.stts_boxes = {{{3, 1}}};
  table.stsc_boxes = boxes;
  table.chunk_count = 3;
  table.sample_count = 3;
  const Bytes avif = MakeSequence(original, table);
  ASSERT_FALSE(avif.empty());
  DecoderPtr decoder(avifDecoderCreate());
  ASSERT_NE(decoder, nullptr);
  ASSERT_EQ(avifDecoderSetIOMemory(decoder.get(), avif.data(), avif.size()),
            AVIF_RESULT_OK);
  EXPECT_EQ(avifDecoderParse(decoder.get()), AVIF_RESULT_BMFF_PARSE_FAILED);
}

TEST_F(AvifSampleTableLookupTest, StscBoxThatRestartsTheChunkNumbersFails) {
  ExpectStscParseFailure({{{1, 1}, {2, 1}}, {{1, 1}}}, original_);
}

TEST_F(AvifSampleTableLookupTest, StscBoxThatContinuesTheChunkNumbersFails) {
  ExpectStscParseFailure({{{1, 1}, {2, 2}}, {{3, 3}}}, original_);
}

TEST_F(AvifSampleTableLookupTest, StscMustBeginWithChunkOne) {
  ExpectStscParseFailure({{{2, 1}}}, original_);
}

//------------------------------------------------------------------------------
// These tests take milliseconds with a binary search. They take seconds or
// longer if every frame or chunk scans the sample table from its first entry.

TEST_F(AvifSampleTableLookupTest, ManySttsEntries) {
  constexpr uint32_t kFrameCount = 60000;
  std::vector<SttsEntry> stts;
  for (uint32_t i = 0; i < kFrameCount; ++i) {
    stts.push_back({1, 1 + (i % 2)});
  }
  ExpectSttsLayout(kFrameCount, stts);
}

TEST_F(AvifSampleTableLookupTest, ManyFramesInOneSttsEntry) {
  constexpr uint32_t kFrameCount = 200000;
  ExpectSttsLayout(kFrameCount, {{kFrameCount, 2}});
}

TEST_F(AvifSampleTableLookupTest, ManyStscEntries) {
  constexpr uint32_t kChunkCount = 50000;
  constexpr uint32_t kStscEntryCount = 1000000;
  SampleTable table;
  table.stts_boxes = {{{kChunkCount, 1}}};
  table.chunk_count = kChunkCount;
  table.sample_count = kChunkCount;
  std::vector<StscEntry> stsc;
  for (uint32_t i = 0; i < kStscEntryCount; ++i) stsc.push_back({i + 1, 1});
  table.stsc_boxes = {std::move(stsc)};
  ExpectTimings(MakeSequence(original_, table),
                ReferenceTimings({{kChunkCount, 1}}, kChunkCount));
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
