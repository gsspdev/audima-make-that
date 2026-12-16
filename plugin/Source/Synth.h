// Built-in polysynth so the instrument makes sound on its own. It plays the engine's
// own MIDI stream, per channel, so in MPE mode every note follows its own hand.
// Press opens the filter, Pulse adds vibrato, Sway pans, the second hand adds delay
// and resonance. Pure standard C++; nothing allocates after prepare().
#pragma once

#include "Engine.h"

#include <cmath>
#include <vector>

namespace drift
{
class Synth
{
public:
    struct Params
    {
        float volume = 0.6f;      // 0-1
        float attack = 0.008f;    // seconds
        float release = 0.35f;    // seconds
        float cutoff = 0.45f;     // 0-1 brightness with no pressure
        float resonance = 0.25f;  // 0-1
        float delayMix = 0.18f;   // 0-1
        float delayTime = 0.33f;  // seconds
        float pressDepth = 0.6f;  // how far Press opens the filter
        bool enabled = true;
    };

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        delayL.assign ((size_t) (sr * 1.05f) + 8, 0.0f);
        delayR.assign (delayL.size(), 0.0f);
        delayPos = 0;
        delaySamples = params.delayTime * sr;
        for (auto& v : voices)
            v = Voice();
        volumeSmoothed = params.volume;
    }

    void setParams (const Params& p)
    {
        if (params.enabled && ! p.enabled)
            allOff();
        params = p;
    }

    void handle (const MidiMsg& m, const Config& cfg)
    {
        const int type = m.status & 0xf0, ch = m.status & 0x0f;
        if (type == 0x90 && m.d2 > 0) noteOn (ch, m.d1, m.d2);
        else if (type == 0x80 || type == 0x90) noteOff (ch, m.d1);
        else if (type == 0xd0) press[ch] = m.d1 / 127.0f;
        else if (type == 0xe0) bend[ch] = ((float) ((m.d2 << 7) | m.d1) - 8192.0f) / 8191.0f * (float) cfg.bendRange;
        else if (type == 0xa0)
        {
            for (auto& v : voices)
                if (v.active && v.ch == ch && v.note == m.d1)
                    v.polyPress = m.d2 / 127.0f;
        }
        else if (type == 0xb0)
        {
            const float v = m.d2 / 127.0f;
            const bool mpe = cfg.output == Output::mpe;
            if (m.d1 == 123) allOff();
            else if (mpe && ch > 0 && m.d1 == 74) pulse[ch] = v;
            else if (mpe && ch > 0) {} // zone setup (RPN) on a member channel
            else if (m.d1 == cfg.cc.press) press[ch] = v;
            else if (m.d1 == cfg.cc.pulse) pulse[ch] = v;
            else if (m.d1 == cfg.cc.sway) pan = (v - 0.5f) * 1.2f;
            else if (m.d1 == cfg.cc.sculptX) sculptX = v;
            else if (m.d1 == cfg.cc.sculptY) sculptY = v;
        }
    }

    /** Adds the synth's output to the two channel buffers. */
    void render (float* left, float* right, int numSamples)
    {
        const float targetDelay = clampf (params.delayTime, 0.02f, 1.0f) * sr;
        const float send = clampf (params.delayMix + sculptX * 0.5f, 0.0f, 0.95f);
        const float panR = std::sqrt (clampf (0.5f + pan * 0.5f, 0.0f, 1.0f));
        const float panL = std::sqrt (clampf (0.5f - pan * 0.5f, 0.0f, 1.0f));
        const float lfoInc = 5.6f / sr;
        const int size = (int) delayL.size();

        for (int start = 0; start < numSamples; start += kSubBlock)
        {
            const int n = std::min (kSubBlock, numSamples - start);
            float mono[kSubBlock] = {};
            const float lfo = std::sin (lfoPhase * 6.2831853f);
            lfoPhase += lfoInc * (float) n;
            lfoPhase -= std::floor (lfoPhase);
            for (auto& v : voices)
                if (v.active)
                    renderVoice (v, mono, n, lfo);

            for (int i = 0; i < n; ++i)
            {
                volumeSmoothed += 0.002f * (params.volume - volumeSmoothed);
                delaySamples += 0.0005f * (targetDelay - delaySamples);
                float readPos = (float) delayPos - delaySamples;
                if (readPos < 0) readPos += (float) size;
                const int i0 = (int) readPos, i1 = (i0 + 1) % size;
                const float frac = readPos - (float) i0;
                const float dl = delayL[(size_t) i0] + frac * (delayL[(size_t) i1] - delayL[(size_t) i0]);
                const float dr = delayR[(size_t) i0] + frac * (delayR[(size_t) i1] - delayR[(size_t) i0]);
                const float l = mono[i] * panL, r = mono[i] * panR;
                delayL[(size_t) delayPos] = l * send + dr * 0.38f; // ping-pong feedback
                delayR[(size_t) delayPos] = r * send + dl * 0.38f;
                delayPos = (delayPos + 1) % size;
                left[start + i] += std::tanh ((l + dl) * volumeSmoothed * 2.0f);
                right[start + i] += std::tanh ((r + dr) * volumeSmoothed * 2.0f);
            }
        }
    }

    void allOff()
    {
        for (auto& v : voices)
            if (v.active)
                v.releasing = true;
    }

    int activeVoices() const
    {
        int n = 0;
        for (const auto& v : voices)
            n += v.active ? 1 : 0;
        return n;
    }

private:
    static constexpr int kVoices = 24;
    static constexpr int kSubBlock = 32;

    struct Voice
    {
        bool active = false, releasing = false, attacking = false;
        int ch = 0, note = 0;
        float gain = 0, level = 0, polyPress = 0;
        float ph1 = 0, ph2 = 0.37f, ph3 = 0;
        float ic1 = 0, ic2 = 0;
        uint32_t age = 0;
    };

    Params params;
    Voice voices[kVoices];
    float sr = 44100.0f;
    float press[16] = {}, pulse[16] = {}, bend[16] = {};
    float pan = 0, sculptX = 0, sculptY = 0;
    float lfoPhase = 0, volumeSmoothed = 0.6f, delaySamples = 14553.0f;
    std::vector<float> delayL, delayR;
    int delayPos = 0;
    uint32_t clock = 0;

    void noteOn (int ch, int note, int vel)
    {
        if (! params.enabled)
            return;
        Voice* voice = nullptr;
        for (auto& v : voices)
            if (v.active && v.ch == ch && v.note == note)
                voice = &v;
        if (voice == nullptr)
            for (auto& v : voices)
                if (! v.active) { voice = &v; break; }
        if (voice == nullptr)
        {
            voice = &voices[0];
            for (auto& v : voices)
                if (v.age < voice->age)
                    voice = &v;
        }
        const float level = voice->active ? voice->level : 0.0f;
        *voice = Voice();
        voice->active = voice->attacking = true;
        voice->level = level;
        voice->ch = ch;
        voice->note = note;
        voice->gain = 0.05f + 0.3f * std::pow ((float) vel / 127.0f, 1.6f);
        voice->age = ++clock;
    }

    void noteOff (int ch, int note)
    {
        for (auto& v : voices)
            if (v.active && v.ch == ch && v.note == note)
                v.releasing = true;
    }

    static float polyBlep (float t, float dt)
    {
        if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
        if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
        return 0.0f;
    }

    static float saw (float& phase, float inc)
    {
        const float v = 2.0f * phase - 1.0f - polyBlep (phase, inc);
        phase += inc;
        if (phase >= 1.0f) phase -= 1.0f;
        return v;
    }

    void renderVoice (Voice& v, float* mono, int n, float lfo)
    {
        const float semis = (float) v.note - 69.0f + bend[v.ch] + pulse[v.ch] * 0.45f * lfo;
        const float freq = std::min (440.0f * std::pow (2.0f, semis / 12.0f), sr * 0.45f);
        const float inc1 = freq * 0.99654f / sr, inc2 = freq * 1.00405f / sr, inc3 = freq * 0.5f / sr;

        const float bright = clampf (params.cutoff + std::max (press[v.ch], v.polyPress) * params.pressDepth, 0.0f, 1.0f);
        const float fc = std::min (220.0f * std::pow (9000.0f / 220.0f, bright), sr * 0.45f);
        const float g = std::tan (3.14159265f * fc / sr);
        const float k = 2.0f - 1.9f * clampf (params.resonance + sculptY * 0.6f, 0.0f, 1.0f);
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;

        const float attackStep = 1.0f / (std::max (0.001f, params.attack) * sr);
        const float decay = std::exp (-1.0f / (0.25f * sr));
        const float release = std::exp (-1.0f / (std::max (0.01f, params.release) * 0.25f * sr));

        for (int i = 0; i < n; ++i)
        {
            if (v.releasing)
                v.level *= release;
            else if (v.attacking)
            {
                v.level += attackStep;
                if (v.level >= 1.0f) { v.level = 1.0f; v.attacking = false; }
            }
            else
                v.level = 0.7f + (v.level - 0.7f) * decay;

            const float tri = 4.0f * std::fabs (v.ph3 - 0.5f) - 1.0f;
            v.ph3 += inc3;
            if (v.ph3 >= 1.0f) v.ph3 -= 1.0f;
            const float in = (saw (v.ph1, inc1) + saw (v.ph2, inc2)) * 0.5f + tri * 0.6f;

            const float v3 = in - v.ic2;
            const float v1 = a1 * v.ic1 + a2 * v3;
            const float v2 = v.ic2 + a2 * v.ic1 + a3 * v3;
            v.ic1 = 2.0f * v1 - v.ic1;
            v.ic2 = 2.0f * v2 - v.ic2;
            mono[i] += v2 * v.level * v.gain;
        }
        if (v.releasing && v.level < 1.0e-4f)
            v.active = false;
    }
};
} // namespace drift
