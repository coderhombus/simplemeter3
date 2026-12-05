#include "KWeighting.h"

#include <cmath>

namespace asx::dsp
{
KWeighting KWeighting::forSampleRate (double fs) noexcept
{
    constexpr double pi = 3.14159265358979323846;
    KWeighting k;

    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (pi * f0 / fs);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        k.shelfB[0] = (Vh + Vb * K / Q + K * K) / a0;
        k.shelfB[1] = 2.0 * (K * K - Vh) / a0;
        k.shelfB[2] = (Vh - Vb * K / Q + K * K) / a0;
        k.shelfA[0] = 1.0;
        k.shelfA[1] = 2.0 * (K * K - 1.0) / a0;
        k.shelfA[2] = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (pi * f0 / fs);
        const double a0 = 1.0 + K / Q + K * K;
        k.hpB[0] = 1.0;
        k.hpB[1] = -2.0;
        k.hpB[2] = 1.0;
        k.hpA[0] = 1.0;
        k.hpA[1] = 2.0 * (K * K - 1.0) / a0;
        k.hpA[2] = (1.0 - K / Q + K * K) / a0;
    }
    return k;
}

double KWeightingState::sumOfSquares (const KWeighting& f, const float* x, int count) noexcept
{
    double a = s1, b = s2, c = h1, d = h2, sum = 0.0;
    for (int i = 0; i < count; ++i)
    {
        double in = static_cast<double> (x[i]);
        if (! std::isfinite (in))
            in = 0.0;
        const double y = f.shelfB[0] * in + a;
        a = f.shelfB[1] * in - f.shelfA[1] * y + b;
        b = f.shelfB[2] * in - f.shelfA[2] * y;
        const double z = f.hpB[0] * y + c;
        c = f.hpB[1] * y - f.hpA[1] * z + d;
        d = f.hpB[2] * y - f.hpA[2] * z;
        sum += z * z;
    }
    // Flush denormals in the state (silence after a signal).
    auto flush = [] (double v) { return std::abs (v) < 1.0e-30 ? 0.0 : v; };
    s1 = flush (a);
    s2 = flush (b);
    h1 = flush (c);
    h2 = flush (d);
    return sum;
}
} // namespace asx::dsp
