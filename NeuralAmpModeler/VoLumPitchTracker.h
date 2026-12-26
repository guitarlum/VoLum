#pragma once

// Autocorrelation pitch-period tracker behind the period-synchronous voices (DROP, INSTANT and the
// Octaver) in VoLumPitchVoice.h. It reads the voice's ring and keeps its own scratch.

#include "VoLumPitchKernels.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace dsp
{
namespace effect
{

class PitchTracker
{
public:
  // Period-search frequency bounds for the autocorrelation pitch estimate.
  // kPminFreq is the crux of low-string stability: the old 70 Hz floor put the
  // period of every drop-tuned / extended-range low string (drop C C2 65 Hz,
  // 7-string B1 62 Hz, 8-string F#1 46 Hz) OUT of the search range, so the
  // estimate locked to a wrong lag -> mid-cycle splices -> the audible "warps and
  // moves" detune on those strings. Lowering the floor to 40 Hz brings the whole
  // guitar range in and fixes it at ZERO latency cost (the tracker only widens its
  // history read; latency = xfade+..., independent of the search range). Measured:
  // drop C / 7-string / 8-string all go from tens/hundreds of cents of detune to
  // <=6 cents.
  // kPmaxFreq covers the 24th fret of the high E (1319 Hz). The old 600 Hz ceiling left every note
  // from the 10th fret up with no true lag to find, so the estimate settled on a multiple of the
  // period and splices jumped up to ~25 ms: the Octaver "wobble" on high notes into a high-gain amp.
  static constexpr double kPmaxFreq = 1400.0;
  static constexpr double kPminFreq = 40.0;
  // Candidates are compared by NORMALIZED correlation, and the shortest lag whose peak reaches
  // kPeakTol of the best one wins. Raw autocorrelation favours long lags on a decaying note (the older
  // half of each product is louder), which is how a pluck read 2-24 periods long. The tolerance keeps
  // multiples of the period from out-voting the period itself, and is high enough that a dominant
  // second harmonic (fundamental 0.4x its level) still reads at the fundamental.
  static constexpr double kPeakTol = 0.9;
  // Below this normalized correlation the input is treated as unvoiced and the last estimate kept.
  static constexpr double kVoicedCorr = 0.35;
  // Across an attack or a muted note's release the newest window and the lagged one differ in level
  // by hundreds of times, and normalization then lands on lags that are no note's period (INSTANT,
  // which has no splice search, clicks on them). Past this energy ratio the update keeps the last
  // estimate. 4x was too tight: a 40 ms palm-muted chug decays by ~4x across its own long lag, so a
  // chug riff never got a reading at all.
  static constexpr double kStationaryRatio = 16.0;
  // Above this sample rate, box-average the analysis window down to ~48 kHz so tracker cost stays
  // O(1) with host sample rate instead of O(sr^2). At <= 50 kHz (44.1 / 48 kHz), mDecim == 1 and
  // Estimate() executes the exact full-rate path bit-for-bit.
  static constexpr double kDecimateAboveSampleRate = 50000.0;

  static int DecimationFactorFor(double sampleRate)
  {
    if (sampleRate > kDecimateAboveSampleRate)
      return std::max(1, static_cast<int>(std::lround(sampleRate / 48000.0)));
    return 1;
  }

  struct PeriodEstimate
  {
    double period = 0.0; // the tracker's next mPeriod
    int bestLag = 0; // picked lag before refinement; 0 when the input was too quiet or unvoiced
  };

  // Allocates - call OFF the audio thread.
  void Configure(double sampleRate)
  {
    mSampleRate = sampleRate > 0.0 ? sampleRate : 0.0;
    mDecim = DecimationFactorFor(mSampleRate);
    // Size scratch for full host rate so EstimateReference() also works at high sample rates
    // without allocating; Estimate() only touches the decimated prefix when mDecim > 1.
    const int tmax = static_cast<int>(std::ceil(mSampleRate / kPminFreq));
    mPeriodScratch.assign(static_cast<size_t>(2 * tmax + 4), 0.0);
    mLagCorr.assign(static_cast<size_t>(tmax + 1), 0.0);
    mNormCorr.assign(static_cast<size_t>(tmax + 1), 0.0);
    const int dtmax =
      (mDecim > 1) ? static_cast<int>(std::ceil((mSampleRate / static_cast<double>(mDecim)) / kPminFreq)) : 0;
    mDecimScratchF.assign(dtmax > 0 ? static_cast<size_t>(2 * dtmax + 16) : 0, 0.0f);
    mLagCorrF.assign(dtmax > 0 ? static_cast<size_t>(dtmax + 16) : 0, 0.0f);
  }

  int DecimationFactor() const { return mDecim; }

  // Everything besides the ring that decides an estimate.
  bool SameShape(const PitchTracker& o) const
  {
    return mSampleRate == o.mSampleRate && mDecim == o.mDecim && mPeriodScratch.size() == o.mPeriodScratch.size()
           && mLagCorr.size() == o.mLagCorr.size() && mNormCorr.size() == o.mNormCorr.size()
           && mDecimScratchF.size() == o.mDecimScratchF.size() && mLagCorrF.size() == o.mLagCorrF.size();
  }

  // Every lag's autocorrelation lands in mLagCorr from the lag-blocked kernel, so the refinement
  // reads its neighbours instead of summing them again.
  PeriodEstimate Estimate(const std::vector<double>& buf, size_t write, unsigned long long writeCount, double previous)
  {
    if (mDecim > 1)
      return _EstimateDecimated(buf, write, writeCount, previous);

    const int tmin = std::max(2, static_cast<int>(mSampleRate / kPmaxFreq));
    const int tmax = static_cast<int>(mSampleRate / kPminFreq);
    const int L = tmax;
    const int span = tmax + L;
    if (static_cast<long long>(writeCount) < span + 2 || static_cast<int>(mPeriodScratch.size()) < span
        || static_cast<int>(mLagCorr.size()) < tmax || static_cast<int>(mNormCorr.size()) < tmax)
      return {previous, 0};
    // Integer delays: ReadRingAtDelay(k) is b[i0] * 1 + b[i1] * 0, spelled out so -0 and non-finite
    // neighbours come out the same.
    const size_t n = buf.size();
    size_t i0 = write;
    for (int k = 0; k < span; ++k)
    {
      const size_t i1 = (i0 + 1 >= n) ? 0 : i0 + 1;
      mPeriodScratch[static_cast<size_t>(k)] = buf[i0] * 1.0 + buf[i1] * 0.0;
      i0 = (i0 == 0) ? n - 1 : i0 - 1;
    }
    const double* s = mPeriodScratch.data();
    double e = 0.0;
    for (int k = 0; k < L; ++k)
    {
      const double sq = s[k] * s[k];
      e += sq;
    }
    if (e < 1e-7)
      return {previous, 0};
    double* r = mLagCorr.data();
    pitch_kernels::LagCorrelations(s, L, tmin, tmax, r);
    return _Pick(s, L, tmin, tmax, e, previous);
  }

  // The pre-blocking tracker: the oracle for Estimate and the reference for the burst test. Mul and
  // add are separate so Apple clang cannot contract them into FMAs that diverge from the blocked path
  // (see pitch_kernels::LagCorrelations).
  PeriodEstimate EstimateReference(const std::vector<double>& buf, size_t write, unsigned long long writeCount,
                                   double previous)
  {
    const int tmin = std::max(2, static_cast<int>(mSampleRate / kPmaxFreq));
    const int tmax = static_cast<int>(mSampleRate / kPminFreq);
    const int L = tmax;
    const int span = tmax + L;
    if (static_cast<long long>(writeCount) < span + 2 || static_cast<int>(mPeriodScratch.size()) < span
        || static_cast<int>(mLagCorr.size()) < tmax || static_cast<int>(mNormCorr.size()) < tmax)
      return {previous, 0};
    for (int k = 0; k < span; ++k)
      mPeriodScratch[static_cast<size_t>(k)] = pitch_kernels::ReadRingAtDelay(buf, write, static_cast<double>(k));
    double e = 0.0;
    for (int k = 0; k < L; ++k)
    {
      const double v = mPeriodScratch[static_cast<size_t>(k)];
      const double sq = v * v;
      e += sq;
    }
    if (e < 1e-7)
      return {previous, 0};
    for (int lag = tmin; lag < tmax; ++lag)
    {
      double r = 0.0;
      for (int k = 0; k < L; ++k)
      {
        const double t = mPeriodScratch[static_cast<size_t>(k)] * mPeriodScratch[static_cast<size_t>(k + lag)];
        r += t;
      }
      mLagCorr[static_cast<size_t>(lag)] = r;
    }
    return _Pick(mPeriodScratch.data(), L, tmin, tmax, e, previous);
  }

private:
  // Float lag-blocked autocorrelation used only on the > 50 kHz decimated path.
  // 4-wide SSE halves SIMD work and L1 footprint so 96/192 kHz estimates fit comfortably inside a
  // 32-frame 192 kHz block (166.7 us) while keeping <= 50 kHz double kernels 100% untouched.
  static void _LagCorrelationsFloat(const float* s, int L, int lagBegin, int lagEnd, float* r)
  {
    int lag = lagBegin;
#if defined(VOLUM_PITCH_SSE2)
    for (; lag + 16 <= lagEnd; lag += 16)
    {
      __m128 a0 = _mm_setzero_ps(), a1 = _mm_setzero_ps(), a2 = _mm_setzero_ps(), a3 = _mm_setzero_ps();
      const float* p = s + lag;
      for (int k = 0; k < L; ++k)
      {
        const __m128 x = _mm_set1_ps(s[k]);
        a0 = _mm_add_ps(a0, _mm_mul_ps(x, _mm_loadu_ps(p + k)));
        a1 = _mm_add_ps(a1, _mm_mul_ps(x, _mm_loadu_ps(p + k + 4)));
        a2 = _mm_add_ps(a2, _mm_mul_ps(x, _mm_loadu_ps(p + k + 8)));
        a3 = _mm_add_ps(a3, _mm_mul_ps(x, _mm_loadu_ps(p + k + 12)));
      }
      _mm_storeu_ps(r + lag, a0);
      _mm_storeu_ps(r + lag + 4, a1);
      _mm_storeu_ps(r + lag + 8, a2);
      _mm_storeu_ps(r + lag + 12, a3);
    }
    for (; lag + 4 <= lagEnd; lag += 4)
    {
      __m128 a = _mm_setzero_ps();
      for (int k = 0; k < L; ++k)
        a = _mm_add_ps(a, _mm_mul_ps(_mm_set1_ps(s[k]), _mm_loadu_ps(s + k + lag)));
      _mm_storeu_ps(r + lag, a);
    }
#else
    for (; lag + 8 <= lagEnd; lag += 8)
    {
      float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, a4 = 0.0f, a5 = 0.0f, a6 = 0.0f, a7 = 0.0f;
      const float* p = s + lag;
      for (int k = 0; k < L; ++k)
      {
        const float x = s[k];
        const float* q = p + k;
        a0 += x * q[0];
        a1 += x * q[1];
        a2 += x * q[2];
        a3 += x * q[3];
        a4 += x * q[4];
        a5 += x * q[5];
        a6 += x * q[6];
        a7 += x * q[7];
      }
      r[lag + 0] = a0;
      r[lag + 1] = a1;
      r[lag + 2] = a2;
      r[lag + 3] = a3;
      r[lag + 4] = a4;
      r[lag + 5] = a5;
      r[lag + 6] = a6;
      r[lag + 7] = a7;
    }
#endif
    for (; lag < lagEnd; ++lag)
    {
      float a = 0.0f;
      for (int k = 0; k < L; ++k)
        a += s[k] * s[k + lag];
      r[lag] = a;
    }
  }

  // Box-averaged decimation path for sample rates above kDecimateAboveSampleRate (> 50 kHz).
  // Reduces the analysis window to ~48 kHz using pre-allocated scratch (zero RT allocations),
  // runs normalized autocorrelation + parabolic refinement, and scales the lag back.
  PeriodEstimate _EstimateDecimated(const std::vector<double>& buf, size_t write, unsigned long long writeCount,
                                    double previous)
  {
    const int decim = mDecim;
    const double dsr = mSampleRate / static_cast<double>(decim);
    const int tmin = std::max(2, static_cast<int>(dsr / kPmaxFreq));
    const int tmax = static_cast<int>(dsr / kPminFreq);
    const int L = tmax;
    const int span = tmax + L;
    const long long hostSpan = static_cast<long long>(span) * static_cast<long long>(decim);
    const size_t n = buf.size();
    if (n == 0 || tmax <= tmin + 1 || static_cast<long long>(writeCount) < hostSpan + 2
        || static_cast<long long>(n) < hostSpan || static_cast<int>(mPeriodScratch.size()) < span
        || static_cast<int>(mDecimScratchF.size()) < span || static_cast<int>(mLagCorrF.size()) < tmax
        || static_cast<int>(mLagCorr.size()) < tmax || static_cast<int>(mNormCorr.size()) < tmax)
      return {previous, 0};

    const double invDecim = 1.0 / static_cast<double>(decim);
    size_t i0 = (write < n) ? write : (write % n);
    double* s = mPeriodScratch.data();
    for (int k = 0; k < span; ++k)
    {
      double acc = 0.0;
      for (int m = 0; m < decim; ++m)
      {
        acc += buf[i0];
        i0 = (i0 == 0) ? n - 1 : i0 - 1;
      }
      s[k] = acc * invDecim;
    }

    double e = 0.0;
    for (int k = 0; k < L; ++k)
    {
      const double sq = s[k] * s[k];
      e += sq;
    }
    if (!(e >= 1e-7) || !std::isfinite(e))
      return {previous, 0};

    // RMS-normalize into float scratch so the float autocorrelation cannot overflow or underflow
    // across arbitrary signal levels while keeping normalized correlation scale-invariant.
    const double invRms = 1.0 / std::sqrt(e);
    float* sf = mDecimScratchF.data();
    double eScaled = 0.0;
    for (int k = 0; k < span; ++k)
    {
      const double scaledV = s[k] * invRms;
      if (!std::isfinite(scaledV))
        return {previous, 0};
      const double clamped = std::clamp(scaledV, -1e15, 1e15);
      const float fv = static_cast<float>(clamped);
      sf[k] = fv;
      const double dv = static_cast<double>(fv);
      s[k] = dv;
      if (k < L)
        eScaled += dv * dv;
    }
    if (!(eScaled > 1e-12) || !std::isfinite(eScaled))
      return {previous, 0};

    float* rf = mLagCorrF.data();
    _LagCorrelationsFloat(sf, L, tmin, tmax, rf);
    double* r = mLagCorr.data();
    for (int lag = tmin; lag < tmax; ++lag)
      r[lag] = static_cast<double>(rf[lag]);

    const PeriodEstimate est = _Pick(s, L, tmin, tmax, eScaled, previous / static_cast<double>(decim));
    if (est.bestLag <= 0 || !std::isfinite(est.period))
      return {previous, 0};
    const double scaled = est.period * static_cast<double>(decim);
    if (!std::isfinite(scaled) || scaled <= 2.0)
      return {previous, 0};
    return {scaled, est.bestLag * decim};
  }

  // Normalize mLagCorr over [tmin, tmax) by the energy of both windows, then take the shortest lag
  // that is a local peak within kPeakTol of the best. Shared by both paths so the oracle stays exact.
  PeriodEstimate _Pick(const double* s, int L, int tmin, int tmax, double e, double previous)
  {
    const double* r = mLagCorr.data();
    double* nc = mNormCorr.data();
    double eLag = 0.0;
    for (int k = 0; k < L; ++k)
    {
      const double sq = s[k + tmin] * s[k + tmin];
      eLag += sq;
    }
    double best = 0.0;
    for (int lag = tmin; lag < tmax; ++lag)
    {
      if (lag > tmin)
      {
        // Slide the lagged window one sample older: mul and add kept apart (see LagCorrelations).
        const double sqIn = s[lag + L - 1] * s[lag + L - 1];
        const double sqOut = s[lag - 1] * s[lag - 1];
        eLag += sqIn;
        eLag -= sqOut;
      }
      const double denom = e * std::max(eLag, 1e-18);
      nc[lag] = r[lag] / std::sqrt(denom);
      if (nc[lag] > best)
        best = nc[lag];
    }
    if (best < kVoicedCorr)
      return {previous, 0};
    const double peakFloor = kPeakTol * best;
    int bestLag = 0;
    for (int lag = tmin + 1; lag < tmax - 1; ++lag)
    {
      if (nc[lag] >= peakFloor && nc[lag] >= nc[lag - 1] && nc[lag] >= nc[lag + 1])
      {
        bestLag = lag;
        break;
      }
    }
    if (bestLag <= 0)
      return {previous, 0};
    double eAt = 0.0;
    for (int k = 0; k < L; ++k)
    {
      const double sq = s[k + bestLag] * s[k + bestLag];
      eAt += sq;
    }
    if (!std::isfinite(eAt) || eAt > kStationaryRatio * e || e > kStationaryRatio * eAt)
      return {previous, 0};
    double refined = static_cast<double>(bestLag);
    const double nm = nc[bestLag - 1];
    const double np = nc[bestLag + 1];
    const double curve = nm + np - 2.0 * nc[bestLag];
    if (std::abs(curve) > 1e-12)
      refined = bestLag + 0.5 * (nm - np) / curve;
    return {std::isfinite(refined) && refined > 2.0 ? refined : previous, bestLag};
  }

  double mSampleRate = 0.0;
  int mDecim = 1;
  std::vector<double> mPeriodScratch;
  std::vector<double> mLagCorr; // autocorrelation per lag, indexed by lag
  std::vector<double> mNormCorr; // mLagCorr normalized by both windows' energy, indexed by lag
  std::vector<float> mDecimScratchF; // RMS-normalized decimated window (> 50 kHz only)
  std::vector<float> mLagCorrF; // float autocorrelation per lag (> 50 kHz only)
};

} // namespace effect
} // namespace dsp
