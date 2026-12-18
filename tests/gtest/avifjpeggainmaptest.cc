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
#include <string>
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

void AppendBE16(std::vector<uint8_t>& out, uint16_t v) {
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  out.push_back(static_cast<uint8_t>(v & 0xff));
}

void AppendBE32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  out.push_back(static_cast<uint8_t>(v & 0xff));
}

// Injects a JPEG APP segment right after the 2-byte SOI marker.
std::vector<uint8_t> InsertAppSegment(const std::vector<uint8_t>& jpeg,
                                      uint8_t marker,
                                      const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> out;
  out.reserve(jpeg.size() + 4 + payload.size());
  out.insert(out.end(), jpeg.begin(), jpeg.begin() + 2);
  out.push_back(0xFF);
  out.push_back(marker);
  AppendBE16(out, static_cast<uint16_t>(payload.size() + 2));
  out.insert(out.end(), payload.begin(), payload.end());
  out.insert(out.end(), jpeg.begin() + 2, jpeg.end());
  return out;
}

// Strips JFIF APP0 segments so a subsequent Adobe APP14 RGB marker determines
// the JPEG color space in libjpeg (JCS_RGB instead of JCS_YCbCr).
std::vector<uint8_t> StripApp0Segments(const std::vector<uint8_t>& jpeg) {
  std::vector<uint8_t> out;
  if (jpeg.size() < 2) return jpeg;
  out.push_back(jpeg[0]);
  out.push_back(jpeg[1]);
  size_t pos = 2;
  while (pos + 4 <= jpeg.size() && jpeg[pos] == 0xFF) {
    const uint8_t marker = jpeg[pos + 1];
    if (marker == 0xDA) {  // SOS: copy remaining entropy-coded data verbatim.
      out.insert(out.end(), jpeg.begin() + pos, jpeg.end());
      return out;
    }
    const uint16_t len =
        static_cast<uint16_t>((jpeg[pos + 2] << 8) | jpeg[pos + 3]);
    if (len < 2 || pos + 2 + len > jpeg.size()) break;
    if (marker != 0xE0) {
      out.insert(out.end(), jpeg.begin() + pos, jpeg.begin() + pos + 2 + len);
    }
    pos += 2 + len;
  }
  out.insert(out.end(), jpeg.begin() + pos, jpeg.end());
  return out;
}

std::vector<uint8_t> WriteTempJpegBytes(int width, int height,
                                        avifPixelFormat format,
                                        const std::string& xmp) {
  ImagePtr image =
      testutil::CreateImage(width, height, 8, format, AVIF_PLANES_YUV);
  if (!image) return {};
  testutil::FillImageGradient(image.get());
  if (!xmp.empty() &&
      avifImageSetMetadataXMP(image.get(),
                              reinterpret_cast<const uint8_t*>(xmp.data()),
                              xmp.size()) != AVIF_RESULT_OK) {
    return {};
  }
  const std::string path = testing::TempDir() + "avif_mpf_part_" +
                           std::to_string(width) + "x" +
                           std::to_string(height) + ".jpg";
  if (!avifJPEGWrite(path.c_str(), image.get(), 90,
                     AVIF_CHROMA_UPSAMPLING_AUTOMATIC)) {
    return {};
  }
  const testutil::AvifRwData raw = testutil::ReadFile(path);
  return std::vector<uint8_t>(raw.data, raw.data + raw.size);
}

std::vector<uint8_t> BuildMpfApp2Payload(uint32_t primary_size,
                                         uint32_t sec1_size,
                                         uint32_t sec1_rel_off,
                                         uint32_t sec2_size,
                                         uint32_t sec2_rel_off) {
  std::vector<uint8_t> mpf = {'M', 'P', 'F', '\0', 'M', 'M', 0x00, 0x2A};
  AppendBE32(mpf, 8);
  AppendBE16(mpf, 2);
  // Tag 45057 (NumberOfImages) = 3.
  AppendBE16(mpf, 45057);
  AppendBE16(mpf, 4);
  AppendBE32(mpf, 1);
  AppendBE32(mpf, 3);
  // Tag 45058 (MPEntry): 3 entries x 16 bytes = 48 bytes at offset 38.
  AppendBE16(mpf, 45058);
  AppendBE16(mpf, 7);
  AppendBE32(mpf, 48);
  AppendBE32(mpf, 38);
  AppendBE32(mpf, 0);
  // Entry 0 (primary), Entry 1, Entry 2.
  AppendBE32(mpf, 0x00030000);
  AppendBE32(mpf, primary_size);
  AppendBE32(mpf, 0);
  AppendBE32(mpf, 0);
  AppendBE32(mpf, 0x00000000);
  AppendBE32(mpf, sec1_size);
  AppendBE32(mpf, sec1_rel_off);
  AppendBE32(mpf, 0);
  AppendBE32(mpf, 0x00000000);
  AppendBE32(mpf, sec2_size);
  AppendBE32(mpf, sec2_rel_off);
  AppendBE32(mpf, 0);
  return mpf;
}

TEST(JpegTest, ReadMpfGainMapAfterSmallerNonGainMapEntry) {
  const std::string gm_xmp = R"(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
  <rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
    <rdf:Description xmlns:hdrgm="http://ns.adobe.com/hdr-gain-map/1.0/" hdrgm:Version="1.0"/>
  </rdf:RDF>
</x:xmpmeta>)";

  // Secondary 1: 16x2 YCbCr JPEG without gain map XMP (direct copy path).
  const std::vector<uint8_t> sec1 =
      WriteTempJpegBytes(16, 2, AVIF_PIXEL_FORMAT_YUV420, "");
  ASSERT_FALSE(sec1.empty());

  // Secondary 2: 16x16 JPEG tagged with Adobe APP14 color transform 0 (JCS_RGB)
  // and gain map XMP so it takes the RGB->YUV conversion fallback path.
  std::vector<uint8_t> sec2 =
      WriteTempJpegBytes(16, 16, AVIF_PIXEL_FORMAT_YUV444, gm_xmp);
  ASSERT_FALSE(sec2.empty());
  sec2 = StripApp0Segments(sec2);
  const std::vector<uint8_t> adobe_rgb = {'A',  'd',  'o',  'b',  'e',  0x00,
                                          0x64, 0x00, 0x00, 0x00, 0x00, 0x00};
  sec2 = InsertAppSegment(sec2, 0xEE, adobe_rgb);

  // Primary image with MPF APP2 pointing to sec1 and sec2.
  const std::vector<uint8_t> primary_base =
      WriteTempJpegBytes(16, 16, AVIF_PIXEL_FORMAT_YUV420, gm_xmp);
  ASSERT_FALSE(primary_base.empty());
  const std::vector<uint8_t> placeholder_mpf =
      BuildMpfApp2Payload(0, 0, 0, 0, 0);
  std::vector<uint8_t> primary =
      InsertAppSegment(primary_base, 0xE2, placeholder_mpf);

  // The MPF TIFF header starts right after SOI(2) + APP2(2) + len(2) +
  // "MPF\0"(4).
  constexpr uint32_t kMpfTagPos = 6;
  constexpr uint32_t kMpfSegmentOffset = kMpfTagPos + 4;
  const uint32_t sec1_abs = static_cast<uint32_t>(primary.size());
  const uint32_t sec2_abs = sec1_abs + static_cast<uint32_t>(sec1.size());
  const std::vector<uint8_t> real_mpf = BuildMpfApp2Payload(
      static_cast<uint32_t>(primary.size()), static_cast<uint32_t>(sec1.size()),
      sec1_abs - kMpfSegmentOffset, static_cast<uint32_t>(sec2.size()),
      sec2_abs - kMpfSegmentOffset);
  memcpy(primary.data() + kMpfTagPos, real_mpf.data(), real_mpf.size());

  std::vector<uint8_t> combined = primary;
  combined.insert(combined.end(), sec1.begin(), sec1.end());
  combined.insert(combined.end(), sec2.begin(), sec2.end());

  const std::string mpf_path = testing::TempDir() + "avif_mpf_stale_planes.jpg";
  {
    std::ofstream f(mpf_path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(combined.data()), combined.size());
  }

  ImagePtr image(avifImageCreateEmpty());
  ASSERT_NE(image, nullptr);
  ASSERT_TRUE(avifJPEGRead(
      mpf_path.c_str(), image.get(), AVIF_PIXEL_FORMAT_YUV444, 8,
      AVIF_CHROMA_DOWNSAMPLING_AUTOMATIC, /*ignoreColorProfile=*/AVIF_FALSE,
      /*ignoreExif=*/AVIF_FALSE, /*ignoreXMP=*/AVIF_FALSE,
      /*ignoreGainMap=*/AVIF_FALSE, AVIF_DEFAULT_IMAGE_SIZE_LIMIT));
  ASSERT_NE(image->gainMap, nullptr);
  ASSERT_NE(image->gainMap->image, nullptr);
  EXPECT_EQ(image->gainMap->image->width, 16u);
  EXPECT_EQ(image->gainMap->image->height, 16u);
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
