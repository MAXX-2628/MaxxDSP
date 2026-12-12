#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/QueryParam.hpp"

using maxxdsp::tools::queryParam;

TEST(QueryParam, DoesNotMatchInsideALongerKey) {
    // "eqPreset=" contains the text "reset=": that must not look like the reset command.
    EXPECT_EQ(queryParam("eqPreset=club", "reset"), std::string(""));
    EXPECT_EQ(queryParam("a=1&eqPreset=club", "reset"), std::string(""));
    EXPECT_EQ(queryParam("eqPreset=club", "eqPreset"), std::string("club"));
}

TEST(QueryParam, FindsKeyAtStartAndAfterAmpersand) {
    EXPECT_EQ(queryParam("crossoverFreq=120&compRatio=5", "crossoverFreq"), std::string("120"));
    EXPECT_EQ(queryParam("crossoverFreq=120&compRatio=5", "compRatio"), std::string("5"));
    EXPECT_EQ(queryParam("x=1&reset=1", "reset"), std::string("1"));
}

TEST(QueryParam, SkipsAFalseHitAndFindsTheRealKey) {
    EXPECT_EQ(queryParam("eqPreset=club&reset=1", "reset"), std::string("1"));
}

TEST(QueryParam, MissingOrEmptyGivesEmpty) {
    EXPECT_EQ(queryParam("", "reset"), std::string(""));
    EXPECT_EQ(queryParam("a=1", "b"), std::string(""));
    EXPECT_EQ(queryParam("reset=&a=1", "reset"), std::string(""));
}
