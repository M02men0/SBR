#pragma once
#include <math.h>

namespace smartknob {
inline int clicksPerTurn = 16;
inline float peakVolts = 0.99f;
inline float damping = 0.01f;
inline float neutralHalfDegrees = 0;
inline float springPeakVolts = 0.90f;
inline float springTravelDegrees = 60;
inline float springDamping = 0.06f;

// Wire units: counts, millivolts, milli-V/(rad/s), degrees.
inline bool tune(int key, int value) {
    constexpr int low[] = {2, 0, 0, 0, 0, 10, 10};
    constexpr int high[] = {48, 1000, 100, 90, 1000, 180, 150};
    if (key < 0 || key >= 7 || value < low[key] || value > high[key]) return false;
    switch (key) {
        case 0: clicksPerTurn = value; break;
        case 1: peakVolts = value / 1000.f; break;
        case 2: damping = value / 1000.f; break;
        case 3: neutralHalfDegrees = value; break;
        case 4: springPeakVolts = value / 1000.f; break;
        case 5: springTravelDegrees = value; break;
        case 6: springDamping = value / 1000.f; break;
    }
    return true;
}

inline float springVoltage(float offset, float velocity) {
    float degrees = fabsf(offset) * (180.0f / 3.14159265f);
    float fraction = fmaxf(0, degrees - neutralHalfDegrees) / springTravelDegrees;
    // Limit the spring first so damping still slows the return from large offsets.
    float pull = -copysignf(springPeakVolts * fminf(1, fraction), offset);
    // Ease braking on return, blending back to full damping in the last 10 degrees.
    float brake = springDamping;
    if (offset * velocity < 0) brake *= 1 - 0.5f * fminf(1, degrees / 10.0f);
    return fminf(springPeakVolts, fmaxf(-springPeakVolts, pull - brake * velocity));
}

// In motor coordinates, pull toward each click and release at the midpoint.
inline float voltage(float displacement, float velocity) {
    // Steepen the snap between clicks without a discontinuous torque step.
    float wave = sinf(clicksPerTurn * displacement);
    float spring = -peakVolts * wave * (1.5f - 0.5f * wave * wave);
    return fminf(peakVolts, fmaxf(-peakVolts, spring - damping * velocity));
}
}
