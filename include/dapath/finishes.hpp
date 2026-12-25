#pragma once

#include "dapath/gdr2.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace dapath {

// Rank candidates before testing. A smoother tape is only a proposal until GD
// clears with its inputs. Keep the unedited route as the final fallback.
class FinishChoices {
    using Tape = std::vector<gdr2::Input>;
    enum class Edit { Join, Lengthen, Drop };
    struct Choice {
        Tape tape;
        std::uint64_t cost;
    };
    std::vector<Choice> pending_;
    std::size_t total_ = 0;
    // A long 10,000 CPS replay can contain millions of events. Bound the
    // extra memory independently of the original, which is moved, never copied.
    static constexpr std::size_t maxDraft = 250'000;

    static std::size_t channel(const gdr2::Input& e) {
        return (e.player2 ? 3 : 0) + e.button - 1;
    }

    static Tape edit(const Tape& original, std::uint64_t finish, Edit kind) {
        Tape out;
        out.reserve((std::min)(original.size(), maxDraft));
        std::array<bool, 6> skip{};
        std::array<std::uint64_t, 6> pressed{};
        bool reorder = false;
        for (std::size_t i = 0; i < original.size(); ++i) {
            auto e = original[i];
            const auto c = channel(e);
            if (skip[c]) {
                skip[c] = false;
                continue;
            }
            if (e.down) pressed[c] = e.frame;
            if ((kind == Edit::Drop && e.down) ||
                (kind != Edit::Drop && !e.down && e.button == 1)) {
                // Inputs for a second player or for movement may be interleaved.
                auto j = i + 1;
                while (j < original.size() && channel(original[j]) != c) ++j;
                const auto next = j == original.size() ? finish : original[j].frame;
                if (kind == Edit::Lengthen) {
                    // Preserve the takeoff and leave room before the next press.
                    const auto release = pressed[c] + 18;
                    if (e.frame < release && release + 8 <= next) {
                        e.frame = release;
                        reorder = true;
                    }
                } else if (j < original.size() && next - e.frame <= (kind == Edit::Join ? 8 : 4)) {
                    // Join rapid taps into a hold, or remove a brief pulse
                    // (including a left/right correction) as a separate try.
                    skip[c] = true;
                    continue;
                }
            }
            if (out.size() >= maxDraft) return {};
            out.push_back(e);
        }
        if (reorder) {
            std::stable_sort(out.begin(), out.end(), [](auto const& a, auto const& b) {
                if (a.frame != b.frame) return a.frame < b.frame;
                return a.player2 < b.player2;
            });
        }
        return out;
    }

public:
    // Fewer transitions and longer holds/gaps are preferred. Never impose a
    // minimum timing on the search or reject the only successful route.
    static std::uint64_t roughness(const Tape& tape) {
        std::array<std::uint64_t, 6> last{};
        std::array<bool, 6> seen{};
        std::uint64_t cost = tape.size() * 8;
        for (const auto& e : tape) {
            const auto c = channel(e);
            const std::uint64_t target = e.button == 1 ? 18 : 10;
            const auto gap = e.frame - last[c];
            if (seen[c] && gap < target) cost += (target - gap) * (target - gap);
            last[c] = e.frame;
            seen[c] = true;
        }
        return cost;
    }

    void prepare(Tape& original, std::uint64_t finish, std::size_t trialsLeft,
                 std::vector<Tape> flightTrials = {}) {
        pending_.clear();
        if (trialsLeft && !original.empty() && std::none_of(original.begin(), original.end(),
                [](const auto& e) { return e.subframe != 0; })) {
            const auto baseline = roughness(original);
            auto consider = [&](Tape tape) {
                const auto score = roughness(tape);
                if (score >= baseline || std::any_of(pending_.begin(), pending_.end(),
                    [&](auto const& prior) { return prior.tape == tape; })) return;
                pending_.push_back({std::move(tape), score});
            };
            for (auto& tape : flightTrials) consider(std::move(tape));
            if (flightTrials.empty()) {
                for (auto kind : {Edit::Join, Edit::Lengthen, Edit::Drop}) {
                    // Large tapes get one streaming attempt to remove burst spam.
                    if (original.size() > maxDraft && kind != Edit::Join) break;
                    auto tape = edit(original, finish, kind);
                    if (tape.empty() && (kind != Edit::Drop || original.size() > maxDraft)) continue;
                    consider(std::move(tape));
                }
            }
            std::stable_sort(pending_.begin(), pending_.end(),
                [](auto const& a, auto const& b) { return a.cost < b.cost; });
            if (pending_.size() > trialsLeft) pending_.resize(trialsLeft);
        }
        pending_.push_back({std::move(original), 0});
        std::reverse(pending_.begin(), pending_.end());
        total_ = pending_.size();
    }

    // A failed route needs alternatives even if the tap costs more than a
    // hold. Keep the original last so normal repairs see its own death.
    void retry(Tape original, std::vector<Tape> trials) {
        pending_.clear();
        pending_.push_back({std::move(original), 0});
        for (auto it = trials.rbegin(); it != trials.rend(); ++it)
            pending_.push_back({std::move(*it), 0});
        total_ = pending_.size();
    }

    bool available() const { return !pending_.empty(); }
    std::size_t current() const { return total_ - pending_.size(); }
    std::size_t total() const { return total_; }
    void take(Tape& tape) {
        tape = std::move(pending_.back().tape);
        pending_.pop_back();
    }
};

} // namespace dapath
