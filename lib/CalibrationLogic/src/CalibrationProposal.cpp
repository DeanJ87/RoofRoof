#include "CalibrationProposal.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "Config.h"
#include "MotionProfile.h"

// Spec 016: the proposal (research R5 speed and margin, R7 thresholds).

namespace SQM
{
    namespace Calib
    {
        namespace
        {
            std::string format(const char *pattern, ...)
            {
                char text[192];
                va_list args;
                va_start(args, pattern);
                std::vsnprintf(text, sizeof(text), pattern, args);
                va_end(args);
                return text;
            }

            const char *endText(Roof::End end)
            {
                return end == Roof::End::Open ? "open" : "closed";
            }

            double disagreement(double a, double b)
            {
                const double mean = (a + b) / 2.0;
                return mean > 0.0 ? std::fabs(a - b) / mean : 0.0;
            }

            // The measured legs of one duty: slow (false) or top (true).
            uint8_t pairOf(const Measurements &m, bool top, const MeasuredLeg *out[2])
            {
                uint8_t n = 0;
                for (uint8_t i = 0; i < m.legCount && n < 2; ++i)
                {
                    const bool isTop = m.legs[i].kind == LegKind::TopOpen || m.legs[i].kind == LegKind::TopClose;
                    if (isTop == top)
                        out[n++] = &m.legs[i];
                }
                return n;
            }

            // Why the speed can't be trusted ("" when it can), with a warning for a mild disagreement.
            Problem checkLegs(const Measurements &m, std::vector<Problem> &warnings)
            {
                for (uint8_t i = 0; i < m.legCount; ++i)
                    if (m.legs[i].drivenMs < MIN_MEASURED_LEG_MS || !(m.legs[i].dutyMs > 0.0f))
                        return Problem{
                            "legTooShort",
                            format(
                                "The %s took %.1f s, too short for a full travel (at least %.0f s)",
                                legName(m.legs[i].kind),
                                m.legs[i].drivenMs / 1000.0,
                                MIN_MEASURED_LEG_MS / 1000.0)};
                for (bool top : {false, true})
                {
                    const MeasuredLeg *pair[2] = {nullptr, nullptr};
                    if (pairOf(m, top, pair) < 2)
                        continue;
                    const double a = legSpeed(*pair[0], m.travelMm);
                    const double b = legSpeed(*pair[1], m.travelMm);
                    const double d = disagreement(a, b);
                    const std::string text = format(
                        "The %s and %s imply %.1f and %.1f mm/s (%.0f %% apart)",
                        legName(pair[0]->kind),
                        legName(pair[1]->kind),
                        a,
                        b,
                        d * 100.0);
                    if (d > MAX_LEG_DISAGREEMENT)
                        return Problem{
                            "legsDisagree",
                            text +
                                format(", more than %.0f %%: something slipped or a magnet was read early", MAX_LEG_DISAGREEMENT * 100.0)};
                    if (d > WARN_LEG_DISAGREEMENT)
                        warnings.push_back(Problem{"directionsDiffer", text});
                }
                return Problem{};
            }

            bool isTop(const MeasuredLeg &leg)
            {
                return leg.kind == LegKind::TopOpen || leg.kind == LegKind::TopClose;
            }

            // The speed a leg measured, compared with the proposal's: the slow legs'
            // average speed, or the full speed a top-duty leg implies.
            double impliedSpeed(const MeasuredLeg &leg, const Measurements &m, const Roof::Settings &old, float slow)
            {
                return isTop(leg) ? topLegFullSpeed(leg, m.travelMm, slow, old.slowDutyPercent) : legAverageSpeed(leg, m.travelMm);
            }

            // The most a measured leg took longer than the proposed speeds predict for it.
            double shortfallMs(const Measurements &m, const Roof::Settings &old, float speed, float slow)
            {
                double worst = 0.0;
                for (uint8_t i = 0; i < m.legCount; ++i)
                {
                    const MeasuredLeg &leg = m.legs[i];
                    const double reference = isTop(leg) ? speed : slow;
                    const double predicted = leg.drivenMs * impliedSpeed(leg, m, old, slow) / reference;
                    worst = std::max(worst, leg.drivenMs - predicted);
                }
                return worst;
            }

            uint32_t marginSeconds(const Measurements &m, const Roof::Settings &old, float speed, float slow)
            {
                Roof::Settings s = old;
                s.speedMmPerSecond = speed;
                s.slowSpeedMmPerSecond = slow;
                s.slowSpeedDutyPercent = old.slowDutyPercent;
                s.travelMm = m.travelMm;
                const double move = Roof::expectedMoveMs(s, static_cast<float>(m.travelMm));
                double ms = std::max<double>(MIN_PROPOSED_MARGIN_MS, MARGIN_MOVE_FRACTION * move);
                ms = std::max(ms, MARGIN_SHORTFALL_FACTOR * shortfallMs(m, old, speed, slow) + MARGIN_SHORTFALL_EXTRA_MS);
                const uint32_t seconds = static_cast<uint32_t>(std::ceil(ms / 1000.0));
                return std::min(RoofConfig::MAX_TIMEOUT_MARGIN_SECONDS, std::max(RoofConfig::MIN_TIMEOUT_MARGIN_SECONDS, seconds));
            }

            double rounded(double value)
            {
                return std::round(value * 10.0) / 10.0;
            }

            Problem outOfRange(const char *what, double speed)
            {
                return Problem{
                    "outOfRange",
                    format(
                        "The measured %s %.1f mm/s is outside %.0f-%.0f mm/s",
                        what,
                        speed,
                        RoofConfig::MIN_SPEED_MM_PER_SECOND,
                        RoofConfig::MAX_SPEED_MM_PER_SECOND)};
            }

            bool inSpeedRange(double speed)
            {
                return speed >= RoofConfig::MIN_SPEED_MM_PER_SECOND && speed <= RoofConfig::MAX_SPEED_MM_PER_SECOND;
            }

            // The full speed: from the top-duty legs (affine from the slow speed),
            // else extrapolated from the slow speed in proportion to the duty, with a warning.
            double fullSpeed(const Measurements &m, const Roof::Settings &old, float slow, std::vector<Problem> &warnings)
            {
                const MeasuredLeg *top[2] = {nullptr, nullptr};
                const uint8_t n = pairOf(m, true, top);
                double sum = 0.0;
                for (uint8_t i = 0; i < n; ++i)
                    sum += topLegFullSpeed(*top[i], m.travelMm, slow, old.slowDutyPercent);
                if (n > 0)
                    return rounded(sum / n);
                warnings.push_back(
                    Problem{
                        "fullSpeedEstimated",
                        format(
                            "No top-duty pass: the full speed is the slow speed scaled from %u %% to 100 %%, which a heavy roof doesn't "
                            "reach; run the top-duty pass to measure it",
                            static_cast<unsigned>(old.slowDutyPercent))});
                return rounded(slow * 100.0 / std::max<uint8_t>(old.slowDutyPercent, 1));
            }

            void proposeSpeed(const Measurements &m, const Roof::Settings &old, Proposal &p)
            {
                p.speedProblem = checkLegs(m, p.warnings);
                if (!p.speedProblem.reason.empty())
                    return;
                const MeasuredLeg *slowLegs[2] = {nullptr, nullptr};
                const uint8_t n = pairOf(m, false, slowLegs);
                if (n == 0)
                {
                    p.speedProblem = Problem{"legTooShort", "No full travel was measured"};
                    return;
                }
                double sum = 0.0;
                for (uint8_t i = 0; i < n; ++i)
                    sum += legAverageSpeed(*slowLegs[i], m.travelMm);
                const float slow = static_cast<float>(rounded(sum / n));
                if (!inSpeedRange(slow))
                {
                    p.speedProblem = outOfRange("slow speed", slow);
                    return;
                }
                std::vector<Problem> notes;
                const float speed = static_cast<float>(std::max<double>(slow, fullSpeed(m, old, slow, notes)));
                if (!inSpeedRange(speed))
                {
                    p.speedProblem = outOfRange("speed", speed);
                    return;
                }
                p.warnings.insert(p.warnings.end(), notes.begin(), notes.end());
                p.speed = true;
                p.speedMmPerSecond = speed;
                p.slowSpeedMmPerSecond = slow;
                p.timeoutMarginSeconds = marginSeconds(m, old, speed, slow);
            }

            struct Window
            {
                double lo;
                double hi;
            };

            // The thresholds' range, clipped to RoofConfig's.
            Window clipped(Window w)
            {
                return Window{std::max<double>(w.lo, RoofConfig::MIN_HALL_COUNTS), std::min<double>(w.hi, RoofConfig::MAX_HALL_COUNTS)};
            }

            double restMargin(const Stats &rest)
            {
                return std::max(MIN_REST_MARGIN_COUNTS, REST_MARGIN_SIGMAS * rest.sigma());
            }

            Problem samePole(const Measurements &m, bool high)
            {
                return Problem{
                    "samePole",
                    format(
                        "Both ends read %s (closed %.0f, open %.0f counts; in between %.0f): the magnets face the sensor with the same "
                        "pole",
                        high ? "high" : "low",
                        m.closedRest.mean(),
                        m.openRest.mean(),
                        m.between.mean())};
            }

            // An end too close to the in-between level, or "" when both are clear.
            Problem weakEnd(const Measurements &m)
            {
                const double between = m.between.mean();
                for (Roof::End end : {Roof::End::Closed, Roof::End::Open})
                {
                    const Stats &rest = end == Roof::End::Closed ? m.closedRest : m.openRest;
                    const double separation = std::fabs(rest.mean() - between);
                    if (separation < MIN_END_SEPARATION_COUNTS)
                        return Problem{
                            "weakEnd",
                            format(
                                "The %s end reads %.0f counts, %.0f from the in-between level %.0f (at least %.0f needed): the magnet is "
                                "too weak or too far from the sensor; move it closer",
                                endText(end),
                                rest.mean(),
                                separation,
                                between,
                                MIN_END_SEPARATION_COUNTS)};
                }
                return Problem{};
            }

            Problem noRoom(const char *level, Window w)
            {
                return Problem{
                    "noRoom",
                    format(
                        "No %s threshold is both clear of the in-between readings and read at rest at its end (it would need %.0f to %.0f "
                        "counts)",
                        level,
                        w.lo,
                        w.hi)};
            }

            void proposeHall(const Measurements &m, Proposal &p)
            {
                HallFit fit;
                p.hallProblem = fitHall(m.closedRest, m.openRest, m.between, fit);
                if (!p.hallProblem.reason.empty())
                    return;
                // Halfway between each end's rest reading and the in-between one
                // (as the teach proposes), kept in the window: a threshold just
                // past a magnet's reading is crossed by noise as the roof leaves.
                const bool closedHigh = fit.highEnd == Roof::End::Closed;
                const double mid = m.between.mean();
                const double high = (mid + (closedHigh ? m.closedRest : m.openRest).mean()) / 2.0;
                const double low = (mid + (closedHigh ? m.openRest : m.closedRest).mean()) / 2.0;
                p.hall = true;
                p.hallHighEnd = fit.highEnd;
                p.hallHighCounts = clampCounts(high, fit.highLo, fit.highHi);
                p.hallLowCounts = clampCounts(low, fit.lowLo, fit.lowHi);
            }

            void warnCurrent(const Measurements &m, Proposal &p)
            {
                if (!m.currentSense || !(m.maxCurrentAmps > 0.0f))
                    return;
                float peak = 0.0f;
                for (uint8_t i = 0; i < m.legCount; ++i)
                    peak = std::max(peak, m.legs[i].electrical.ampsPeak);
                if (peak >= CURRENT_WARN_FRACTION * m.maxCurrentAmps)
                    p.warnings.push_back(
                        Problem{
                            "currentNearLimit",
                            format(
                                "The running current peaked at %.1f A, %.0f %% of the %.1f A limit",
                                peak,
                                peak * 100.0f / m.maxCurrentAmps,
                                m.maxCurrentAmps)});
            }
        } // namespace

        Problem fitHall(const Stats &closedRest, const Stats &openRest, const Stats &between, HallFit &out)
        {
            if (between.empty() || closedRest.empty() || openRest.empty())
                return Problem{"noRoom", "The Hall readings at both ends and in between weren't all taken"};
            Measurements m;
            m.closedRest = closedRest;
            m.openRest = openRest;
            m.between = between;
            const double mid = between.mean();
            const bool closedHigh = closedRest.mean() > mid;
            if (closedHigh == (openRest.mean() > mid))
                return samePole(m, closedHigh);
            Problem weak = weakEnd(m);
            if (!weak.reason.empty())
                return weak;
            const Stats &highRest = closedHigh ? closedRest : openRest;
            const Stats &lowRest = closedHigh ? openRest : closedRest;
            const double clearance = std::max(MIN_CLEARANCE_COUNTS, CLEARANCE_SIGMAS * between.sigma());
            const Window high = clipped(Window{between.max + clearance, highRest.min - restMargin(highRest)});
            const Window low = clipped(Window{lowRest.max + restMargin(lowRest), between.min - clearance});
            if (std::ceil(high.lo) > std::floor(high.hi))
                return noRoom("high", high);
            if (std::ceil(low.lo) > std::floor(low.hi))
                return noRoom("low", low);
            out.highEnd = closedHigh ? Roof::End::Closed : Roof::End::Open;
            out.highLo = high.lo;
            out.highHi = high.hi;
            out.lowLo = low.lo;
            out.lowHi = low.hi;
            return Problem{};
        }

        uint16_t clampCounts(double counts, double lo, double hi)
        {
            const double l = std::ceil(lo);
            const double h = std::floor(hi);
            return static_cast<uint16_t>(std::min(h, std::max(l, std::round(counts))));
        }

        const char *legName(LegKind kind)
        {
            static const char *const NAMES[] = {"toClosed", "slowOpen", "slowClose", "topOpen", "topClose"};
            const unsigned index = static_cast<unsigned>(kind);
            return index < 5 ? NAMES[index] : "unknown";
        }

        float legSpeed(const MeasuredLeg &leg, uint32_t travelMm)
        {
            if (!(leg.dutyMs > 0.0f))
                return 0.0f;
            return static_cast<float>(travelMm / (leg.dutyMs / 1000.0));
        }

        float legAverageSpeed(const MeasuredLeg &leg, uint32_t travelMm)
        {
            return leg.drivenMs > 0 ? static_cast<float>(travelMm * 1000.0 / leg.drivenMs) : 0.0f;
        }

        // travel = slow x T + (full - slow) / (1 - s) x A, where A is the time
        // integral of the duty above the slow duty s: solved for full.
        float topLegFullSpeed(const MeasuredLeg &leg, uint32_t travelMm, float slowSpeed, uint8_t slowDutyPercent)
        {
            const double s = std::min<uint8_t>(slowDutyPercent, 100) / 100.0;
            const double driven = leg.drivenMs;
            const double above = leg.dutyMs - s * driven; // ms at full duty above the slow duty
            const double slowMmPerMs = slowSpeed / 1000.0;
            const double rest = travelMm - slowMmPerMs * driven;
            if (!(slowSpeed > 0.0f) || s >= 1.0 || !(above > 1.0) || !(rest > 0.0))
                return legSpeed(leg, travelMm);
            const double full = slowMmPerMs + rest * (1.0 - s) / above;
            return static_cast<float>(full * 1000.0);
        }

        Proposal propose(const Measurements &measured, const Roof::Settings &old)
        {
            Proposal p;
            p.travelMm = measured.travelMm;
            proposeSpeed(measured, old, p);
            proposeHall(measured, p);
            warnCurrent(measured, p);
            return p;
        }
    } // namespace Calib
} // namespace SQM
