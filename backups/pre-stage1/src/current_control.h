#pragma once
#include <cmath>

namespace foc {
constexpr float maxIq = 0.30f;  // Peak q-axis amps, not supply current
constexpr float alignmentVolts = 0.55f;

inline float limit(float value, float bound) {
    return fmaxf(-bound, fminf(bound, value));
}

// Identify current channels relative to the commanded PWM order, not wire colors.
enum class Mapping { unknown, AB, AC };

struct PhaseCheck {
    float dot[2][3]{}, energy[2]{}, basis[3]{};
    unsigned count = 0;

    void add(float angle, float a, float second) {
        const float expected[] = {cosf(angle), cosf(angle - 2.0943951f), cosf(angle - 4.1887902f)};
        const float measured[] = {a, second};
        for (int phase = 0; phase < 3; ++phase) {
            basis[phase] += expected[phase] * expected[phase];
            for (int i = 0; i < 2; ++i) dot[i][phase] += measured[i] * expected[phase];
        }
        for (int i = 0; i < 2; ++i) energy[i] += measured[i] * measured[i];
        ++count;
    }

    float match(int input, int phase) const {
        const float norm = sqrtf(energy[input] * basis[phase]);
        return norm > 0 ? dot[input][phase] / norm : 0;
    }

    float amplitude(int input, int phase) const {
        return basis[phase] > 0 ? dot[input][phase] / basis[phase] : 0;
    }

    bool fits(int input, int phase) const {
        const float peak = amplitude(input, phase);
        return count >= 60 && basis[phase] >= count * 0.3f &&
               peak >= 0.10f && peak <= 0.50f && match(input, phase) >= 0.80f;
    }

    Mapping mapping() const {
        if (!fits(0, 0)) return Mapping::unknown;
        const bool b = fits(1, 1), c = fits(1, 2);
        if (b == c) return Mapping::unknown;
        return b ? Mapping::AB : Mapping::AC;
    }

    bool valid() const { return mapping() != Mapping::unknown; }

    const char *issue(int i) const {
        if (count < 60) return "incomplete sweep";
        if (fits(i, i) || (i == 1 && fits(1, 2))) return nullptr;
        if (energy[i] < count * 0.005f) return "weak/no response";
        if (match(i, i) < -0.80f) return "opposite polarity";
        if (fabsf(match(i, 1-i)) > 0.80f) return "tracks other phase";
        return "check amplitude or waveform";
    }
};

// Raw sample order is GPIO0, GPIO1, then the unmeasured phase.
inline float phaseB(Mapping mapping, const float *samples) {
    return mapping == Mapping::AC ? samples[2] : samples[1];
}
struct CurrentLoop {
    float speedI = 0, dI = 0, qI = 0;
    float id = 0, iq = 0, target = 0, vd = 0, vq = 0;

    void update(float speedError, float sampleAngle, float a, float b,
                float dt, float voltageLimit, float iqLimit = maxIq) {
        // Clarke and Park: rotor angle increases in the A -> B direction.
        const float beta = (a + 2 * b) * 0.57735027f;
        const float c = cosf(sampleAngle), s = sinf(sampleAngle);
        const float filter = dt / (0.002f + dt);
        id += filter * (a * c + beta * s - id);
        iq += filter * (beta * c - a * s - iq);

        // Velocity PI requests torque current. Freeze windup at either limit.
        const float demand = 0.006f * speedError + speedI;
        const bool voltageLimited = hypotf(vd, vq) >= voltageLimit * 0.999f;
        if ((fabsf(demand) < iqLimit && !voltageLimited) || speedError * speedI < 0)
            speedI = limit(speedI + 0.045f * speedError * dt, iqLimit);
        target = limit(0.006f * speedError + speedI, iqLimit);

        // Inner PI loops: Id target zero, Iq target signed. Back-calculate
        // both integrators from the same vector saturation, not per-axis clips.
        const float ed = -id, eq = target - iq;
        const float d = 0.6f * ed + dI, q = 0.6f * eq + qI;
        const float scale = voltageLimit / fmaxf(voltageLimit, hypotf(d, q));
        vd = scale * d;
        vq = scale * q;
        dI = limit(dI + dt * (180 * ed + 200 * (vd - d)), voltageLimit);
        qI = limit(qI + dt * (180 * eq + 200 * (vq - q)), voltageLimit);
    }
};
} // namespace foc
