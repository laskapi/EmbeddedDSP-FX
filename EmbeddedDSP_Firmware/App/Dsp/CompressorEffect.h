#ifndef EMBEDDEDDSP_FIRMWARE_COMPRESSOR_EFFECT_H
#define EMBEDDEDDSP_FIRMWARE_COMPRESSOR_EFFECT_H

#include "Dsp/AudioEffectConcept.h"
#include "Dsp/DspMath.h"
#include "Protocol/ProtocolCommon.h"
#include <algorithm>
#include <cmath>

namespace App::Dsp {

/// @brief Stereo-linked peak compressor with optional soft knee.
class CompressorEffect {
public:
    static constexpr uint8_t Id = Protocol::EffectId::Compressor;
    static constexpr const char* Name = "Compressor";
    static constexpr uint8_t ParamCount = 6;
    static_assert(ParamCount <= Protocol::kMaxEffectParams);

    static constexpr EffectParam Params[ParamCount] = {
        {"Threshold", -60.0f, 0.0f, -20.0f, "dB"},
        {"Ratio", 1.0f, 20.0f, 4.0f},
        {"Attack", 0.1f, 100.0f, 10.0f, "ms"},
        {"Release", 10.0f, 500.0f, 100.0f, "ms"},
        {"Makeup", 0.0f, 24.0f, 0.0f, "dB"},
        {"Knee", 0.0f, 24.0f, 6.0f, "dB"},
    };

    explicit CompressorEffect(float sampleRate) noexcept {
        updateSampleRate(sampleRate);
    }

    void updateSampleRate(float sampleRate) noexcept {
        m_sampleRate = std::max(sampleRate, 1.0f);
        updateAttackRelease();
        m_makeupLin = Shared::Dsp::dbToAmplitude(m_makeupDb);
    }

    void process(float& left, float& right) noexcept {
        if (m_bypassed) {
            return;
        }

        const float peak = std::max(std::fabs(left), std::fabs(right));
        const float levelDb = Shared::Dsp::amplitudeToDb(peak);
        const float targetGrDb = computeGainReductionDb(levelDb);

        // Attack when GR rises; release when it falls.
        const float coeff = (targetGrDb > m_grDb) ? m_attackCoeff : m_releaseCoeff;
        m_grDb += (1.0f - coeff) * (targetGrDb - m_grDb);

        const float gain = Shared::Dsp::dbToAmplitude(-m_grDb) * m_makeupLin;
        left *= gain;
        right *= gain;
    }

    void setParamValue(uint8_t id, float val) noexcept {
        if (id == 0) {
            m_thresholdDb = std::clamp(val, Params[0].min, Params[0].max);
        } else if (id == 1) {
            m_ratio = std::clamp(val, Params[1].min, Params[1].max);
        } else if (id == 2) {
            m_attackMs = std::clamp(val, Params[2].min, Params[2].max);
            updateAttackRelease();
        } else if (id == 3) {
            m_releaseMs = std::clamp(val, Params[3].min, Params[3].max);
            updateAttackRelease();
        } else if (id == 4) {
            m_makeupDb = std::clamp(val, Params[4].min, Params[4].max);
            m_makeupLin = Shared::Dsp::dbToAmplitude(m_makeupDb);
        } else if (id == 5) {
            m_kneeDb = std::clamp(val, Params[5].min, Params[5].max);
        }
    }

    [[nodiscard]] float paramValue(uint8_t id) const noexcept {
        if (id == 0) return m_thresholdDb;
        if (id == 1) return m_ratio;
        if (id == 2) return m_attackMs;
        if (id == 3) return m_releaseMs;
        if (id == 4) return m_makeupDb;
        if (id == 5) return m_kneeDb;
        return 0.0f;
    }

    void toggleBypass() noexcept { m_bypassed = !m_bypassed; }
    void setBypassed(bool bypassed) noexcept { m_bypassed = bypassed; }
    [[nodiscard]] bool isBypassed() const noexcept { return m_bypassed; }

private:
    /// @brief Static GR curve (soft/hard knee); result in dB (>= 0).
    [[nodiscard]] float computeGainReductionDb(float levelDb) const noexcept {
        // Fraction of overshoot that becomes GR (1 - 1/ratio).
        const float reductionFactor = 1.0f - 1.0f / m_ratio;
        const float halfKnee = 0.5f * m_kneeDb;
        const float overshoot = levelDb - m_thresholdDb;

        if (m_kneeDb < 0.01f) {
            return (overshoot > 0.0f) ? overshoot * reductionFactor : 0.0f;
        }
        if (overshoot <= -halfKnee) {
            return 0.0f;
        }
        if (overshoot >= halfKnee) {
            return overshoot * reductionFactor;
        }
        // Soft region: quadratic blend into full ratio.
        const float x = overshoot + halfKnee;
        return reductionFactor * x * x / (2.0f * m_kneeDb);
    }

    void updateAttackRelease() noexcept {
        auto coeffFromMs = [this](float ms) {
            const float seconds = std::max(ms, 0.01f) * 0.001f;
            return std::exp(-1.0f / (seconds * m_sampleRate));
        };
        m_attackCoeff = coeffFromMs(m_attackMs);
        m_releaseCoeff = coeffFromMs(m_releaseMs);
    }

    float m_sampleRate{Protocol::SAMPLE_RATE_HZ};
    float m_thresholdDb{Params[0].defaultValue};
    float m_ratio{Params[1].defaultValue};
    float m_attackMs{Params[2].defaultValue};
    float m_releaseMs{Params[3].defaultValue};
    float m_makeupDb{Params[4].defaultValue};
    float m_kneeDb{Params[5].defaultValue};
    float m_attackCoeff{0.0f};
    float m_releaseCoeff{0.0f};
    float m_makeupLin{1.0f};
    float m_grDb{0.0f};
    bool m_bypassed{false};
};

} // namespace App::Dsp

#endif // EMBEDDEDDSP_FIRMWARE_COMPRESSOR_EFFECT_H
