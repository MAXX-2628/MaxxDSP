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

using maxxdsp::tools::controlRequestIsValid;

TEST(ControlRequest, AcceptsNormalRequests) {
    EXPECT_TRUE(controlRequestIsValid("crossoverFreq=120&compRatio=5&eqPreset=club"));
    EXPECT_TRUE(controlRequestIsValid("toggleEq=1&eqBand3=-4.5&routingMode=2"));
    EXPECT_TRUE(controlRequestIsValid("eqBand3=99")); // out of range is clamped later, not invalid
    EXPECT_TRUE(controlRequestIsValid(""));
    EXPECT_TRUE(controlRequestIsValid("compRatio=")); // empty means "not sent"
}

TEST(ControlRequest, RejectsNonNumericAndTrailingJunk) {
    EXPECT_FALSE(controlRequestIsValid("compRatio=abc"));
    EXPECT_FALSE(controlRequestIsValid("compRatio=5x"));
    EXPECT_FALSE(controlRequestIsValid("eqBand3=x"));
}

TEST(ControlRequest, RejectsNonFinite) {
    EXPECT_FALSE(controlRequestIsValid("compRatio=nan"));
    EXPECT_FALSE(controlRequestIsValid("crossoverFreq=inf"));
    EXPECT_FALSE(controlRequestIsValid("wooferGainDb=1e999"));
}

TEST(ControlRequest, OneBadValueRejectsTheWholeRequest) {
    // a valid control next to a bad one must not be applied: the request is all-or-nothing
    EXPECT_FALSE(controlRequestIsValid("toggleEq=1&crossoverFreq=140&compRatio=abc"));
    EXPECT_FALSE(controlRequestIsValid("compRatio=4&eqBand9=nan"));
}

TEST(ControlRequest, TextControlsAreNotParsedAsNumbers) {
    EXPECT_TRUE(controlRequestIsValid("eqPreset=nan"));
    EXPECT_TRUE(controlRequestIsValid("eqPreset=club&reset=1"));
}
