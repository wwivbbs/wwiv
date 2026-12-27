/**************************************************************************/
/*                                                                        */
/*                              WWIV Version 5.x                          */
/*             Copyright (C)2016-2022, WWIV Software Services             */
/*                                                                        */
/*    Licensed  under the  Apache License, Version  2.0 (the "License");  */
/*    you may not use this  file  except in compliance with the License.  */
/*    You may obtain a copy of the License at                             */
/*                                                                        */
/*                http://www.apache.org/licenses/LICENSE-2.0              */
/*                                                                        */
/*    Unless  required  by  applicable  law  or agreed to  in  writing,   */
/*    software  distributed  under  the  License  is  distributed on an   */
/*    "AS IS"  BASIS, WITHOUT  WARRANTIES  OR  CONDITIONS OF ANY  KIND,   */
/*    either  express  or implied.  See  the  License for  the specific   */
/*    language governing permissions and limitations under the License.   */
/*                                                                        */
/**************************************************************************/
#include "gtest/gtest.h"
#include "gmock/gmock.h"

#include "core/stl.h"
#include "core/strings.h"
#include "core/test/file_helper.h"
#include "sdk/fido/nodelist.h"
#include <type_traits>

using namespace wwiv::sdk;
using namespace wwiv::stl;
using namespace wwiv::strings;
using namespace wwiv::sdk::fido;

static const char raw[] = R"(
;
Zone,1,North_America,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM,XX,H16,V32b,V42b,V34,V32T,X2C,INA:filegate.net,IBN,IBN:24555,IFT,ITN
,20,The_North_American_Backbone,Zone_1,Sysop_Name1_20,-Unpublished-,300,CM,MO,XX,INA:the-estar.com,IBN
;
Region,10,Calif-Nevada,Aptos_CA,Sysop_Name10,-Unpublished-,300,CM,XX,INA:realitycheckbbs.org,IBN,IFC
,1,Region_10_Echomail_Coordinator_Calif_Nevada,Aptos_CA,Sysop_Name10_1,-Unpublished-,300,CM,XX,INA:realitycheckbbs.org,IBN,IFC
;
;
Host,109,National_Capital_Area_Net_109,Washington_DC,Frank_Reid,1-757-481-6611,9600,CM,XA,V32b,V42b,V34,IBN:bbsdoors.com
,41,Internet_Email_Gateway,Wheaton_MD,Andrew_Miller,1-301-949-5764,9600,CM,XR,V32b,V42
,42,Usenet_News_Gateway,Wheaton_MD,Andrew_Miller,1-301-949-5764,9600,CM,XR,V32b,V42
,201,bbs.cyberchatnet.com,Vienna_VA,Phillip_Taylor,-Unpublished-,9600,CM,INA:bbs.cyberchatnet.com,IBN,IFC
,202,bbs.cyberchatnet.com,Vienna_VA,Phillip_Taylor,1-703-310-7439,9600,XR,V32b,V42
Pvt,264,www.TheLitterBox.org,Bluemont_VA,Tony_Campbell,-Unpublished-,300,IP
,432,The_Idea_Link,Wheaton_MD,Andrew_Miller,1-301-949-5764,9600,CM,XR,V32b,V42
Hub,500,Greater_PG_Co_Lcl_Hub,Laurel,Frank_Reid,1-757-481-6611,9600,CM,XA,V32b,V42b,V34
Pvt,560,The_Play_Pen,Upper_Marlboro_MD,Jeffrey_Estevez,-Unpublished-,300,IP
,567,www.bbsdoors.com,Laurel_MD,Frank_Reid,-Unpublished-,300,CM,IBN:bbsdoors.com
,568,Eagle's_Dare,Upper_Marlboro_MD,Frank_Reid,1-757-481-6611,9600,CM,XA,V32b,V42b,V34
,909,Lincoln_Legacy,Leesburg_VA,John_Covici,1-703-777-8383,9600,CM,HST,V42B,V32B
;
;
Host,102,SoCalNet,Aptos_CA,Sysop_Name102,-Unpublished-,300,CM,XX,INA:realitycheckbbs.org,IBN,IFC
,501,iNK_tWO,Covina_CA,Sysop_Name102_501,-Unpublished-,300,CM,XA,INA:bbs.inktwo.com,IBN
Down,943,Mysteria,Sierra_Madre_CA,Sysop_Name102_943,1-626-555-51212,9600,CM,XA,H16,V32b,V42b,V34,VFC,INA:mysteria.com,IBN
;
Host,123,South_Carogawgabama_Net,Spartanburg_SC,Sysop_Name123,-Unpublished-,300,CM,MO,INA:the-estar.com,IBN
,5,Hard_Drive_Cafe,Montgomery_AL,Sysop_Name123_5,-Unpublished-,300,CM,INA:irex.hdcbbs.com,ibn
Pvt,789,The_Eastern_Star_Fidonet_Via_Newsreader,Spartanburg_SC,Sysop_Name123_789,-Unpublished-,300
;
;
Host,261,Maryland_Central_Net,NC,Sysop_Name261,-Unpublished-,300,CM,XX,INA:bbs.weather-station.org,IBN:24555
,1,Weather_Station_Hub,Bel_Air_MD,Sysop_Name261_1,-Unpublished-,300,CM,XX,INA:bbs.weather-station.org,IBN:24555
,1300,Weather_Station_BBS_(Mystic),Bel_Air_MD,Sysop_Name261_1300,-Unpublished-,300,CM,XX,INA:bbs.weather-station.org,IBN:24557
;
;
;
Zone,42,Mars,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM,XX,H16,V32b,V42b,V34,V32T,X2C,INA:filegate.net,IBN,IBN:24555,IFT,ITN
,20,The_Martian_Backbone,Zone_1,Sysop_Name1_20,-Unpublished-,300,CM,MO,XX,INA:the-estar.com,IBN
;
Region,21,Mars_Station,Station_1,Sysop_Name10,-Unpublished-,300,CM,XX,INA:elonsbbs.example.org,IBN,IFC
,1,Region_10_Echomail_Coordinator_Mars_Station,Mars_Station,Sysop_Name10_1,-Unpublished-,300,CM,XX,INA:elonsbbs.example.org,IBN,IFC
;
Host,123,Elons_BBS,Mars_Station,Sysop_Name123,-Unpublished-,300,CM,MO,INA:elonsbbs.example.org,IBN
;
;
)";

TEST(NodelistTest, Basic) {
  const auto e = NodelistEntry::ParseDataLine(
      ",1,system_name,location,sysop_name,phone_number,baud_rate,CM,INA:host:port");
  ASSERT_TRUE(e);
  EXPECT_EQ(e->name(), "system name");
}

TEST(NodelistTest, Zone) {
  const auto e = NodelistEntry::ParseDataLine(
      "Zone,1,system_name,location,sysop_name,phone_number,baud_rate,CM,INA:host:port");
  ASSERT_TRUE(e);
  EXPECT_EQ(e->keyword(), NodelistKeyword::zone);
}

TEST(NodelistTest, Smoke) {
  const auto lines = SplitString(raw, "\n");
  Nodelist nl(lines, "");
  ASSERT_TRUE(nl);

  const auto n1_261_1 = nl.entry(1, 261, 1);
  ASSERT_TRUE(n1_261_1 != nullptr);
  EXPECT_EQ("Weather Station Hub", n1_261_1->name());
  EXPECT_EQ("Sysop Name261 1", n1_261_1->sysop_name());
  EXPECT_EQ("Bel Air MD", n1_261_1->location());
  EXPECT_TRUE(n1_261_1->binkp());
  EXPECT_EQ("bbs.weather-station.org", n1_261_1->hostname());
  EXPECT_EQ("bbs.weather-station.org", n1_261_1->binkp_hostname());
  EXPECT_EQ(24555u, n1_261_1->binkp_port());
  EXPECT_FALSE(n1_261_1->vmodem());
}

TEST(NodelistTest, ZoneNet) {
  const auto lines = SplitString(raw, "\n");
  const Nodelist nl(lines, "");
  ASSERT_TRUE(nl);

  auto n261 = nl.entries(1, 261);
  // The Host (net coordinator) is indexed as 1:261/0 and sorts first.
  EXPECT_EQ(FidoAddress("1:261/0"), n261.front().address());
  EXPECT_EQ(FidoAddress("1:261/1"), n261.at(1).address());
}

TEST(NodelistTest, Zones) {
  const auto lines = SplitString(raw, "\n");
  const Nodelist nl(lines, "");
  ASSERT_TRUE(nl);

  const auto zones = nl.zones();
  EXPECT_EQ(2u, zones.size());
  EXPECT_THAT(zones, testing::ElementsAre(static_cast<uint16_t>(1), static_cast<uint16_t>(42)));
}

TEST(NodelistTest, Has_Zone) {
  const auto lines = SplitString(raw, "\n");
  const Nodelist nl(lines, "");
  ASSERT_TRUE(nl);

  auto zones = nl.zones();
  EXPECT_TRUE(nl.has_zone(1));
  EXPECT_TRUE(nl.has_zone(42));
  EXPECT_FALSE(nl.has_zone(8));
}


TEST(NodelistTest, Nets) {
  const auto lines = SplitString(raw, "\n");
  const Nodelist nl(lines, "");
  ASSERT_TRUE(nl);

  const auto nets = nl.nets(1);
  // Net 1 comes from the Zone Coordinator entry (1:1/0).
  const std::vector<uint16_t>expected{1, 10, 102 ,109, 123, 261};
  EXPECT_EQ(expected, nets);
}

TEST(NodelistTest, Nodes_With_Hub_109) {
  const auto lines = SplitString(raw, "\n");
  const Nodelist nl(lines, "");
  ASSERT_TRUE(nl);

  const auto nets = nl.nodes(1, 109);
  // 500 is the hub entry in net 109
  EXPECT_THAT(nets, testing::Contains(500));
}

TEST(NodelistTest, Nodes_261) {
  const auto lines = SplitString(raw, "\n");
  const Nodelist nl(lines, "");
  ASSERT_TRUE(nl);

  const auto nets = nl.nodes(1, 261);
  // 0 is the Host (net coordinator) entry.
  EXPECT_THAT(nets, testing::ElementsAre(0, 1, 1300));
}
TEST(NodelistTest, CoordinatorsAreIndexed) {
  const auto lines = SplitString(raw, "\n");
  const Nodelist nl(lines, "");
  ASSERT_TRUE(nl);

  // Zone Coordinator: Zone,1 -> 1:1/0
  EXPECT_TRUE(nl.contains(FidoAddress("1:1/0")));
  EXPECT_EQ("Sysop Name1", nl.entry(FidoAddress("1:1/0")).sysop_name());
  EXPECT_TRUE(nl.contains(FidoAddress("42:42/0")));

  // Region Coordinator: Region,10 -> 1:10/0
  EXPECT_TRUE(nl.contains(FidoAddress("1:10/0")));
  EXPECT_EQ("Sysop Name10", nl.entry(FidoAddress("1:10/0")).sysop_name());
  EXPECT_EQ("Calif-Nevada", nl.entry(FidoAddress("1:10/0")).name());
  EXPECT_TRUE(nl.contains(FidoAddress("42:21/0")));

  // Net Coordinator: Host,109 -> 1:109/0
  EXPECT_TRUE(nl.contains(FidoAddress("1:109/0")));
  EXPECT_EQ("Frank Reid", nl.entry(FidoAddress("1:109/0")).sysop_name());

  // Hub: Hub,500 -> 1:109/500
  EXPECT_TRUE(nl.contains(FidoAddress("1:109/500")));
  EXPECT_EQ("Frank Reid", nl.entry(FidoAddress("1:109/500")).sysop_name());

  // Regular, private, and region-independent nodes.
  EXPECT_TRUE(nl.contains(FidoAddress("1:109/567")));
  EXPECT_EQ("Frank Reid", nl.entry(FidoAddress("1:109/567")).sysop_name());
  EXPECT_TRUE(nl.contains(FidoAddress("1:109/264")));
  EXPECT_TRUE(nl.contains(FidoAddress("1:10/1")));

  // Down nodes are still skipped, and unknown nodes are not found.
  EXPECT_FALSE(nl.contains(FidoAddress("1:102/943")));
  EXPECT_FALSE(nl.contains(FidoAddress("1:109/999")));
}

TEST(NodelistTest, RegionCoordinator_1_13_0) {
  const std::vector<std::string> lines{
      "Zone,1,North_America,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM",
      "Region,13,RC_-_Mid_Atlantic,DC_DE_MD_NJ_NY_PA_VA_WV,Michael_Luko,-Unpublished-,300,CM",
      "Host,109,National_Capital_Area_Net_109,Washington_DC,Frank_Reid,1-757-481-6611,9600,CM",
      ",567,www.bbsdoors.com,Laurel_MD,Frank_Reid,-Unpublished-,300,CM"};
  const Nodelist nl(lines, "fidonet");
  ASSERT_TRUE(nl);

  const FidoAddress rc("1:13/0");
  ASSERT_TRUE(nl.contains(rc));
  EXPECT_EQ("Michael Luko", nl.entry(rc).sysop_name());
  EXPECT_TRUE(nl.contains(FidoAddress("1:1/0")));
  EXPECT_TRUE(nl.contains(FidoAddress("1:109/0")));
  EXPECT_TRUE(nl.contains(FidoAddress("1:109/567")));
}

TEST(NodelistTest, CapturesFilenameAndHeaderFromFile) {
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(
      "nodelist.359",
      ";\r\n"
      ";Another comment\r\n"
      ";S Sysop comment\r\n"
      ";A FidoNet Nodelist for Friday, December 25, 2026 -- Day number 359 : 12345\r\n"
      ";A Later general comment\r\n"
      "Zone,1,North_America,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM\r\n");
  const Nodelist nl(path, "fidonet");
  ASSERT_TRUE(nl);
  EXPECT_EQ("nodelist.359", nl.filename());
  EXPECT_EQ("FidoNet Nodelist for Friday, December 25, 2026 -- Day number 359 : 12345",
            nl.header());
  EXPECT_TRUE(nl.contains(FidoAddress("1:1/0")));
}

TEST(NodelistTest, CapturesHeaderFromLinesWithoutFilename) {
  const std::vector<std::string> lines{
      ";A   FidoNet Nodelist for Friday, December 25, 2026 -- Day number 359 : 12345  \r\n",
      "Zone,1,North_America,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM"};
  const Nodelist nl(lines, "fidonet");
  ASSERT_TRUE(nl);
  EXPECT_TRUE(nl.filename().empty());
  EXPECT_EQ("FidoNet Nodelist for Friday, December 25, 2026 -- Day number 359 : 12345",
            nl.header());
}

TEST(NodelistTest, MissingFilenameAndHeaderAreEmpty) {
  const std::vector<std::string> lines{
      ";", ";Another comment", ";A", ";A   ",
      "Zone,1,North_America,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM"};
  const Nodelist nl(lines, "fidonet");
  ASSERT_TRUE(nl);
  EXPECT_TRUE(nl.filename().empty());
  EXPECT_TRUE(nl.header().empty());

  const Nodelist empty(std::vector<std::string>{}, "fidonet");
  EXPECT_FALSE(empty);
  EXPECT_TRUE(empty.filename().empty());
  EXPECT_TRUE(empty.header().empty());
}

TEST(NodelistTest, FileWithoutHeaderAndMissingFile) {
  wwiv::core::test::FileHelper helper;
  const auto path = helper.CreateTempFile(
      "nodelist.359",
      "Zone,1,North_America,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM\n");
  const Nodelist nl(path, "fidonet");
  ASSERT_TRUE(nl);
  EXPECT_EQ("nodelist.359", nl.filename());
  EXPECT_TRUE(nl.header().empty());

  const Nodelist missing(helper.Dir("missing.359"), "fidonet");
  EXPECT_FALSE(missing);
  EXPECT_TRUE(missing.filename().empty());
  EXPECT_TRUE(missing.header().empty());
}

TEST(NodelistTest, CapturesHeaderWithTabOrLowercasePrefix) {
  const std::string zone =
      "Zone,1,North_America,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM";
  for (const std::string prefix : {";A\t", ";a ", ";a\t", ";A   "}) {
    const Nodelist nl(
        std::vector<std::string>{";Another comment", prefix + "Nodelist header\r\n", zone},
        "fidonet");
    ASSERT_TRUE(nl);
    EXPECT_EQ("Nodelist header", nl.header()) << prefix;
  }
}

namespace wwiv::sdk::fido {

class NodelistReloadTest : public testing::Test {
protected:
  static bool Reload(Nodelist& nl, const std::filesystem::path& path) { return nl.Load(path); }
  static bool Reload(Nodelist& nl, const std::vector<std::string>& lines) { return nl.Load(lines); }
};

TEST_F(NodelistReloadTest, ClearsPreviousFilenameAndHeader) {
  wwiv::core::test::FileHelper helper;
  const std::string zone =
      "Zone,1,North_America,Slaterville_Springs_NY,Sysop_Name1,1-607-555-1212,9600,CM";
  const auto first = helper.CreateTempFile("nodelist.359", ";A First header\r\n" + zone + "\r\n");
  const auto second = helper.CreateTempFile("nodelist.360", zone + "\r\n");
  const auto third = helper.CreateTempFile("nodelist.361", ";A Third header\r\n" + zone + "\r\n");

  Nodelist nl(first, "fidonet");
  ASSERT_TRUE(nl);
  EXPECT_EQ("nodelist.359", nl.filename());
  EXPECT_EQ("First header", nl.header());

  ASSERT_TRUE(Reload(nl, second));
  EXPECT_EQ("nodelist.360", nl.filename());
  EXPECT_TRUE(nl.header().empty());

  ASSERT_TRUE(Reload(nl, third));
  EXPECT_EQ("nodelist.361", nl.filename());
  EXPECT_EQ("Third header", nl.header());

  ASSERT_TRUE(Reload(nl, std::vector<std::string>{zone}));
  EXPECT_TRUE(nl.filename().empty());
  EXPECT_TRUE(nl.header().empty());

  ASSERT_TRUE(Reload(nl, first));
  EXPECT_FALSE(Reload(nl, std::vector<std::string>{}));
  EXPECT_TRUE(nl.filename().empty());
  EXPECT_TRUE(nl.header().empty());

  ASSERT_TRUE(Reload(nl, first));
  EXPECT_FALSE(Reload(nl, helper.Dir("missing.359")));
  EXPECT_TRUE(nl.filename().empty());
  EXPECT_TRUE(nl.header().empty());
}

} // namespace wwiv::sdk::fido
