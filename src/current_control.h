#pragma once
#include <cmath>

namespace foc {
constexpr float maxIq = 0.30f;  // Peak q-axis amps, not supply current
constexpr float alignmentVolts = 0.70f;

inline float limit(float value, float bound) {
    return fmaxf(-bound, fminf(bound, value));
}

// Compare each sensor with its own commanded sinusoid over a full sweep.
// A swapped, inverted or disconnected channel must not close the loop.
struct PhaseCheck {
    float dot[2]{}, cross[2]{}, energy[2]{}, basis[2]{};
    unsigned count = 0;

    void add(float angle, float a, float b) {
        const float expected[] = {cosf(angle), cosf(angle - 2.0943951f)};
        const float measured[] = {a, b};
        for (int i = 0; i < 2; ++i) {
            dot[i] += measured[i] * expected[i];
            cross[i] += measured[i] * expected[1-i];
            energy[i] += measured[i] * measured[i];
            basis[i] += expected[i] * expected[i];
        }
        ++count;
    }

    float match(int input, int phase) const {
        const float norm = sqrtf(energy[input] * basis[phase]);
        return norm > 0 ? (input == phase ? dot[input] : cross[input]) / norm : 0;
    }

    const char *issue(int i) const {
        if (count < 60 || basis[i] < count * 0.3f) return "incomplete sweep";
        if (dot[i] < 0.10f * basis[i] && energy[i] < count * 0.005f) return "weak/no response";
        if (match(i, i) < -0.80f) return "opposite polarity";
        if (fabsf(match(i, 1-i)) > 0.80f && match(i, i) < 0.80f)
            return "tracks other phase";
        if (dot[i] < 0.10f * basis[i]) return "low in-phase current";
        if (dot[i] > 0.50f * basis[i]) return "high in-phase current";
        if (match(i, i) < 0.80f) return "poor waveform match";
        return nullptr;
    }

    bool valid() const {
        return !issue(0) && !issue(1);
    }
};

struct CurrentLoop {
    float speedI = 0, dI = 0, qI = 0;
    float id = 0, iq = 0, target = 0, vd = 0, vq = 0;

    void update(float speedError, float sampleAngle, float a, float b,
                float dt, float voltageLimit) {
        // Clarke and Park: rotor angle increases in the A -> B direction.
        const float beta = (a + 2 * b) * 0.57735027f;
        const float c = cosf(sampleAngle), s = sinf(sampleAngle);
        const float filter = dt / (0.002f + dt);
        id += filter * (a * c + beta * s - id);
        iq += filter * (beta * c - a * s - iq);

        // Velocity PI requests torque current. Freeze windup at either limit.
        const float demand = 0.006f * speedError + speedI;
        const bool voltageLimited = hypotf(vd, vq) >= voltageLimit * 0.999f;
        if ((fabsf(demand) < maxIq && !voltageLimited) || speedError * speedI < 0)
            speedI = limit(speedI + 0.045f * speedError * dt, maxIq);
        target = limit(0.006f * speedError + speedI, maxIq);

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
