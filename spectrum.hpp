#pragma once
#include "sensor.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

using Complex = std::complex<double>;
using Spectrum = std::array<double, block/2 + 1>;
constexpr double tau = 2 * std::numbers::pi;
constexpr double spacing = double(rate) / block;

inline void fft(std::array<Complex, block>& x) {
    static_assert((block & (block-1)) == 0);
    for (unsigned i=1, j=0; i<block; ++i) {
        unsigned bit = block/2;
        while (j & bit) { j ^= bit; bit >>= 1; }
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (unsigned width=2; width<=block; width*=2) {
        Complex step = std::polar(1., -tau/width);
        for (unsigned i=0; i<block; i+=width) {
            Complex w = 1.;
            for (unsigned j=i; j<i+width/2; ++j) {
                auto a = x[j], b = w*x[j+width/2];
                x[j] = a+b;
                x[j+width/2] = a-b;
                w *= step;
            }
        }
    }
}

// One-sided power per bin, summed across axes and averaged over windows.
inline Spectrum analyze(const std::vector<Sample>& data) {
    if (data.size() < block) throw std::runtime_error("Need at least 2048 samples");
    Spectrum power{};
    unsigned windows = 0;
    for (size_t start=0; start+block<=data.size(); start+=block/2) {
        ++windows;
        for (unsigned axis=0; axis<3; ++axis) {
            double mean = 0, energy = 0;
            for (unsigned i=0; i<block; ++i) mean += data[start+i][axis]/block;
            std::array<Complex, block> x{};
            for (unsigned i=0; i<block; ++i) {
                double w = .5 - .5*std::cos(tau*i/block);
                energy += w*w;
                x[i] = w*(data[start+i][axis]-mean);
            }
            fft(x);
            for (unsigned k=0; k<power.size(); ++k)
                power[k] += std::norm(x[k]) * (k && k<block/2 ? 2 : 1) / (block*energy);
        }
    }
    for (auto& v : power) v /= windows;
    return power;
}

inline double band(const Spectrum& p, double hz, double radius=1.2) {
    double sum = 0;
    for (unsigned k=0; k<p.size(); ++k)
        if (std::abs(k*spacing-hz)<=radius) sum += p[k];
    return std::sqrt(sum);
}
