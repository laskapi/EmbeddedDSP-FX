#include "Device/Demo/DemoAudioSimulator.h"

#include "Protocol/ProtocolCommon.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Host::Device::Demo {

namespace {
constexpr float DEFAULT_AMPLITUDE = 0.5f;
}

DemoAudioSimulator::DemoAudioSimulator(QObject* parent)
    : QObject(parent)
    , m_timer(this)
{
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &DemoAudioSimulator::onTick);
    m_timer.setInterval(16);
}

void DemoAudioSimulator::start() {
    if (m_timer.isActive()) {
        return;
    }
    m_sequence = 0;
    m_phase = 0.0f;
    m_timer.start();
}

void DemoAudioSimulator::stop() {
    if (!m_timer.isActive()) {
        return;
    }
    m_timer.stop();
}

void DemoAudioSimulator::onTick() {
    Protocol::AudioFrame frame{};
    frame.sequence = m_sequence++;

    constexpr float twoPi = 2.0f * std::numbers::pi_v<float>;
    // Sweep period in frames (~300 * 16 ms ≈ 4.8 s for one full 1..22 kHz cycle).
    constexpr int kSweepFrames = 300;

    float sweepPhase = ((m_sequence % kSweepFrames) / static_cast<float>(kSweepFrames)) * twoPi;
    float currentFreq = 11500.0f + 10500.0f * std::sin(sweepPhase);

    const float phaseStep1 = twoPi * currentFreq / Protocol::SAMPLE_RATE_HZ;

    float harmonicFreq = currentFreq * 1.2f;
    if (harmonicFreq > 23500.0f) {
        harmonicFreq = 23500.0f;
    }
    const float phaseStep2 = twoPi * harmonicFreq / Protocol::SAMPLE_RATE_HZ;

    const float scalePrimary = DEFAULT_AMPLITUDE * 32767.0f * 0.65f;
    const float scaleHarmonic = DEFAULT_AMPLITUDE * 32767.0f * 0.35f;

    float phase2 = m_phase * 1.2f;

    for (std::size_t i = 0; i < Protocol::AUDIO_SAMPLES; ++i) {
        float signal = (scalePrimary * std::sin(m_phase)) + (scaleHarmonic * std::sin(phase2));
        frame.samples[i] = static_cast<int16_t>(std::clamp(signal, -32768.0f, 32767.0f));

        m_phase += phaseStep1;
        if (m_phase >= twoPi) {
            m_phase -= twoPi;
        }
        phase2 += phaseStep2;
        if (phase2 >= twoPi) {
            phase2 -= twoPi;
        }
    }

    frame.applyCRC();
    emit audioFrameReady(frame);
}

} // namespace Host::Device::Demo
