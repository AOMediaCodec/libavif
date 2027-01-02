// Copyright 2023 Google LLC
// SPDX-License-Identifier: BSD-2-Clause

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include <fstream>
#include <limits>
#include <memory>
#include <new>
#include <vector>

#include "avif/avif.h"
#include "avifjpeg.h"
#include "aviftest_helpers.h"
#include "gtest/gtest.h"

namespace avif {
namespace {

// Used to pass the data folder path to the GoogleTest suites.
const char* data_path = nullptr;

//------------------------------------------------------------------------------

void CheckGainMapMetadata(
    const avifGainMap& gm, std::array<double, 3> gain_map_min,
    std::array<double, 3> gain_map_max, std::array<double, 3> gain_map_gamma,
    std::array<double, 3> base_offset, std::array<double, 3> alternate_offset,
    double base_hdr_headroom, double alternate_hdr_headroom) {
  const double kEpsilon = 1e-8;

  EXPECT_NEAR(static_cast<double>(gm.gainMapMin[0].n) / gm.gainMapMin[0].d,
              gain_map_min[0], kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.gainMapMin[1].n) / gm.gainMapMin[1].d,
              gain_map_min[1], kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.gainMapMin[2].n) / gm.gainMapMin[2].d,
              gain_map_min[2], kEpsilon);

  EXPECT_NEAR(static_cast<double>(gm.gainMapMax[0].n) / gm.gainMapMax[0].d,
              gain_map_max[0], kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.gainMapMax[1].n) / gm.gainMapMax[1].d,
              gain_map_max[1], kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.gainMapMax[2].n) / gm.gainMapMax[2].d,
              gain_map_max[2], kEpsilon);

  EXPECT_NEAR(static_cast<double>(gm.gainMapGamma[0].n) / gm.gainMapGamma[0].d,
              gain_map_gamma[0], kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.gainMapGamma[1].n) / gm.gainMapGamma[1].d,
              gain_map_gamma[1], kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.gainMapGamma[2].n) / gm.gainMapGamma[2].d,
              gain_map_gamma[2], kEpsilon);

  EXPECT_NEAR(static_cast<double>(gm.baseOffset[0].n) / gm.baseOffset[0].d,
              base_offset[0], kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.baseOffset[1].n) / gm.baseOffset[1].d,
              base_offset[1], kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.baseOffset[2].n) / gm.baseOffset[2].d,
              base_offset[2], kEpsilon);

  EXPECT_NEAR(
      static_cast<double>(gm.alternateOffset[0].n) / gm.alternateOffset[0].d,
      alternate_offset[0], kEpsilon);
  EXPECT_NEAR(
      static_cast<double>(gm.alternateOffset[1].n) / gm.alternateOffset[1].d,
      alternate_offset[1], kEpsilon);
  EXPECT_NEAR(
      static_cast<double>(gm.alternateOffset[2].n) / gm.alternateOffset[2].d,
      alternate_offset[2], kEpsilon);

  EXPECT_NEAR(static_cast<double>(gm.baseHdrHeadroom.n) / gm.baseHdrHeadroom.d,
              base_hdr_headroom, kEpsilon);
  EXPECT_NEAR(static_cast<double>(gm.alternateHdrHeadroom.n) /
                  gm.alternateHdrHeadroom.d,
              alternate_hdr_headroom, kEpsilon);
}

TEST(JpegTest, ReadJpegWithGainMap) {
  for (const char* filename : {"paris_exif_xmp_gainmap_bigendian.jpg",
                               "paris_exif_xmp_gainmap_littleendian.jpg"}) {
    SCOPED_TRACE(filename);

    const ImagePtr image =
        testutil::ReadImage(data_path, filename, AVIF_PIXEL_FORMAT_YUV444, 8,
                            AVIF_CHROMA_DOWNSAMPLING_AUTOMATIC,
                            /*ignore_icc=*/false, /*ignore_exif=*/false,
                            /*ignore_xmp=*/true,
                            /*ignore_gain_map=*/false);
    ASSERT_NE(image, nullptr);
    ASSERT_NE(image->gainMap, nullptr);
    ASSERT_NE(image->gainMap->image, nullptr);
    EXPECT_EQ(image->gainMap->image->width, 512u);
    EXPECT_EQ(image->gainMap->image->height, 384u);
    // Since ignore_xmp is true, there should be no XMP, even if it had to
    // be read to parse the gain map.
    EXPECT_EQ(image->xmp.size, 0u);

    CheckGainMapMetadata(*image->gainMap,
                         /*gain_map_min=*/{0.0, 0.0, 0.0},
                         /*gain_map_max=*/{3.5, 3.6, 3.7},
                         /*gain_map_gamma=*/{1.0, 1.0, 1.0},
                         /*base_offset=*/{0.0, 0.0, 0.0},
                         /*alternate_offset=*/{0.0, 0.0, 0.0},
                         /*base_hdr_headroom=*/0.0,
                         /*alternate_hdr_headroom=*/3.5);
  }
}

TEST(JpegTest, ReadAppleJpegWithGainMap) {
  for (const std::string filename :
       {"apple_gainmap_v1.jpg", "apple_gainmap_v2.jpg",
        "apple_gainmap_v3.jpg"}) {
    SCOPED_TRACE(filename);

    const ImagePtr image = testutil::ReadImage(
        data_path, filename.c_str(), AVIF_PIXEL_FORMAT_YUV444, 8,
        AVIF_CHROMA_DOWNSAMPLING_AUTOMATIC,
        /*ignore_icc=*/false, /*ignore_exif=*/false,
        /*ignore_xmp=*/true,
        /*ignore_gain_map=*/false);
    ASSERT_NE(image, nullptr);
    ASSERT_NE(image->gainMap, nullptr);
    ASSERT_NE(image->gainMap->image, nullptr);
    EXPECT_EQ(image->gainMap->image->width, 192u);
    EXPECT_EQ(image->gainMap->image->height, 256u);
    // Since ignore_xmp is true, there should be no XMP, even if it had to
    // be read to parse the gain map.
    EXPECT_EQ(image->xmp.size, 0u);

    if (filename == "apple_gainmap_v3.jpg") {
      CheckGainMapMetadata(*image->gainMap,
                           /*gain_map_min=*/{-0.332520, -0.332520, -0.332520},
                           /*gain_map_max=*/{1.757545, 1.757545, 1.757545},
                           /*gain_map_gamma=*/{0.873047, 0.873047, 0.873047},
                           /*base_offset=*/{0.000010, 0.000010, 0.000010},
                           /*alternate_offset=*/{0.000010, 0.000010, 0.000010},
                           /*base_hdr_headroom=*/0.0,
                           /*alternate_hdr_headroom=*/1.757545);
    } else {
      const double headroom =
          filename == "apple_gainmap_v1.jpg" ? 3.0 : log2(4.532783);
      CheckGainMapMetadata(*image->gainMap,
                           /*gain_map_min=*/{0.0, 0.0, 0.0},
                           /*gain_map_max=*/{headroom, headroom, headroom},
                           /*gain_map_gamma=*/{1.0, 1.0, 1.0},
                           /*base_offset=*/{0.0, 0.0, 0.0},
                           /*alternate_offset=*/{0.0, 0.0, 0.0},
                           /*base_hdr_headroom=*/0.0,
                           /*alternate_hdr_headroom=*/headroom);
    }
  }
}

TEST(JpegTest, IgnoreGainMap) {
  const ImagePtr image = testutil::ReadImage(
      data_path, "paris_exif_xmp_gainmap_littleendian.jpg",
      AVIF_PIXEL_FORMAT_YUV444, 8, AVIF_CHROMA_DOWNSAMPLING_AUTOMATIC,
      /*ignore_icc=*/false, /*ignore_exif=*/false,
      /*ignore_xmp=*/false,
      /*ignore_gain_map=*/true);
  ASSERT_NE(image, nullptr);
  ASSERT_EQ(image->gainMap, nullptr);
  // Check there is xmp since ignore_xmp is false (just making sure that
  // ignore_gain_map=true has no impact on this).
  EXPECT_GT(image->xmp.size, 0u);
}

TEST(JpegTest, ParseXMP) {
  const std::string xmp = R"(
<?xpacket begin="" id="W5M0MpCehiHzreSzNTczkc9d"?>
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <foo:myelement> <!--  7.3 "Other XMP elements may appear around the rdf:RDF element." -->
    <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
      <rdf:Description xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/"
      hdrgm:Version="1.0"
      hdrgm:BaseRenditionIsHDR="True"
      hdrgm:OffsetSDR="0.046983"
      hdrgm:OffsetHDR="0.046983"
      hdrgm:HDRCapacityMin="0"
      hdrgm:HDRCapacityMax="3.9">
      <hdrgm:GainMapMin>
        <rdf:Seq>
        <rdf:li>0.025869</rdf:li>
        <rdf:li>0.075191</rdf:li>
        <rdf:li>0.142298</rdf:li>
        </rdf:Seq>
      </hdrgm:GainMapMin>
      <hdrgm:GainMapMax>
        <rdf:Seq>
        <rdf:li>3.527605</rdf:li>
        <rdf:li>2.830234</rdf:li>
        <!-- should work even with some whitespace -->
        <rdf:li>
          1.537243
        </rdf:li>
        </rdf:Seq>
      </hdrgm:GainMapMax>
      <hdrgm:Gamma>
        <rdf:Seq>
        <rdf:li>0.506828</rdf:li>
        <rdf:li>0.590032</rdf:li>
        <rdf:li>1.517708</rdf:li>
        </rdf:Seq>
      </hdrgm:Gamma>
      </rdf:Description>
    </rdf:RDF>
  </foo:myelement>
</x:xmpmeta>
<?xpacket end="w"?>
  )";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  ASSERT_TRUE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                      gain_map.get(), &is_avif_gain_map));

  CheckGainMapMetadata(*gain_map,
                       /*gain_map_min=*/{0.025869, 0.075191, 0.142298},
                       /*gain_map_max=*/{3.527605, 2.830234, 1.537243},
                       /*gain_map_gamma=*/{0.506828, 0.590032, 1.517708},
                       /*base_offset=*/{0.046983, 0.046983, 0.046983},
                       /*alternate_offset=*/{0.046983, 0.046983, 0.046983},
                       /*base_hdr_headroom=*/3.9,
                       /*alternate_hdr_headroom=*/0.0);
}

TEST(JpegTest, ParseXMPAllDefaultValues) {
  const std::string xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about="stuff"
      xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/" hdrgm:Version="1.0">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>
<?xpacket end="w"?>)";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  ASSERT_TRUE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                      gain_map.get(), &is_avif_gain_map));

  CheckGainMapMetadata(
      *gain_map,
      /*gain_map_min=*/{0.0, 0.0, 0.0},
      /*gain_map_max=*/{1.0, 1.0, 1.0},
      /*gain_map_gamma=*/{1.0, 1.0, 1.0},
      /*base_offset=*/{1.0 / 64.0, 1.0 / 64.0, 1.0 / 64.0},
      /*alternate_offset=*/{1.0 / 64.0, 1.0 / 64.0, 1.0 / 64.0},
      /*base_hdr_headroom=*/0.0,
      /*alternate_hdr_headroom=*/1.0);
}

TEST(JpegTest, ExtendedXmp) {
  const std::string xmp = R"(
<?xpacket begin="" id="W5M0MpCehiHzreSzNTczkc9d"?>
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about="stuff" xmlns:xmpNote="http://ns.adobe.com/xmp/note/"
        xmpNote:HasExtendedXMP="F280A6636D6DC3D306B925078C2924D3">
      <stuff></stuff>
    </rdf:Description>
    <rdf:Description rdf:about="stuff"
      xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/" hdrgm:Version="1.0"
      hdrgm:BaseRenditionIsHDR="False"
      hdrgm:HDRCapacityMin="0"
      hdrgm:HDRCapacityMax="3.9">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>
  )";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  ASSERT_TRUE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                      gain_map.get(), &is_avif_gain_map));

  // Note that this test passes because the gain map metadata is in the primary
  // XMP. If it was in the extended part, we wouldn't detect it (but probably
  // should).
  CheckGainMapMetadata(
      *gain_map,
      /*gain_map_min=*/{0.0, 0.0, 0.0},
      /*gain_map_max=*/{1.0, 1.0, 1.0},
      /*gain_map_gamma=*/{1.0, 1.0, 1.0},
      /*base_offset=*/{1.0 / 64.0, 1.0 / 64.0, 1.0 / 64.0},
      /*alternate_offset=*/{1.0 / 64.0, 1.0 / 64.0, 1.0 / 64.0},
      /*base_hdr_headroom=*/0.0,
      /*alternate_hdr_headroom=*/3.9);
}

TEST(JpegTest, InvalidNumberOfValues) {
  const std::string xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/"
    hdrgm:Version="1.0"
    hdrgm:BaseRenditionIsHDR="False"
    hdrgm:OffsetSDR="0.046983"
    hdrgm:OffsetHDR="0.046983"
    hdrgm:HDRCapacityMin="0"
    hdrgm:HDRCapacityMax="3.9">
    <hdrgm:GainMapMin>
      <rdf:Seq><!--invalid! only two values-->
      <rdf:li>0.023869</rdf:li>
      <rdf:li>0.075191</rdf:li>
      </rdf:Seq>
    </hdrgm:GainMapMin>
  </rdf:RDF>
</x:xmpmeta>
  )";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  EXPECT_FALSE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                       gain_map.get(), &is_avif_gain_map));
}

TEST(JpegTest, ParseXMPAppleToneMap) {
  // Metadata matching modern iPhone photos with gain maps (e.g. iPhone photo
  // from https://github.com/AOMediaCodec/libavif/issues/3440).
  // These contain both Adobe Gain Map XMP metadata (with Version="1",
  // BaseHeadroom, AlternateHeadroom, BaseRenditionIsHDR="0", and negative
  // GainMapMin) as well as Apple HDRGainMap metadata. Note that Apple uses the
  // namespace prefix HDRToneMap rather than hdrgm and writes properties as
  // child elements.
  const std::string xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about=""
          xmlns:apdi="http://ns.apple.com/pixeldatainfo/1.0/"
          xmlns:HDRToneMap="http://ns.adobe.com/hdr-gain-map/1.0/"
          xmlns:HDRGainMap="http://ns.apple.com/HDRGainMap/1.0/">
       <apdi:NativeFormat>1278226488</apdi:NativeFormat>
       <apdi:AuxiliaryImageType>urn:com:apple:photo:2020:aux:hdrgainmap</apdi:AuxiliaryImageType>
       <apdi:StoredFormat>1278226488</apdi:StoredFormat>
       <HDRToneMap:Version>1</HDRToneMap:Version>
       <HDRToneMap:GainMapMax>1.757545</HDRToneMap:GainMapMax>
       <HDRToneMap:OffsetHDR>0.000010</HDRToneMap:OffsetHDR>
       <HDRToneMap:Gamma>0.873047</HDRToneMap:Gamma>
       <HDRToneMap:OffsetSDR>0.000010</HDRToneMap:OffsetSDR>
       <HDRToneMap:BaseRenditionIsHDR>0</HDRToneMap:BaseRenditionIsHDR>
       <HDRToneMap:BaseHeadroom>0.000000</HDRToneMap:BaseHeadroom>
       <HDRToneMap:AlternateHeadroom>1.757545</HDRToneMap:AlternateHeadroom>
       <HDRToneMap:GainMapMin>-0.332520</HDRToneMap:GainMapMin>
       <HDRGainMap:HDRGainMapVersion>131072</HDRGainMap:HDRGainMapVersion>
       <HDRGainMap:HDRGainMapHeadroom>3.381224</HDRGainMap:HDRGainMapHeadroom>
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>
  )";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_apple_gain_map = AVIF_TRUE;
  ASSERT_TRUE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                      gain_map.get(), &is_apple_gain_map));

  // The Adobe gain map metadata should take precedence over the legacy Apple
  // metadata.
  EXPECT_FALSE(is_apple_gain_map);

  CheckGainMapMetadata(*gain_map,
                       /*gain_map_min=*/{-0.332520, -0.332520, -0.332520},
                       /*gain_map_max=*/{1.757545, 1.757545, 1.757545},
                       /*gain_map_gamma=*/{0.873047, 0.873047, 0.873047},
                       /*base_offset=*/{0.000010, 0.000010, 0.000010},
                       /*alternate_offset=*/{0.000010, 0.000010, 0.000010},
                       /*base_hdr_headroom=*/0.0,
                       /*alternate_hdr_headroom=*/1.757545);
}

TEST(JpegTest, ParseXMPChildElements) {
  // Test gain map properties specified as child elements instead of attributes,
  // and BaseRenditionIsHDR="1".
  // Because BaseHeadroom and AlternateHeadroom already specify the headroom of
  // the base and alternate renditions, they should NOT be swapped when
  // BaseRenditionIsHDR="1". However, OffsetSDR and OffsetHDR should still be
  // swapped.
  const std::string xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/">
      <hdrgm:Version>1</hdrgm:Version>
      <hdrgm:BaseHeadroom>2.5</hdrgm:BaseHeadroom>
      <hdrgm:AlternateHeadroom>0.5</hdrgm:AlternateHeadroom>
      <hdrgm:GainMapMin>-0.2</hdrgm:GainMapMin>
      <hdrgm:GainMapMax>2.0</hdrgm:GainMapMax>
      <hdrgm:Gamma>0.9</hdrgm:Gamma>
      <hdrgm:OffsetSDR>0.02</hdrgm:OffsetSDR>
      <hdrgm:OffsetHDR>0.04</hdrgm:OffsetHDR>
      <hdrgm:BaseRenditionIsHDR>1</hdrgm:BaseRenditionIsHDR>
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>
  )";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_apple_gain_map = AVIF_TRUE;
  ASSERT_TRUE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                      gain_map.get(), &is_apple_gain_map));
  EXPECT_FALSE(is_apple_gain_map);

  CheckGainMapMetadata(*gain_map,
                       /*gain_map_min=*/{-0.2, -0.2, -0.2},
                       /*gain_map_max=*/{2.0, 2.0, 2.0},
                       /*gain_map_gamma=*/{0.9, 0.9, 0.9},
                       /*base_offset=*/{0.04, 0.04, 0.04},
                       /*alternate_offset=*/{0.02, 0.02, 0.02},
                       /*base_hdr_headroom=*/2.5,
                       /*alternate_hdr_headroom=*/0.5);
}

TEST(JpegTest, WrongVersion) {
  const std::string xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about=""
      xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/" hdrgm:Version="2.0">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>
  )";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  EXPECT_FALSE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                       gain_map.get(), &is_avif_gain_map));
}

TEST(JpegTest, VersionVariations) {
  auto test_version = [](const char* version_str) {
    const std::string xmp = std::string(R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about=""
      xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/" hdrgm:Version=")") +
                            version_str + R"(">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>
    )";
    GainMapPtr gain_map(avifGainMapCreate());
    avifBool is_apple_gain_map;
    return avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                   gain_map.get(), &is_apple_gain_map);
  };

  EXPECT_TRUE(test_version("1"));
  EXPECT_TRUE(test_version("1.0"));
  EXPECT_TRUE(test_version("1.1"));
  EXPECT_FALSE(test_version("10"));
  EXPECT_FALSE(test_version("10.0"));
  EXPECT_FALSE(test_version("2.0"));
  EXPECT_FALSE(test_version("1."));
  EXPECT_FALSE(test_version("1.abc"));
  EXPECT_FALSE(test_version(""));
}

TEST(JpegTest, InvalidXMP) {
  const std::string xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
    <rdf:Description rdf:about=""
      xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/" hdrgm:Version="2.0">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>
  )";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  EXPECT_FALSE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                       gain_map.get(), &is_avif_gain_map));
}

TEST(JpegTest, EmptyXMP) {
  const std::string xmp = "";
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  EXPECT_FALSE(avifJPEGParseGainMapXMP((const uint8_t*)xmp.data(), xmp.size(),
                                       gain_map.get(), &is_avif_gain_map));
}

TEST(JpegTest, TooLargeXMPFake) {
  const uint8_t xmp = 0;
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  EXPECT_FALSE(avifJPEGParseGainMapXMP(
      &xmp, static_cast<size_t>(std::numeric_limits<int>::max()) + 1,
      gain_map.get(), &is_avif_gain_map));
}

// This test requires a 64-bit size_t type.
#if SIZE_MAX > UINT_MAX
TEST(JpegTest, TooLargeXMP) {
  const std::string xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about="stuff"
      xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/" hdrgm:Version="1.0">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>
<?xpacket end="w"?>)";
  // When xmp_size is cast to int, it is equal to xmp.size().
  const size_t xmp_size = size_t{UINT_MAX} + 1 + xmp.size();
  std::unique_ptr<uint8_t[]> xmp_data(new (std::nothrow) uint8_t[xmp_size]);
  if (!xmp_data) {
    GTEST_SKIP() << "Allocation of " << xmp_size << " bytes failed";
  }
  memcpy(xmp_data.get(), xmp.data(), xmp.size());
  // Add junk after the xmp string.
  memset(xmp_data.get() + xmp.size(), 'a', xmp_size - xmp.size());
  GainMapPtr gain_map(avifGainMapCreate());
  avifBool is_avif_gain_map;
  EXPECT_FALSE(avifJPEGParseGainMapXMP(xmp_data.get(), xmp_size, gain_map.get(),
                                       &is_avif_gain_map));
}
#endif  // SIZE_MAX > UINT_MAX

TEST(JpegTest, ExifAppleHeadroomWithPrefix) {
  // Synthetic big-endian TIFF containing IFD0 -> ExifOffset -> Apple MakerNotes
  // with tag 33 = 2/1 and tag 48 = 0/1 (expected headroom = 3.0).
  const std::vector<uint8_t> kTiffPayload = {
      // TIFF header (offset 0..7)
      'M',
      'M',
      0,
      42,
      0,
      0,
      0,
      8,
      // IFD0 at offset 8 (18 bytes)
      0,
      1,  // fieldCount = 1
      0x87,
      0x69,
      0,
      4,
      0,
      0,
      0,
      1,
      0,
      0,
      0,
      26,  // ExifOffset -> 26
      0,
      0,
      0,
      0,  // nextIfd = 0
      // Exif IFD at offset 26 (18 bytes)
      0,
      1,  // fieldCount = 1
      0x92,
      0x7c,
      0,
      7,
      0,
      0,
      0,
      60,
      0,
      0,
      0,
      44,  // MakerNotes -> 44
      0,
      0,
      0,
      0,  // nextIfd = 0
      // Apple MakerNotes header at offset 44 (14 bytes)
      'A',
      'p',
      'p',
      'l',
      'e',
      ' ',
      'i',
      'O',
      'S',
      0,
      0,
      1,
      'M',
      'M',
      // MakerNotes IFD at offset 58 (30 bytes)
      0,
      2,  // fieldCount = 2
      0,
      33,
      0,
      10,
      0,
      0,
      0,
      1,
      0,
      0,
      0,
      44,  // tag 33 -> base 44 + 44 = 88
      0,
      48,
      0,
      10,
      0,
      0,
      0,
      1,
      0,
      0,
      0,
      52,  // tag 48 -> base 44 + 52 = 96
      0,
      0,
      0,
      0,  // nextIfd = 0
      // Tag 33 SRATIONAL at offset 88: 2 / 1
      0,
      0,
      0,
      2,
      0,
      0,
      0,
      1,
      // Tag 48 SRATIONAL at offset 96: 0 / 1
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      1,
  };

  double headroom = 0.0;
  const avifROData raw_exif = {kTiffPayload.data(), kTiffPayload.size()};
  ASSERT_TRUE(avifGetExifAppleHeadroom(&raw_exif, &headroom));
  EXPECT_DOUBLE_EQ(headroom, 3.0);

  // Prepending "Exif\0\0" shifts TIFF header to offset 6; all TIFF offsets
  // remain relative to the TIFF header and must still decode identically.
  std::vector<uint8_t> prefixed_exif = {'E', 'x', 'i', 'f', 0, 0};
  prefixed_exif.insert(prefixed_exif.end(), kTiffPayload.begin(),
                       kTiffPayload.end());
  const avifROData prefixed_ro = {prefixed_exif.data(), prefixed_exif.size()};
  headroom = 0.0;
  ASSERT_TRUE(avifGetExifAppleHeadroom(&prefixed_ro, &headroom));
  EXPECT_DOUBLE_EQ(headroom, 3.0);
}

TEST(JpegTest, ExifAppleHeadroomNegativeDenominatorAndChainedIfd) {
  // Negative SRATIONAL denominator: tag 33 = -2 / -1 = +2.0, tag 48 = 0 / 1.
  // Reading denominator as uint32_t gave -2 / 4294967295 (< 1.0 -> headroom
  // 1.8) instead of +2.0 (>= 1.0 -> headroom 3.0).
  const std::vector<uint8_t> kNegDenomPayload = {
      'M',  'M',  0,    42,   0,    0,   0,   8,   0,   1,   0x87, 0x69, 0,
      4,    0,    0,    0,    1,    0,   0,   0,   26,  0,   0,    0,    0,
      0,    1,    0x92, 0x7c, 0,    7,   0,   0,   0,   60,  0,    0,    0,
      44,   0,    0,    0,    0,    'A', 'p', 'p', 'l', 'e', ' ',  'i',  'O',
      'S',  0,    0,    1,    'M',  'M', 0,   2,   0,   33,  0,    10,   0,
      0,    0,    1,    0,    0,    0,   44,  0,   48,  0,   10,   0,    0,
      0,    1,    0,    0,    0,    52,  0,   0,   0,   0,   0xFF, 0xFF, 0xFF,
      0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0,   0,   0,   0,   0,   0,    0,    1,
  };
  double headroom = 0.0;
  const avifROData neg_denom = {kNegDenomPayload.data(),
                                kNegDenomPayload.size()};
  ASSERT_TRUE(avifGetExifAppleHeadroom(&neg_denom, &headroom));
  EXPECT_DOUBLE_EQ(headroom, 3.0);

  // Chained IFD inside Apple MakerNotes: IFD0 -> MakerNotes base at 26 ->
  // MakerNotes IFD #1 at offset 40 (0 fields, nextIfd = 46) -> MakerNotes IFD
  // #2 at offset 46 with tag 33 = 2/1 at base+50 (76) and tag 48 = 0/1 at
  // base+58 (84).
  const std::vector<uint8_t> kChainedMakerNotes = {
      'M', 'M', 0,   42, 0, 0,  0,   8,   0, 1, 0x92, 0x7c, 0,   7,   0,   0,
      0,   68,  0,   0,  0, 26, 0,   0,   0, 0, 'A',  'p',  'p', 'l', 'e', ' ',
      'i', 'O', 'S', 0,  0, 1,  'M', 'M', 0, 0, 0,    0,    0,   46,  0,   2,
      0,   33,  0,   10, 0, 0,  0,   1,   0, 0, 0,    50,   0,   48,  0,   10,
      0,   0,   0,   1,  0, 0,  0,   58,  0, 0, 0,    0,    0,   0,   0,   2,
      0,   0,   0,   1,  0, 0,  0,   0,   0, 0, 0,    1,
  };
  headroom = 0.0;
  const avifROData chained_ro = {kChainedMakerNotes.data(),
                                 kChainedMakerNotes.size()};
  ASSERT_TRUE(avifGetExifAppleHeadroom(&chained_ro, &headroom));
  EXPECT_DOUBLE_EQ(headroom, 3.0);
}

TEST(JpegTest, ExifAppleHeadroomMalformedAndBoundaryOffsets) {
  double headroom = 0.0;
  EXPECT_FALSE(avifGetExifAppleHeadroom(nullptr, &headroom));
  const avifROData empty = {nullptr, 0};
  EXPECT_FALSE(avifGetExifAppleHeadroom(&empty, nullptr));
  EXPECT_FALSE(avifGetExifAppleHeadroom(&empty, &headroom));

  // Out-of-bounds IFD0 offset.
  const uint8_t kBadIfdOffset[] = {'M', 'M', 0, 42, 0xFF, 0xFF, 0xFF, 0xFF};
  const avifROData bad_ifd = {kBadIfdOffset, sizeof(kBadIfdOffset)};
  EXPECT_FALSE(avifGetExifAppleHeadroom(&bad_ifd, &headroom));

  // Apple MakerNotes tag 33 with denominator == 0 must be rejected cleanly.
  const std::vector<uint8_t> kZeroDenom = {
      'M',  'M',  0,   42,  0,   0,   0,   8,   0,   1,   0x87, 0x69, 0, 4,
      0,    0,    0,   1,   0,   0,   0,   26,  0,   0,   0,    0,    0, 1,
      0x92, 0x7c, 0,   7,   0,   0,   0,   48,  0,   0,   0,    44,   0, 0,
      0,    0,    'A', 'p', 'p', 'l', 'e', ' ', 'i', 'O', 'S',  0,    0, 1,
      'M',  'M',  0,   1,   0,   33,  0,   10,  0,   0,   0,    1,    0, 0,
      0,    32,   0,   0,   0,   0,   0,   0,   0,   1,   0,    0,    0, 0,
  };
  const avifROData zero_denom = {kZeroDenom.data(), kZeroDenom.size()};
  EXPECT_FALSE(avifGetExifAppleHeadroom(&zero_denom, &headroom));

  // Apple MakerNotes tag 33 with tagData = UINT32_MAX (out-of-bounds).
  std::vector<uint8_t> oob_tag_data = kZeroDenom;
  oob_tag_data[68] = 0xFF;
  oob_tag_data[69] = 0xFF;
  oob_tag_data[70] = 0xFF;
  oob_tag_data[71] = 0xFF;
  const avifROData oob_ro = {oob_tag_data.data(), oob_tag_data.size()};
  EXPECT_FALSE(avifGetExifAppleHeadroom(&oob_ro, &headroom));
}

TEST(JpegTest, ParseXMPNonFiniteValues) {
  for (const char* bad_val : {"nan", "NaN", "inf", "-inf", "Infinity"}) {
    const std::string iso_xmp = std::string(R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about=""
      xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/"
      hdrgm:Version="1.0"
      hdrgm:GainMapMax=")") + bad_val +
                                R"(">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>)";
    GainMapPtr gain_map(avifGainMapCreate());
    avifBool is_apple_gain_map = AVIF_FALSE;
    EXPECT_FALSE(avifJPEGParseGainMapXMP(
        reinterpret_cast<const uint8_t*>(iso_xmp.data()), iso_xmp.size(),
        gain_map.get(), &is_apple_gain_map))
        << "Accepted non-finite ISO gain map value: " << bad_val;

    const std::string apple_xmp = std::string(R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about=""
      xmlns:HDRGainMap="http://ns.apple.com/HDRGainMap/1.0/"
      HDRGainMap:HDRGainMapVersion="131072"
      HDRGainMap:HDRGainMapHeadroom=")") +
                                  bad_val + R"(">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>)";
    EXPECT_FALSE(avifJPEGParseGainMapXMP(
        reinterpret_cast<const uint8_t*>(apple_xmp.data()), apple_xmp.size(),
        gain_map.get(), &is_apple_gain_map))
        << "Accepted non-finite Apple gain map value: " << bad_val;
  }
}

TEST(JpegTest, MalformedMpfSegmentOffsets) {
  // Write a tiny valid baseline JPEG whose primary image carries gain-map XMP,
  // then inject an APP2 MPF segment immediately after SOI (mpfSegmentOffset =
  // 10) with MPEntry 1 imageDataOffset = (uint32_t)(0 - 10) = 0xFFFFFFF6.
  // With unchecked uint32_t addition, imageDataOffset + mpfSegmentOffset wraps
  // to 0 and mis-decodes the primary JPEG as its own gain map.
  ImagePtr src =
      testutil::CreateImage(/*width=*/4, /*height=*/4, /*depth=*/8,
                            AVIF_PIXEL_FORMAT_YUV444, AVIF_PLANES_YUV);
  ASSERT_NE(src, nullptr);
  testutil::FillImagePlain(src.get(),
                           std::array<uint32_t, 4>{128, 128, 128, 255}.data());
  const std::string gain_map_xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description rdf:about=""
      xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/"
      hdrgm:Version="1.0">
    </rdf:Description>
  </rdf:RDF>
</x:xmpmeta>)";
  ASSERT_EQ(
      avifImageSetMetadataXMP(
          src.get(), reinterpret_cast<const uint8_t*>(gain_map_xmp.data()),
          gain_map_xmp.size()),
      AVIF_RESULT_OK);

  const std::string base_path = testing::TempDir() + "mpf_base.jpg";
  ASSERT_TRUE(avifJPEGWrite(base_path.c_str(), src.get(), /*jpegQuality=*/90,
                            AVIF_CHROMA_UPSAMPLING_AUTOMATIC));

  std::ifstream in(base_path, std::ios::binary);
  ASSERT_TRUE(in.good());
  const std::vector<uint8_t> base_bytes((std::istreambuf_iterator<char>(in)),
                                        std::istreambuf_iterator<char>());
  ASSERT_GE(base_bytes.size(), 2u);
  ASSERT_EQ(base_bytes[0], 0xFFu);
  ASSERT_EQ(base_bytes[1], 0xD8u);

  // Build an APP2 MPF segment immediately after SOI so mpfSegmentOffset = 10
  // (2 SOI + 2 APP2 + 2 length + 4 "MPF\0"). MPEntry 1 uses
  // imageDataOffset = 0xFFFFFFF6 so uint32_t(10 + 0xFFFFFFF6) == 0.
  const std::vector<uint8_t> mpf_payload = {
      'M',  'P',  'F',  0,    'M', 'M', 0,  42, 0, 0,   0,   8,   0,
      3,    0xB0, 0x00, 0,    7,   0,   0,  0,  4, '0', '1', '0', '0',
      0xB0, 0x01, 0,    4,    0,   0,   0,  1,  0, 0,   0,   2,   0xB0,
      0x02, 0,    7,    0,    0,   0,   32, 0,  0, 0,   50,  0,   0,
      0,    0,    0,    0,    0,   0,   0,  0,  0, 100, 0,   0,   0,
      0,    0,    0,    0,    0,   0,   0,  0,  0, 0,   0,   0,   100,
      0xFF, 0xFF, 0xFF, 0xF6, 0,   0,   0,  0,
  };
  const uint16_t seg_len = static_cast<uint16_t>(mpf_payload.size() + 2);

  std::vector<uint8_t> patched;
  patched.push_back(0xFF);
  patched.push_back(0xD8);
  patched.push_back(0xFF);
  patched.push_back(0xE2);  // APP2
  patched.push_back(static_cast<uint8_t>(seg_len >> 8));
  patched.push_back(static_cast<uint8_t>(seg_len & 0xFF));
  patched.insert(patched.end(), mpf_payload.begin(), mpf_payload.end());
  patched.insert(patched.end(), base_bytes.begin() + 2, base_bytes.end());

  const std::string bad_mpf_path = testing::TempDir() + "mpf_overflow.jpg";
  std::ofstream out(bad_mpf_path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(patched.data()),
            static_cast<std::streamsize>(patched.size()));
  out.close();

  // Base image must decode cleanly and NOT wrap around to attach itself as a
  // gain map.
  ImagePtr decoded(avifImageCreateEmpty());
  ASSERT_NE(decoded, nullptr);
  EXPECT_TRUE(avifJPEGRead(
      bad_mpf_path.c_str(), decoded.get(), AVIF_PIXEL_FORMAT_YUV444, 8,
      AVIF_CHROMA_DOWNSAMPLING_AUTOMATIC, /*ignoreColorProfile=*/AVIF_TRUE,
      /*ignoreExif=*/AVIF_TRUE, /*ignoreXMP=*/AVIF_FALSE,
      /*ignoreGainMap=*/AVIF_FALSE, AVIF_DEFAULT_IMAGE_SIZE_LIMIT));
  EXPECT_EQ(decoded->gainMap, nullptr);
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
