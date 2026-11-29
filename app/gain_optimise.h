#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

// "Optimise gain": steps through the radio's gain range while the beacon is received, averages its MER on every step, and takes the
// lowest gain that is practically as good as the best one (less gain leaves more room before the radio overloads).
// Only decides; the receiver control loop applies the gain and feeds it the beacon's MER.
class GainOptimiser {
public:
    static constexpr double kSettleSeconds = 1.5, kMeasureSeconds = 3;
    static constexpr double kEnoughDb = .3;      // this close to the best MER counts as just as good
    static constexpr int kLooks = 3;             // fewer MER values on a step: the beacon was not really received there

    void start(double now, double minimum, double maximum) {
        gains_.clear(); mer_.clear();
        for (double part : {.30, .38, .46, .54, .62, .70, .78, .86, .94}) {
            const double gain = std::round(minimum + part * (maximum - minimum));
            if (gains_.empty() || gain != gains_.back()) gains_.push_back(gain);
        }
        active_ = true; ok_ = false;
        begin(now);
    }
    void cancel() { active_ = false; ok_ = false; }
    bool active() const { return active_; }
    int step() const { return (int)mer_.size() + 1; }
    int steps() const { return (int)gains_.size(); }
    // 0..1 over the whole run
    double progress(double now) const {
        if (!active_) return 1;
        return (mer_.size() + std::min(1.0, std::max(0.0, (now - since_) / (kSettleSeconds + kMeasureSeconds)))) / gains_.size();
    }
    double gain() const { return gains_.empty() ? 0 : gains_[std::min(mer_.size(), gains_.size() - 1)]; }   // the gain of this step
    bool ok() const { return ok_; }              // after the last step: a gain was found
    double chosenGain() const { return chosenGain_; }
    double chosenMer() const { return chosenMer_; }

    // measured: `mer` is a new value of the locked beacon. True when this step is over: apply gain() next, or, no longer active, see ok().
    bool update(double now, bool measured, double mer, bool overload) {
        if (!active_ || now - since_ < kSettleSeconds) return false;
        if (overload) spoiled_ = true;
        if (measured && std::isfinite(mer)) { sum_ += mer; ++looks_; }
        if (now - since_ < kSettleSeconds + kMeasureSeconds) return false;
        mer_.push_back(!spoiled_ && looks_ >= kLooks ? sum_ / looks_ : std::nan(""));
        if (mer_.size() < gains_.size()) { begin(now); return true; }
        active_ = false;
        double best = -1000;
        for (double value : mer_) if (std::isfinite(value)) best = std::max(best, value);
        for (size_t i = 0; i < mer_.size(); ++i)   // from the lowest gain up
            if (std::isfinite(mer_[i]) && mer_[i] >= best - kEnoughDb) { chosenGain_ = gains_[i]; chosenMer_ = mer_[i]; ok_ = true; break; }
        return true;
    }

private:
    void begin(double now) { since_ = now; sum_ = 0; looks_ = 0; spoiled_ = false; }
    std::vector<double> gains_, mer_;
    bool active_ = false, ok_ = false, spoiled_ = false;
    double since_ = 0, sum_ = 0, chosenGain_ = 0, chosenMer_ = 0;
    int looks_ = 0;
};
