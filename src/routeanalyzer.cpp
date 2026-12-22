#include "routeanalyzer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

namespace {
constexpr double kEarthRadiusMeters = 6371000.0;
constexpr double kPi = 3.14159265358979323846;

double radians(double degrees) { return degrees * kPi / 180.0; }

double haversineMeters(const RoutePoint &a, const RoutePoint &b)
{
    const double lat1 = radians(a.latitude);
    const double lat2 = radians(b.latitude);
    const double dLat = lat2 - lat1;
    const double dLon = radians(b.longitude - a.longitude);
    const double sinLat = std::sin(dLat / 2.0);
    const double sinLon = std::sin(dLon / 2.0);
    const double h = sinLat * sinLat + std::cos(lat1) * std::cos(lat2) * sinLon * sinLon;
    return 2.0 * kEarthRadiusMeters * std::atan2(std::sqrt(h), std::sqrt(std::max(0.0, 1.0 - h)));
}

double medianOf(std::vector<double> values)
{
    if (values.empty()) return 0.0;
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    if (values.size() % 2 != 0) return *middle;
    const double upper = *middle;
    const double lower = *std::max_element(values.begin(), middle);
    return (lower + upper) * 0.5;
}

// Median filtering is bounded to 31 nearby samples. This prevents pathological
// O(points * dense-window-size) work on high-frequency GPX tracks.
void smoothElevationRun(GpxRoute *route, int begin, int end,
                        double medianWindowMeters, double averageWindowMeters)
{
    if (!route || begin >= end) return;
    const int count = end - begin;
    std::vector<double> medians(static_cast<size_t>(count), 0.0);
    int left = begin;
    int right = begin;
    for (int i = begin; i < end; ++i) {
        const double lowerDistance = route->points.at(i).distanceMeters - medianWindowMeters / 2.0;
        const double upperDistance = route->points.at(i).distanceMeters + medianWindowMeters / 2.0;
        while (left < i && route->points.at(left).distanceMeters < lowerDistance) ++left;
        while (right + 1 < end && route->points.at(right + 1).distanceMeters <= upperDistance) ++right;

        std::vector<double> values;
        const int available = right - left + 1;
        const int samples = std::min(31, available);
        values.reserve(static_cast<size_t>(samples));
        if (available <= samples) {
            for (int j = left; j <= right; ++j)
                values.push_back(route->points.at(j).elevationMeters);
        } else {
            for (int sample = 0; sample < samples; ++sample) {
                const int index = left + qRound(static_cast<double>(sample) * (available - 1) / (samples - 1));
                values.push_back(route->points.at(index).elevationMeters);
            }
        }
        medians[static_cast<size_t>(i - begin)] = medianOf(std::move(values));
    }

    // Distance-window moving average, using prefix sums and monotonic indices.
    std::vector<double> prefix(static_cast<size_t>(count + 1), 0.0);
    for (int i = 0; i < count; ++i)
        prefix[static_cast<size_t>(i + 1)] = prefix[static_cast<size_t>(i)] + medians[static_cast<size_t>(i)];

    int averageLeft = 0;
    int averageRight = 0;
    for (int i = begin; i < end; ++i) {
        const double lowerDistance = route->points.at(i).distanceMeters - averageWindowMeters / 2.0;
        const double upperDistance = route->points.at(i).distanceMeters + averageWindowMeters / 2.0;
        while (averageLeft < i - begin &&
               route->points.at(begin + averageLeft).distanceMeters < lowerDistance) ++averageLeft;
        while (averageRight + 1 < count &&
               route->points.at(begin + averageRight + 1).distanceMeters <= upperDistance) ++averageRight;
        const int number = std::max(1, averageRight - averageLeft + 1);
        route->points[i].filteredElevationMeters =
            (prefix[static_cast<size_t>(averageRight + 1)] - prefix[static_cast<size_t>(averageLeft)]) / number;
    }
}

void appendSegment(GpxRoute *route, int firstPoint, int lastPoint, TerrainKind kind)
{
    if (!route || firstPoint < 0 || lastPoint < firstPoint || lastPoint >= route->points.size()) return;
    RouteSegment segment;
    segment.index = route->segments.size();
    segment.kind = kind;
    segment.startDistanceMeters = route->points.at(firstPoint).distanceMeters;
    segment.endDistanceMeters = route->points.at(lastPoint).distanceMeters;
    segment.startElevationMeters = route->points.at(firstPoint).filteredElevationMeters;
    segment.endElevationMeters = route->points.at(lastPoint).filteredElevationMeters;
    segment.minGradePercent = std::numeric_limits<double>::max();
    segment.maxGradePercent = std::numeric_limits<double>::lowest();
    double gradeSum = 0.0;
    int gradeCount = 0;

    for (int i = firstPoint; i <= lastPoint; ++i) {
        const RoutePoint &point = route->points.at(i);
        if (point.hasGrade) {
            segment.minGradePercent = std::min(segment.minGradePercent, point.gradePercent);
            segment.maxGradePercent = std::max(segment.maxGradePercent, point.gradePercent);
            gradeSum += point.gradePercent;
            ++gradeCount;
        }
        if (i > firstPoint && !point.segmentBreak &&
            point.hasElevation && route->points.at(i - 1).hasElevation) {
            const double delta = point.filteredElevationMeters - route->points.at(i - 1).filteredElevationMeters;
            if (delta > 0.25) segment.ascentMeters += delta;
            else if (delta < -0.25) segment.descentMeters -= delta;
        }
    }

    if (gradeCount == 0) {
        segment.minGradePercent = 0.0;
        segment.maxGradePercent = 0.0;
    } else {
        segment.averageGradePercent = gradeSum / gradeCount;
    }
    route->segments.append(segment);
}

// Remove short classification flicker, but never merge across a GPX track break.
bool isClimbKind(TerrainKind kind)
{
    return kind == TerrainKind::GentleClimb || kind == TerrainKind::Climb ||
           kind == TerrainKind::HardClimb || kind == TerrainKind::SteepClimb;
}

void mergeTinySegments(GpxRoute *route, double minimumSegmentLengthMeters,
                       double minimumClimbLengthMeters)
{
    if (!route || route->segments.size() < 2) return;

    const auto mergePair = [](RouteSegment &target, const RouteSegment &other, bool otherAfter) {
        const double targetLen = target.lengthMeters();
        const double otherLen = other.lengthMeters();
        const double totalLen = targetLen + otherLen;
        if (totalLen > 0.0) {
            target.averageGradePercent =
                (target.averageGradePercent * targetLen + other.averageGradePercent * otherLen) / totalLen;
        }
        target.startDistanceMeters = std::min(target.startDistanceMeters, other.startDistanceMeters);
        target.endDistanceMeters = std::max(target.endDistanceMeters, other.endDistanceMeters);
        target.ascentMeters += other.ascentMeters;
        target.descentMeters += other.descentMeters;
        if (otherAfter) target.endElevationMeters = other.endElevationMeters;
        else target.startElevationMeters = other.startElevationMeters;
        target.minGradePercent = std::min(target.minGradePercent, other.minGradePercent);
        target.maxGradePercent = std::max(target.maxGradePercent, other.maxGradePercent);
    };

    // Pass 1: Merge any short climb sub-band into an adjacent climb segment first
    // so a continuous climb whose grade oscillates across 3%/6%/9% is never
    // swallowed into a preceding Flat segment.
    int k = 0;
    while (k < route->segments.size() && route->segments.size() > 1) {
        const RouteSegment current = route->segments.at(k);
        if (!isClimbKind(current.kind) || current.lengthMeters() >= minimumClimbLengthMeters) {
            ++k;
            continue;
        }
        const int previous = k - 1;
        const int next = k + 1;
        int climbNeighbor = -1;
        if (previous >= 0 && isClimbKind(route->segments.at(previous).kind) &&
            next < route->segments.size() && isClimbKind(route->segments.at(next).kind)) {
            climbNeighbor = route->segments.at(previous).lengthMeters() >= route->segments.at(next).lengthMeters()
                ? previous : next;
        } else if (previous >= 0 && isClimbKind(route->segments.at(previous).kind)) {
            climbNeighbor = previous;
        } else if (next < route->segments.size() && isClimbKind(route->segments.at(next).kind)) {
            climbNeighbor = next;
        }
        if (climbNeighbor < 0) {
            ++k;
            continue;
        }
        const bool mergeBefore = climbNeighbor < k;
        RouteSegment &target = route->segments[climbNeighbor];
        mergePair(target, current, mergeBefore);
        target.kind = RouteAnalyzer::terrainForGrade(std::max(1.0, target.averageGradePercent));
        route->segments.removeAt(k);
        if (climbNeighbor < k && k > 0) --k;
    }

    // Pass 2: Absorb remaining tiny segments (< min length) and unknown gaps.
    int i = 0;
    while (i < route->segments.size() && route->segments.size() > 1) {
        const RouteSegment current = route->segments.at(i);
        const bool absorbUnknown = route->hasElevation && current.kind == TerrainKind::Unknown;
        const double minimumLength = isClimbKind(current.kind)
            ? minimumClimbLengthMeters : minimumSegmentLengthMeters;
        if (!absorbUnknown && current.lengthMeters() >= minimumLength) {
            ++i;
            continue;
        }

        const int previous = i - 1;
        const int next = i + 1;
        int neighbor = (i == 0) ? next : previous;
        if (previous >= 0 && next < route->segments.size()) {
            const RouteSegment &before = route->segments.at(previous);
            const RouteSegment &after = route->segments.at(next);
            if (absorbUnknown) {
                if (before.kind == TerrainKind::Flat && after.kind != TerrainKind::Flat) neighbor = previous;
                else if (after.kind == TerrainKind::Flat && before.kind != TerrainKind::Flat) neighbor = next;
                else neighbor = before.lengthMeters() >= after.lengthMeters() ? previous : next;
            } else if (before.kind == current.kind && after.kind != current.kind) {
                neighbor = previous;
            } else if (after.kind == current.kind && before.kind != current.kind) {
                neighbor = next;
            } else {
                neighbor = before.lengthMeters() >= after.lengthMeters() ? previous : next;
            }
        }

        const bool mergeBefore = neighbor < i;
        RouteSegment &target = route->segments[neighbor];
        mergePair(target, current, mergeBefore);
        route->segments.removeAt(i);
        if (neighbor < i && i > 0) --i;
    }

    // Pass 3: Coalesce adjacent segments of the same terrain kind.
    int c = 0;
    while (c + 1 < route->segments.size()) {
        if (route->segments.at(c).kind == route->segments.at(c + 1).kind) {
            RouteSegment &target = route->segments[c];
            const RouteSegment nextSeg = route->segments.at(c + 1);
            mergePair(target, nextSeg, true);
            route->segments.removeAt(c + 1);
        } else {
            ++c;
        }
    }

    for (int index = 0; index < route->segments.size(); ++index)
        route->segments[index].index = index;
}
}

bool RouteAnalyzer::analyze(GpxRoute *route, const RouteAnalysisOptions &options, QString *error)
{
    if (!route || route->points.size() < 2) {
        if (error) *error = QStringLiteral("A route needs at least two valid track points.");
        return false;
    }
    if (options.gradeWindowMeters < 10.0 || options.medianWindowMeters < 0.0 ||
        options.smoothingWindowMeters < 0.0 || options.minimumClimbLengthMeters < 0.0 ||
        options.minimumSegmentLengthMeters < 0.0 || options.mergeGapMeters < 0.0 ||
        options.climbStartGradePercent <= options.climbEndGradePercent ||
        options.descentStartGradePercent >= -0.5) {
        if (error) *error = QStringLiteral("Route analysis settings contain an invalid distance window.");
        return false;
    }

    route->segments.clear();
    route->distanceMeters = 0.0;
    route->ascentMeters = 0.0;
    route->descentMeters = 0.0;
    route->hasElevation = false;

    for (int i = 0; i < route->points.size(); ++i) {
        RoutePoint &point = route->points[i];
        if (!std::isfinite(point.latitude) || !std::isfinite(point.longitude) ||
            point.latitude < -90.0 || point.latitude > 90.0 ||
            point.longitude < -180.0 || point.longitude > 180.0) {
            if (error) *error = QStringLiteral("Route contains an invalid coordinate at point %1.").arg(i + 1);
            return false;
        }
        if (point.hasElevation && (!std::isfinite(point.elevationMeters) ||
            point.elevationMeters < -12000.0 || point.elevationMeters > 100000.0)) {
            point.hasElevation = false;
        }

        if (i == 0) {
            point.distanceMeters = 0.0;
            point.segmentBreak = false;
        } else if (point.segmentBreak || point.trackSegment != route->points.at(i - 1).trackSegment) {
            // Preserve a strict distance ordering while avoiding an artificial
            // geographic connector between independent GPX track segments.
            route->distanceMeters += 0.01;
            point.distanceMeters = route->distanceMeters;
            point.segmentBreak = true;
        } else {
            route->distanceMeters += haversineMeters(route->points.at(i - 1), point);
            point.distanceMeters = route->distanceMeters;
        }
    }
    if (route->distanceMeters < 1.0) {
        if (error) *error = QStringLiteral("GPX route has no meaningful horizontal distance.");
        return false;
    }

    // Interpolate only short interior elevation gaps within one continuous segment.
    for (int i = 0; i < route->points.size();) {
        if (route->points.at(i).hasElevation) { ++i; continue; }
        const int gapStart = i;
        while (i < route->points.size() && !route->points.at(i).hasElevation) ++i;
        const int gapEnd = i;
        const int left = gapStart - 1;
        const int right = gapEnd;
        if (left >= 0 && right < route->points.size() &&
            route->points.at(left).trackSegment == route->points.at(right).trackSegment &&
            route->points.at(left).hasElevation && route->points.at(right).hasElevation &&
            route->points.at(right).distanceMeters - route->points.at(left).distanceMeters <= 250.0) {
            const double span = route->points.at(right).distanceMeters - route->points.at(left).distanceMeters;
            for (int j = gapStart; j < gapEnd; ++j) {
                const double fraction = span > 0.0
                    ? (route->points.at(j).distanceMeters - route->points.at(left).distanceMeters) / span : 0.0;
                route->points[j].elevationMeters =
                    route->points.at(left).elevationMeters +
                    (route->points.at(right).elevationMeters - route->points.at(left).elevationMeters) * fraction;
                route->points[j].hasElevation = true;
                route->points[j].elevationInterpolated = true;
            }
        }
    }

    int validElevationCount = 0;
    int interpolatedCount = 0;
    for (const RoutePoint &point : route->points) {
        if (!point.hasElevation) continue;
        ++validElevationCount;
        if (point.elevationInterpolated) ++interpolatedCount;
    }
    route->hasElevation = validElevationCount >= 2;

    if (!route->hasElevation) {
        route->elevationQualityPercent = 0;
        route->minElevationMeters = 0.0;
        route->maxElevationMeters = 0.0;
        appendSegment(route, 0, route->points.size() - 1, TerrainKind::Unknown);
        route->processingVersion = 1;
        return true;
    }

    route->minElevationMeters = std::numeric_limits<double>::max();
    route->maxElevationMeters = std::numeric_limits<double>::lowest();
    for (const RoutePoint &point : route->points) {
        if (!point.hasElevation) continue;
        route->minElevationMeters = std::min(route->minElevationMeters, point.elevationMeters);
        route->maxElevationMeters = std::max(route->maxElevationMeters, point.elevationMeters);
    }
    route->elevationQualityPercent = qBound(0, qRound(100.0 *
        static_cast<double>(validElevationCount - interpolatedCount) / route->points.size()), 100);

    int runStart = 0;
    while (runStart < route->points.size()) {
        if (!route->points.at(runStart).hasElevation) {
            route->points[runStart].filteredElevationMeters = 0.0;
            ++runStart;
            continue;
        }
        int runEnd = runStart + 1;
        while (runEnd < route->points.size() && !route->points.at(runEnd).segmentBreak &&
               route->points.at(runEnd).hasElevation) ++runEnd;
        smoothElevationRun(route, runStart, runEnd,
                           options.medianWindowMeters, options.smoothingWindowMeters);
        runStart = runEnd;
    }

    route->ascentMeters = 0.0;
    route->descentMeters = 0.0;
    for (int i = 0; i < route->points.size(); ++i) {
        RoutePoint &point = route->points[i];
        point.hasGrade = false;
        if (!point.hasElevation) continue;
        int left = i;
        int right = i;
        while (left > 0 && !route->points.at(left).segmentBreak &&
               route->points.at(left - 1).trackSegment == point.trackSegment &&
               (left == i || point.distanceMeters - route->points.at(left - 1).distanceMeters < options.gradeWindowMeters / 2.0)) {
            --left;
        }
        while (right + 1 < route->points.size() && !route->points.at(right + 1).segmentBreak &&
               route->points.at(right + 1).trackSegment == point.trackSegment &&
               (right == i || route->points.at(right + 1).distanceMeters - point.distanceMeters < options.gradeWindowMeters / 2.0)) {
            ++right;
        }
        const double distanceSpan = route->points.at(right).distanceMeters - route->points.at(left).distanceMeters;
        if (distanceSpan >= 10.0 && route->points.at(left).hasElevation && route->points.at(right).hasElevation) {
            point.gradePercent = 100.0 *
                (route->points.at(right).filteredElevationMeters - route->points.at(left).filteredElevationMeters) / distanceSpan;
            point.hasGrade = std::isfinite(point.gradePercent);
        }
        if (i > 0 && !point.segmentBreak && point.hasElevation && route->points.at(i - 1).hasElevation) {
            const double delta = point.filteredElevationMeters - route->points.at(i - 1).filteredElevationMeters;
            if (delta > 0.25) route->ascentMeters += delta;
            else if (delta < -0.25) route->descentMeters -= delta;
        }
    }

    // Apply climb/descent hysteresis independently of the color thresholds.
    // This prevents noisy gradients around 0%, 3%, 6% and 9% from producing
    // dozens of short terrain rows while keeping each profile sample colored.
    enum class TerrainPhase { Flat, Climb, Descent };
    TerrainPhase phase = TerrainPhase::Flat;
    TerrainKind climbSeverity = TerrainKind::GentleClimb;
    for (int i = 0; i < route->points.size(); ++i) {
        RoutePoint &point = route->points[i];
        if (point.segmentBreak) {
            phase = TerrainPhase::Flat;
            climbSeverity = TerrainKind::GentleClimb;
        }
        if (!point.hasGrade) {
            point.terrainKind = TerrainKind::Unknown;
            phase = TerrainPhase::Flat;
            climbSeverity = TerrainKind::GentleClimb;
            continue;
        }

        const double grade = point.gradePercent;
        if (phase == TerrainPhase::Flat) {
            if (grade >= options.climbStartGradePercent) phase = TerrainPhase::Climb;
            else if (grade <= options.descentStartGradePercent) phase = TerrainPhase::Descent;
        } else if (phase == TerrainPhase::Climb && grade <= options.climbEndGradePercent) {
            phase = TerrainPhase::Flat;
            climbSeverity = TerrainKind::GentleClimb;
        } else if (phase == TerrainPhase::Descent && grade >= -0.5) {
            phase = TerrainPhase::Flat;
            climbSeverity = TerrainKind::GentleClimb;
        }

        if (phase == TerrainPhase::Descent) {
            point.terrainKind = TerrainKind::Descent;
        } else if (phase == TerrainPhase::Climb) {
            if (grade >= 9.0 || (climbSeverity == TerrainKind::SteepClimb && grade >= 8.5)) {
                climbSeverity = TerrainKind::SteepClimb;
            } else if (grade >= 6.0 || (climbSeverity == TerrainKind::HardClimb && grade >= 5.5)) {
                climbSeverity = TerrainKind::HardClimb;
            } else if (grade >= 3.0 || (climbSeverity == TerrainKind::Climb && grade >= 2.7)) {
                climbSeverity = TerrainKind::Climb;
            } else {
                climbSeverity = TerrainKind::GentleClimb;
            }
            point.terrainKind = climbSeverity;
        } else if (grade >= 1.0) {
            // A mild rolling rise can be shown as green/amber without promoting
            // it to a sustained climb event in the left-side terrain phases.
            point.terrainKind = TerrainKind::GentleClimb;
        } else {
            point.terrainKind = TerrainKind::Flat;
        }
    }

    // Merge small flat saddles between two climbs. The elevation trace still
    // retains each sample's real color, while the left-side route phases present
    // a single continuous climb when the interruption is only a brief dip.
    if (options.mergeGapMeters > 0.0 && route->points.size() > 2) {
        int i = 0;
        while (i < route->points.size()) {
            if (route->points.at(i).terrainKind != TerrainKind::Flat ||
                route->points.at(i).segmentBreak) {
                ++i;
                continue;
            }
            const int gapStart = i;
            while (i < route->points.size() &&
                   route->points.at(i).terrainKind == TerrainKind::Flat &&
                   !route->points.at(i).segmentBreak) ++i;
            const int gapEnd = i;
            const int before = gapStart - 1;
            const int after = gapEnd;
            if (before < 0 || after >= route->points.size() ||
                route->points.at(gapStart).trackSegment != route->points.at(before).trackSegment ||
                route->points.at(gapEnd - 1).trackSegment != route->points.at(after).trackSegment)
                continue;
            const double gapDistance = route->points.at(gapEnd - 1).distanceMeters -
                                       route->points.at(gapStart).distanceMeters;
            const TerrainKind beforeKind = route->points.at(before).terrainKind;
            const TerrainKind afterKind = route->points.at(after).terrainKind;
            if (gapDistance <= options.mergeGapMeters &&
                isClimbKind(beforeKind) && isClimbKind(afterKind)) {
                const TerrainKind mergedKind =
                    static_cast<int>(beforeKind) >= static_cast<int>(afterKind) ? beforeKind : afterKind;
                for (int pointIndex = gapStart; pointIndex < gapEnd; ++pointIndex)
                    route->points[pointIndex].terrainKind = mergedKind;
            }
        }
    }

    int segmentStart = 0;
    TerrainKind currentKind = route->points.first().terrainKind;
    for (int i = 1; i < route->points.size(); ++i) {
        const RoutePoint &point = route->points.at(i);
        const TerrainKind kind = point.terrainKind;
        if (point.segmentBreak || kind != currentKind) {
            appendSegment(route, segmentStart, i - 1, currentKind);
            segmentStart = i;
            currentKind = kind;
        }
    }
    appendSegment(route, segmentStart, route->points.size() - 1, currentKind);
    mergeTinySegments(route, options.minimumSegmentLengthMeters, options.minimumClimbLengthMeters);
    route->processingVersion = 3;
    return true;
}

TerrainKind RouteAnalyzer::terrainForGrade(double gradePercent)
{
    if (!std::isfinite(gradePercent)) return TerrainKind::Unknown;
    if (gradePercent <= -1.5) return TerrainKind::Descent;
    if (gradePercent < 1.0) return TerrainKind::Flat;
    if (gradePercent < 3.0) return TerrainKind::GentleClimb;
    if (gradePercent < 6.0) return TerrainKind::Climb;
    if (gradePercent < 9.0) return TerrainKind::HardClimb;
    return TerrainKind::SteepClimb;
}

QColor RouteAnalyzer::colorForTerrain(TerrainKind kind)
{
    switch (kind) {
    case TerrainKind::Flat: return QColor(QStringLiteral("#42cf83"));
    case TerrainKind::GentleClimb: return QColor(QStringLiteral("#9bd46b"));
    case TerrainKind::Climb: return QColor(QStringLiteral("#f0bd45"));
    case TerrainKind::HardClimb: return QColor(QStringLiteral("#f28a36"));
    case TerrainKind::SteepClimb: return QColor(QStringLiteral("#e84d42"));
    case TerrainKind::Descent: return QColor(QStringLiteral("#52b7e7"));
    case TerrainKind::Unknown: return QColor(QStringLiteral("#8391a5"));
    }
    return QColor(QStringLiteral("#8391a5"));
}

QColor RouteAnalyzer::colorForGrade(double gradePercent)
{
    return colorForTerrain(terrainForGrade(gradePercent));
}

RoutePosition RouteAnalyzer::positionAtDistance(const GpxRoute &route, double distanceMeters)
{
    RoutePosition result;
    if (route.points.isEmpty()) return result;
    const double target = qBound(0.0, distanceMeters, route.distanceMeters);
    auto it = std::lower_bound(route.points.cbegin(), route.points.cend(), target,
        [](const RoutePoint &point, double distance) { return point.distanceMeters < distance; });
    int right = static_cast<int>(std::distance(route.points.cbegin(), it));
    right = qBound(0, right, route.points.size() - 1);
    int left = qMax(0, right - 1);
    if (route.points.at(left).trackSegment != route.points.at(right).trackSegment)
        left = right;
    const RoutePoint &a = route.points.at(left);
    const RoutePoint &b = route.points.at(right);
    double fraction = 0.0;
    if (b.distanceMeters > a.distanceMeters && a.trackSegment == b.trackSegment)
        fraction = qBound(0.0, (target - a.distanceMeters) / (b.distanceMeters - a.distanceMeters), 1.0);
    result.distanceMeters = target;
    result.pointIndex = fraction < 0.5 ? left : right;
    result.terrainKind = route.points.at(result.pointIndex).terrainKind;
    result.hasPosition = std::isfinite(a.latitude) && std::isfinite(a.longitude) &&
                         std::isfinite(b.latitude) && std::isfinite(b.longitude);
    if (result.hasPosition) {
        result.latitude = a.latitude + (b.latitude - a.latitude) * fraction;
        result.longitude = a.longitude + (b.longitude - a.longitude) * fraction;
    }
    result.hasElevation = a.hasElevation && b.hasElevation;
    result.hasGrade = a.hasGrade || b.hasGrade;
    if (result.hasElevation)
        result.elevationMeters = a.filteredElevationMeters + (b.filteredElevationMeters - a.filteredElevationMeters) * fraction;
    if (result.hasGrade)
        result.gradePercent = a.gradePercent + (b.gradePercent - a.gradePercent) * fraction;

    auto segmentIt = std::upper_bound(
        route.segments.cbegin(), route.segments.cend(), target,
        [](double distance, const RouteSegment &segment) {
            return distance < segment.startDistanceMeters;
        });
    if (segmentIt != route.segments.cbegin()) {
        --segmentIt;
        const int index = static_cast<int>(std::distance(route.segments.cbegin(), segmentIt));
        if (target <= segmentIt->endDistanceMeters + 0.01 || index == route.segments.size() - 1)
            result.segmentIndex = index;
    }
    return result;
}

GpxRoute RouteAnalyzer::reverseRoute(const GpxRoute &route, const RouteAnalysisOptions &options, QString *error)
{
    GpxRoute reversed = route;
    reversed.points.clear();
    reversed.segments.clear();
    reversed.points.reserve(route.points.size());
    for (int i = route.points.size() - 1; i >= 0; --i) {
        RoutePoint pt = route.points.at(i);
        pt.distanceMeters = 0.0;
        pt.filteredElevationMeters = pt.elevationMeters;
        pt.gradePercent = 0.0;
        pt.hasGrade = false;
        pt.terrainKind = TerrainKind::Unknown;
        pt.segmentBreak = (i < route.points.size() - 1 &&
                           route.points.at(i + 1).trackSegment != pt.trackSegment);
        reversed.points.append(pt);
    }
    if (!reversed.points.isEmpty()) {
        reversed.points[0].segmentBreak = false;
    }
    analyze(&reversed, options, error);
    return reversed;
}

GpxRoute RouteAnalyzer::repeatRoute(const GpxRoute &route, int repeatCount)
{
    const int laps = qBound(1, repeatCount, 6);
    if (laps <= 1 || !route.isValid()) return route;

    GpxRoute repeated = route;
    repeated.points.clear();
    repeated.segments.clear();
    repeated.points.reserve(route.points.size() * laps);
    repeated.segments.reserve(route.segments.size() * laps);

    const double lapDistance = route.distanceMeters;
    int nextSegIndex = 0;
    for (int lap = 0; lap < laps; ++lap) {
        const double offset = lap * lapDistance;
        for (int i = 0; i < route.points.size(); ++i) {
            RoutePoint pt = route.points.at(i);
            pt.distanceMeters += offset;
            if (lap > 0 && i == 0) pt.segmentBreak = true;
            repeated.points.append(pt);
        }
        for (const RouteSegment &seg : route.segments) {
            RouteSegment copy = seg;
            copy.index = nextSegIndex++;
            copy.startDistanceMeters += offset;
            copy.endDistanceMeters += offset;
            repeated.segments.append(copy);
        }
    }
    repeated.distanceMeters = lapDistance * laps;
    repeated.ascentMeters = route.ascentMeters * laps;
    repeated.descentMeters = route.descentMeters * laps;
    return repeated;
}
