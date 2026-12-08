#include <gtest/gtest.h>
#include <cmath>
#include "Dsp/OverdriveEffect.h"
#include "Dsp/DelayEffect.h"
#include "Dsp/TremoloEffect.h"
#include "Dsp/BitcrusherEffect.h"
#include "Dsp/EqEffect.h"
#include "Dsp/CompressorEffect.h"
#include "Dsp/FxChain.h"
#include "Dsp/BiquadCoeffs.h"
#include "Dsp/EqToneStack.h"
#include "Protocol/ProtocolCommon.h"

using App::Dsp::OverdriveEffect;
using App::Dsp::DelayEffect;
using App::Dsp::TremoloEffect;
using App::Dsp::BitcrusherEffect;
using App::Dsp::EqEffect;
using App::Dsp::CompressorEffect;
using App::Dsp::FxChain;

namespace {

constexpr int kOdWarmupSamples = 500;

/// @brief Runs @p samples of constant stereo input to settle IIR / envelopes.
template<typename Effect>
void warmUpStereo(Effect& fx, float inL, float inR, int samples) {
    for (int i = 0; i < samples; ++i) {
        float l = inL;
        float r = inR;
        fx.process(l, r);
    }
}

} // namespace

TEST(OverdriveTest, ClippingLogic) {
    OverdriveEffect od{Protocol::SAMPLE_RATE_HZ};
    constexpr float kLevel = 0.7f;
    od.setParamValue(0, 10.0f); // Gain
    od.setParamValue(1, 1.0f);  // Tone
    od.setParamValue(2, kLevel); // Level

    warmUpStereo(od, 1.0f, 1.0f, kOdWarmupSamples);

    float left = 1.0f;
    float right = 1.0f;
    od.process(left, right);

    // Soft-clip ceiling ±2/3, then × Level.
    EXPECT_NEAR(left, (2.0f / 3.0f) * kLevel, 0.02f);
    EXPECT_NEAR(left, right, 0.0001f);
}

TEST(OverdriveTest, LevelScalesOutputAfterClip) {
    OverdriveEffect od{Protocol::SAMPLE_RATE_HZ};
    constexpr float kLevel = 0.5f;
    od.setParamValue(0, 20.0f); // Gain
    od.setParamValue(1, 1.0f);  // Tone
    od.setParamValue(2, kLevel); // Level

    warmUpStereo(od, 1.0f, 1.0f, kOdWarmupSamples);

    float left = 1.0f;
    float right = 1.0f;
    od.process(left, right);
    EXPECT_NEAR(left, (2.0f / 3.0f) * kLevel, 0.02f);
}

TEST(DelayTest, SignalPassThroughAndFeedback) {
    DelayEffect delay{Protocol::SAMPLE_RATE_HZ};
    delay.setParamValue(0, 0.1f); // Time
    delay.setParamValue(1, 0.5f); // Feedback
    delay.setParamValue(2, 1.0f); // Mix (100% wet)

    float left = 1.0f;
    float right = 1.0f;

    // Empty delay line + full wet → first output is silence.
    delay.process(left, right);
    EXPECT_FLOAT_EQ(left, 0.0f);

    delay.toggleBypass();
    left = 0.5f;
    delay.process(left, right);
    EXPECT_FLOAT_EQ(left, 0.5f);
}

TEST(FxChainTest, SlotManagement) {
    FxChain chain{Protocol::SAMPLE_RATE_HZ};

    std::visit([](auto& fx) {
        EXPECT_EQ(std::decay_t<decltype(fx)>::Id, 0);
    }, chain.slot(0));

    chain.setEffectByIndex(0, 2);

    std::visit([](auto& fx) {
        EXPECT_EQ(std::decay_t<decltype(fx)>::Id, 2);
    }, chain.slot(0));
}

TEST(FxChainTest, SettingsRoundTrip) {
    FxChain chain{Protocol::SAMPLE_RATE_HZ};
    chain.setEffectByIndex(1, DelayEffect::Id);
    chain.setMasterGain(0.47f);
    std::visit([](auto& fx) {
        fx.setBypassed(true);
        fx.setParamValue(0, 0.22f); // Delay Time
    }, chain.slot(1));

    const auto snap = chain.captureSettings();
    EXPECT_EQ(snap.magic, App::Dsp::ChainSettings::kMagic);

    FxChain restored{Protocol::SAMPLE_RATE_HZ};
    ASSERT_TRUE(restored.applySettings(snap));
    EXPECT_FLOAT_EQ(restored.masterGain(), 0.47f);
    EXPECT_TRUE(std::holds_alternative<DelayEffect>(restored.slot(1)));
    std::visit([](auto& fx) {
        EXPECT_TRUE(fx.isBypassed());
        EXPECT_FLOAT_EQ(fx.paramValue(0), 0.22f);
    }, restored.slot(1));
}

TEST(FxChainTest, RejectsSecondDelay) {
    FxChain chain{Protocol::SAMPLE_RATE_HZ};
    chain.setEffectByIndex(0, DelayEffect::Id);
    chain.setEffectByIndex(1, DelayEffect::Id);

    EXPECT_TRUE(std::holds_alternative<DelayEffect>(chain.slot(0)));
    EXPECT_FALSE(std::holds_alternative<DelayEffect>(chain.slot(1)));

    // Same-slot Delay → Delay stays allowed.
    chain.setEffectByIndex(0, DelayEffect::Id);
    EXPECT_TRUE(std::holds_alternative<DelayEffect>(chain.slot(0)));
}

TEST(TremoloTest, DepthZeroIsUnityGain) {
    TremoloEffect trem{Protocol::SAMPLE_RATE_HZ};
    trem.setParamValue(0, 4.0f); // Rate
    trem.setParamValue(1, 0.0f); // Depth

    // Depth uses ~10 ms one-pole smooth from default 0.5 → need many tau, not FLOAT_EQ.
    float warmL = 0.0f;
    float warmR = 0.0f;
    const int settleSamples = static_cast<int>(Protocol::SAMPLE_RATE_HZ * 0.25f);
    for (int i = 0; i < settleSamples; ++i) {
        trem.process(warmL, warmR);
    }

    float left = 0.5f;
    float right = -0.25f;
    trem.process(left, right);
    EXPECT_NEAR(left, 0.5f, 1e-4f);
    EXPECT_NEAR(right, -0.25f, 1e-4f);
}

TEST(BitcrusherTest, MixZeroIsDry) {
    BitcrusherEffect crush{Protocol::SAMPLE_RATE_HZ};
    crush.setParamValue(0, 4.0f); // Bits
    crush.setParamValue(1, 8.0f); // Downsample
    crush.setParamValue(3, 0.0f); // Mix

    float left = 0.37f;
    float right = -0.37f;
    crush.process(left, right);
    EXPECT_FLOAT_EQ(left, 0.37f);
    EXPECT_FLOAT_EQ(right, -0.37f);
}

TEST(EqTest, FlatGainsAreNearUnity) {
    EqEffect eq{Protocol::SAMPLE_RATE_HZ};
    // Defaults are 0 dB → identity coeffs.
    float left = 0.25f;
    float right = -0.25f;
    eq.process(left, right);
    EXPECT_FLOAT_EQ(left, 0.25f);
    EXPECT_FLOAT_EQ(right, -0.25f);
}

TEST(BiquadCoeffsTest, IdentityMagnitudeIsFlat) {
    using Shared::Dsp::BiquadCoeffs;
    const auto c = BiquadCoeffs::identity();
    const float fs = Protocol::SAMPLE_RATE_HZ;
    EXPECT_NEAR(c.magnitudeDb(100.0f, fs), 0.0f, 0.01f);
    EXPECT_NEAR(c.magnitudeDb(1000.0f, fs), 0.0f, 0.01f);
    EXPECT_NEAR(c.magnitudeDb(8000.0f, fs), 0.0f, 0.01f);
}

TEST(BiquadCoeffsTest, PeakingBoostNearCenterFreq) {
    using Shared::Dsp::BiquadCoeffs;
    const float fs = Protocol::SAMPLE_RATE_HZ;
    const float f0 = 1000.0f;
    const auto c = BiquadCoeffs::peaking(fs, f0, 6.0f, 1.0f);
    EXPECT_NEAR(c.magnitudeDb(f0, fs), 6.0f, 0.15f);
    EXPECT_LT(std::fabs(c.magnitudeDb(100.0f, fs)), 1.5f);
}

TEST(EqToneStackTest, FlatParamsNearZeroDb) {
    const float fs = Protocol::SAMPLE_RATE_HZ;
    EXPECT_NEAR(Shared::Dsp::eqCascadeMagnitudeDb(fs, 0.0f, 0.0f, 0.0f, 1000.0f, 0.7f, 1000.0f),
                0.0f, 0.05f);
}

TEST(EqToneStackTest, MidBoostNearCenter) {
    const float fs = Protocol::SAMPLE_RATE_HZ;
    const float db = Shared::Dsp::eqCascadeMagnitudeDb(fs, 0.0f, 6.0f, 0.0f, 1000.0f, 1.0f, 1000.0f);
    EXPECT_NEAR(db, 6.0f, 0.2f);
}

TEST(EqTest, MidQParamRoundTrip) {
    EqEffect eq{Protocol::SAMPLE_RATE_HZ};
    eq.setParamValue(4, 2.5f); // Q
    EXPECT_FLOAT_EQ(eq.paramValue(4), 2.5f);
    eq.setParamValue(4, 0.1f); // Q below min → clamp
    EXPECT_FLOAT_EQ(eq.paramValue(4), EqEffect::Params[4].min);
}

TEST(FxChainTest, CanPlaceTremoloAndBitcrusher) {
    FxChain chain{Protocol::SAMPLE_RATE_HZ};
    chain.setEffectByIndex(0, TremoloEffect::Id);
    chain.setEffectByIndex(1, BitcrusherEffect::Id);
    EXPECT_TRUE(std::holds_alternative<TremoloEffect>(chain.slot(0)));
    EXPECT_TRUE(std::holds_alternative<BitcrusherEffect>(chain.slot(1)));
}

TEST(FxChainTest, CanPlaceEq) {
    FxChain chain{Protocol::SAMPLE_RATE_HZ};
    chain.setEffectByIndex(2, EqEffect::Id);
    EXPECT_TRUE(std::holds_alternative<EqEffect>(chain.slot(2)));
}

TEST(CompressorTest, SilencePassesUnchanged) {
    CompressorEffect comp{Protocol::SAMPLE_RATE_HZ};
    float left = 0.0f;
    float right = 0.0f;
    comp.process(left, right);
    EXPECT_FLOAT_EQ(left, 0.0f);
    EXPECT_FLOAT_EQ(right, 0.0f);
}

TEST(CompressorTest, BelowThresholdNearUnity) {
    CompressorEffect comp{Protocol::SAMPLE_RATE_HZ};
    comp.setParamValue(0, -6.0f); // Threshold
    comp.setParamValue(1, 4.0f);  // Ratio
    comp.setParamValue(4, 0.0f);  // Makeup
    comp.setParamValue(5, 0.0f);  // Knee (hard)
    float left = 0.1f;  // ~-20 dB, below -6
    float right = -0.1f;
    for (int i = 0; i < 2000; ++i) {
        left = 0.1f;
        right = -0.1f;
        comp.process(left, right);
    }
    EXPECT_NEAR(left, 0.1f, 0.002f);
    EXPECT_NEAR(right, -0.1f, 0.002f);
}

TEST(CompressorTest, AboveThresholdReducesLevel) {
    CompressorEffect comp{Protocol::SAMPLE_RATE_HZ};
    comp.setParamValue(0, -20.0f); // Threshold
    comp.setParamValue(1, 8.0f);   // Ratio
    comp.setParamValue(2, 0.1f);   // Attack
    comp.setParamValue(3, 50.0f);  // Release
    comp.setParamValue(4, 0.0f);   // Makeup
    comp.setParamValue(5, 0.0f);   // Knee (hard)
    float left = 0.5f;
    float right = -0.5f;
    for (int i = 0; i < 4000; ++i) {
        left = 0.5f;
        right = -0.5f;
        comp.process(left, right);
    }
    EXPECT_LT(std::fabs(left), 0.45f);
    EXPECT_LT(std::fabs(right), 0.45f);
}

TEST(CompressorTest, ParamRoundTrip) {
    CompressorEffect comp{Protocol::SAMPLE_RATE_HZ};
    comp.setParamValue(0, -30.0f); // Threshold
    comp.setParamValue(1, 10.0f);  // Ratio
    comp.setParamValue(2, 5.0f);   // Attack
    comp.setParamValue(3, 200.0f); // Release
    comp.setParamValue(4, 6.0f);   // Makeup
    comp.setParamValue(5, 12.0f);  // Knee
    EXPECT_FLOAT_EQ(comp.paramValue(0), -30.0f);
    EXPECT_FLOAT_EQ(comp.paramValue(1), 10.0f);
    EXPECT_FLOAT_EQ(comp.paramValue(2), 5.0f);
    EXPECT_FLOAT_EQ(comp.paramValue(3), 200.0f);
    EXPECT_FLOAT_EQ(comp.paramValue(4), 6.0f);
    EXPECT_FLOAT_EQ(comp.paramValue(5), 12.0f);
    EXPECT_EQ(CompressorEffect::ParamCount, 6);
    EXPECT_EQ(CompressorEffect::Id, Protocol::EffectId::Compressor);
}

TEST(FxChainTest, CanPlaceCompressor) {
    FxChain chain{Protocol::SAMPLE_RATE_HZ};
    chain.setEffectByIndex(3, CompressorEffect::Id);
    EXPECT_TRUE(std::holds_alternative<CompressorEffect>(chain.slot(3)));
}
