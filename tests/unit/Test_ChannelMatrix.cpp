#include "../framework/TestFramework.hpp"
#include "../../src/routing/ChannelMatrix.hpp"
#include <vector>

using namespace maxxdsp::routing;

TEST(ChannelMatrix, IdentityRouting) {
    ChannelMatrix matrix(2, 2);
    matrix.setIdentity();

    std::vector<float> in0 = {1.0f, 2.0f, 3.0f};
    std::vector<float> in1 = {4.0f, 5.0f, 6.0f};
    const float* inputs[2] = {in0.data(), in1.data()};

    std::vector<float> out0(3, 0.0f);
    std::vector<float> out1(3, 0.0f);
    float* outputs[2] = {out0.data(), out1.data()};

    matrix.processBlock(inputs, outputs, 3);

    for (size_t i = 0; i < 3; ++i) {
        EXPECT_EQ(out0[i], in0[i]);
        EXPECT_EQ(out1[i], in1[i]);
    }
}

TEST(ChannelMatrix, StereoToMonoDownmix) {
    ChannelMatrix matrix;
    matrix.setStereoToMono();

    std::vector<float> inLeft = {1.0f, 0.5f, -0.4f};
    std::vector<float> inRight = {1.0f, 0.5f, 0.4f};
    const float* inputs[2] = {inLeft.data(), inRight.data()};

    std::vector<float> outMono(3, 0.0f);
    float* outputs[1] = {outMono.data()};

    matrix.processBlock(inputs, outputs, 3);

    EXPECT_NEAR(outMono[0], 1.0f, 1e-5f);
    EXPECT_NEAR(outMono[1], 0.5f, 1e-5f);
    EXPECT_NEAR(outMono[2], 0.0f, 1e-5f); // Phase cancellation of anti-phase components
}

TEST(ChannelMatrix, StereoTo2Point1) {
    ChannelMatrix matrix;
    matrix.setStereoTo2Point1();

    std::vector<float> inLeft = {1.0f};
    std::vector<float> inRight = {0.6f};
    const float* inputs[2] = {inLeft.data(), inRight.data()};

    std::vector<float> outFL(1, 0.0f);
    std::vector<float> outFR(1, 0.0f);
    std::vector<float> outLFE(1, 0.0f);
    float* outputs[3] = {outFL.data(), outFR.data(), outLFE.data()};

    matrix.processBlock(inputs, outputs, 1);

    EXPECT_NEAR(outFL[0], 1.0f, 1e-5f);
    EXPECT_NEAR(outFR[0], 0.6f, 1e-5f);
    EXPECT_NEAR(outLFE[0], 0.8f, 1e-5f); // 0.5 * 1.0 + 0.5 * 0.6 = 0.8
}
