#include "../src/voicecoach.h"
#include "../src/routerideengine.h"
#include <QCoreApplication>
#include <QFile>
#include <QStringList>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

struct Fake {
    bool ready = true;
    bool available = true;
    QStringList spoken;
    int stops = 0;
    VoiceCoach coach{[this] { return ready && available; },
                     [this](const QString &text) { spoken.append(text); ready = false; return true; },
                     [this] { ++stops; ready = true; }};

    Fake()
    {
        // Use a deterministic test catalog for state-machine assertions. Production
        // catalogs are validated separately below; their localized wording is not
        // suitable for assertions against internal phrase keys.
        static const QByteArray testCatalog = R"yaml(
countdown:
  - "{seconds}"
start:
  - "start workout"
first_timed:
  - "first_timed {duration} {watts}"
first_distance:
  - "first_distance {watts}"
recovery:
  - "recovery {seconds}"
harder:
  - "harder {seconds} {watts}"
tough:
  - "tough {seconds} {watts}"
steady:
  - "steady {seconds} {watts}"
final:
  - "final {seconds}"
segment:
  - "segment {seconds} {watts}"
low:
  - "low {watts}"
high:
  - "high {watts}"
hour_one:
  - "hour_one"
hour_two:
  - "hour_two"
hour_many:
  - "hour_many 0 0  {hours}"
finished:
  - "finished"
summary:
  - "summary {duration} {avg_watts} {max_watts}"
summary_time:
  - "summary_time {duration}"
summary_cadence:
  - "summary_cadence {cadence}"
duration_minute_one:
  - "{value} minute"
duration_minute_few:
  - "{value} minutes"
duration_minute_many:
  - "{value} minutes"
duration_second_one:
  - "{value} second"
duration_second_few:
  - "{value} seconds"
duration_second_many:
  - "{value} seconds"
duration_hour_one:
  - "{value} hour"
duration_hour_few:
  - "{value} hours"
duration_hour_many:
  - "{value} hours"
duration_join:
  - "and"
duration_plural_rule:
  - "standard"
)yaml";
        QString error;
        assert(coach.loadPhrases(testCatalog, &error));
    }

    void complete(qint64 now)
    {
        ready = true;
        coach.poll(now);
    }
};

static Workout workout(double nextFraction = 0.6)
{
    Workout w;
    WorkoutInterval a;
    a.durationSeconds = 120;
    a.startPowerFraction = a.endPowerFraction = 0.5;
    WorkoutInterval b = a;
    b.startPowerFraction = b.endPowerFraction = nextFraction;
    w.intervals = {a, b};
    return w;
}

static WorkoutSnapshot snapshot(const Workout &w)
{
    WorkoutSnapshot s;
    s.state = WorkoutSnapshot::State::Running;
    s.interval = w.intervals.first();
    s.intervalIndex = 0;
    s.intervalRemainingSeconds = 120;
    s.targetPowerWatts = 100;
    return s;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Fake validation;
    QString error;
    for (const QString &catalog : {
             QStringLiteral(":/voice/coaching_en_US.yaml"),
             QStringLiteral(":/voice/coaching_en_GB.yaml"),
             QStringLiteral(":/voice/coaching_cs_CZ.yaml"),
             QStringLiteral(":/voice/coaching_sk_SK.yaml"),
             QStringLiteral(":/voice/coaching_pl_PL.yaml"),
             QStringLiteral(":/voice/coaching_de_DE.yaml"),
             QStringLiteral(":/voice/coaching_fr_FR.yaml"),
             QStringLiteral(":/voice/coaching_fr_CH.yaml"),
             QStringLiteral(":/voice/coaching_it_IT.yaml"),
             QStringLiteral(":/voice/coaching_it_CH.yaml"),
             QStringLiteral(":/voice/coaching_hu_HU.yaml"),
             QStringLiteral(":/voice/coaching_nl_NL.yaml"),
             QStringLiteral(":/voice/coaching_es_ES.yaml"),
             QStringLiteral(":/voice/coaching_pt_PT.yaml"),
             QStringLiteral(":/voice/coaching_ro_RO.yaml"),
             QStringLiteral(":/voice/coaching_bg_BG.yaml"),
             QStringLiteral(":/voice/coaching_el_GR.yaml"),
             QStringLiteral(":/voice/coaching_hr_HR.yaml"),
             QStringLiteral(":/voice/coaching_sr_RS.yaml"),
             QStringLiteral(":/voice/coaching_sl_SI.yaml"),
             QStringLiteral(":/voice/coaching_uk_UA.yaml"),
             QStringLiteral(":/voice/coaching_ru_RU.yaml"),
             QStringLiteral(":/voice/coaching_da_DK.yaml"),
             QStringLiteral(":/voice/coaching_sv_SE.yaml"),
             QStringLiteral(":/voice/coaching_nb_NO.yaml"),
             QStringLiteral(":/voice/coaching_fi_FI.yaml"),
             QStringLiteral(":/voice/coaching_et_EE.yaml"),
             QStringLiteral(":/voice/coaching_lv_LV.yaml"),
             QStringLiteral(":/voice/coaching_lt_LT.yaml"),
             QStringLiteral(":/voice/coaching_tr_TR.yaml"),
             QStringLiteral(":/voice/coaching_de_CH.yaml"),
             QStringLiteral(":/voice/coaching_de_AT.yaml")
    }) {
        QFile localizedFile(catalog);
        assert(localizedFile.open(QIODevice::ReadOnly));
        const QByteArray rawCatalog = localizedFile.readAll();
        assert(validation.coach.loadPhrases(rawCatalog, &error));
        QStringList previews;
        for (int i = 0; i < 64; ++i) {
            const QString preview = validation.coach.previewText();
            assert(!preview.isEmpty() && !preview.contains(QLatin1Char('{')) && !preview.contains(QLatin1Char('}')));
            previews.append(preview);
        }
        assert(previews.first() != previews.at(1));
        if (catalog.endsWith(QStringLiteral("coaching_cs_CZ.yaml"))) {
            assert(!rawCatalog.contains(" W"));
            assert(previews.first().contains(QStringLiteral("watt")));
            const int cycleLength = previews.indexOf(previews.first(), 1);
            assert(cycleLength >= 19);
            assert(previews.contains(QStringLiteral("Jel jsi 1 hodina a 30 minut, průměrný výkon byl 215 wattů a maximum 580 wattů.")));
            assert(previews.contains(QStringLiteral("Celkový čas 2 hodiny, průměr 230 wattů, maximum 600 wattů.")));
        }
    }
    assert(!validation.coach.loadPhrases("bad: value\n", &error));
    assert(!error.isEmpty());

    Fake f;
    Workout w = workout();
    WorkoutSnapshot s = snapshot(w);
    f.coach.countdown(3, 0);
    assert(f.spoken.last() == "3"); // Each number is spoken as soon as it appears.
    f.coach.countdown(2, 1000); // A new countdown interrupts the active utterance.
    assert(f.stops == 1 && f.spoken.last() == "2");
    f.complete(1500);
    f.coach.countdown(1, 2000);
    assert(f.spoken == QStringList({"3", "2", "1"}));
    f.coach.cancel();
    f.coach.observe(s, w, 200, true, 2000);
    assert(f.spoken.last().startsWith("start "));
    f.complete(2500);
    assert(f.spoken.last().startsWith("first_timed "));
    assert(f.spoken.last().contains("2 minutes"));
    f.complete(3000);
    s.intervalRemainingSeconds = 11;
    f.coach.observe(s, w, 200, true, 4000);
    s.intervalRemainingSeconds = 10;
    f.coach.observe(s, w, 200, true, 5000);
    assert(f.spoken.last().startsWith("harder 10 120"));
    f.coach.observe(s, w, 200, true, 5100);
    f.coach.poll(5200);
    assert(f.spoken.count() == 6);
    s.intervalRemainingSeconds = 3;
    f.coach.observe(s, w, 200, true, 17000);
    f.coach.poll(17900);
    assert(f.spoken.last().startsWith("3"));
    s.intervalRemainingSeconds = 2;
    f.coach.observe(s, w, 200, true, 18000);
    f.coach.poll(18900);
    assert(f.spoken.last().startsWith("2"));
    s.intervalRemainingSeconds = 1;
    f.coach.observe(s, w, 200, true, 19000);
    f.coach.poll(19900);
    assert(f.spoken.last().startsWith("1"));
    f.complete(20400);
    s.intervalIndex = 1;
    s.interval = w.intervals.last();
    s.intervalRemainingSeconds = 120;
    s.targetPowerWatts = 120;
    f.coach.observe(s, w, 200, true, 21000);
    assert(f.spoken.last().startsWith("segment 0 120"));
    f.complete(21100);
    s.intervalRemainingSeconds = 11;
    f.coach.observe(s, w, 200, true, 22000);
    s.intervalRemainingSeconds = 10;
    f.coach.observe(s, w, 200, true, 23000);
    assert(f.spoken.last().startsWith("final 10"));

    for (const auto &[fraction, expected] : QList<std::pair<double, QString>>{
             {0.4, "recovery"}, {0.55, "harder"}, {0.9, "tough"}, {0.52, "steady"}}) {
        Fake x;
        Workout plan = workout(fraction);
        WorkoutSnapshot sample = snapshot(plan);
        x.coach.observe(sample, plan, 200, true, 0);
        x.complete(100);
        x.complete(200);
        sample.intervalRemainingSeconds = 11;
        x.coach.observe(sample, plan, 200, true, 1000);
        sample.intervalRemainingSeconds = 10;
        x.coach.observe(sample, plan, 200, true, 2000);
        assert(x.spoken.last().startsWith(expected));
    }

    Fake milestone;
    Workout plan = workout();
    WorkoutSnapshot sample = snapshot(plan);
    milestone.coach.observe(sample, plan, 200, true, 0);
    milestone.complete(100);
    milestone.complete(200);
    sample.elapsedSeconds = 3600;
    sample.intervalRemainingSeconds = 11;
    milestone.coach.observe(sample, plan, 200, true, 1000);
    assert(!milestone.spoken.last().startsWith("hour_one"));
    sample.intervalRemainingSeconds = 10;
    milestone.coach.observe(sample, plan, 200, true, 2000);
    assert(milestone.spoken.last().startsWith("harder"));
    milestone.complete(2500);
    assert(!milestone.spoken.last().startsWith("hour_one"));
    sample.intervalIndex = 1;
    sample.interval = plan.intervals.last();
    sample.intervalRemainingSeconds = 120;
    milestone.coach.observe(sample, plan, 200, true, 3000);
    assert(milestone.spoken.last().startsWith("segment"));
    milestone.complete(3500);
    assert(milestone.spoken.last().startsWith("hour_one"));

    Fake interrupted;
    sample = snapshot(plan);
    interrupted.coach.observe(sample, plan, 200, true, 0);
    interrupted.complete(100);
    interrupted.complete(200);
    sample.elapsedSeconds = 3600;
    sample.intervalRemainingSeconds = 23;
    interrupted.coach.observe(sample, plan, 200, true, 1000);
    assert(interrupted.spoken.last().startsWith("hour_one"));
    sample.intervalRemainingSeconds = 11;
    interrupted.coach.observe(sample, plan, 200, true, 2000);
    sample.intervalRemainingSeconds = 10;
    interrupted.coach.observe(sample, plan, 200, true, 3000);
    assert(interrupted.spoken.last().startsWith("harder"));
    interrupted.complete(3500);
    sample.intervalIndex = 1;
    sample.interval = plan.intervals.last();
    sample.intervalRemainingSeconds = 120;
    interrupted.coach.observe(sample, plan, 200, true, 4000);
    assert(interrupted.spoken.last().startsWith("segment"));
    interrupted.complete(4500);
    assert(interrupted.spoken.last().startsWith("hour_one"));

    Fake hours;
    sample = snapshot(plan);
    hours.coach.observe(sample, plan, 200, true, 0);
    hours.complete(100);
    hours.complete(200);
    sample.elapsedSeconds = 7200;
    hours.coach.observe(sample, plan, 200, true, 300);
    assert(hours.spoken.last().startsWith("hour_two"));
    hours.complete(400);
    sample.elapsedSeconds = 10800;
    hours.coach.observe(sample, plan, 200, true, 500);
    assert(hours.spoken.last().startsWith("hour_many 0 0  3"));
    hours.complete(600);
    sample.elapsedSeconds = 14400;
    hours.coach.observe(sample, plan, 200, true, 700);
    assert(hours.spoken.last().startsWith("hour_many 0 0  4"));

    Fake power;
    sample = snapshot(plan);
    power.coach.observe(sample, plan, 200, true, 0);
    power.complete(100);
    power.complete(200);
    sample.telemetry.powerAvailable = true;
    sample.telemetry.powerWatts = 90;
    sample.elapsedSeconds = 1;
    power.coach.observe(sample, plan, 200, true, 1000);
    assert(power.spoken.last().startsWith("low"));
    power.complete(1100);
    sample.telemetry.powerWatts = 110;
    sample.elapsedSeconds = 30;
    power.coach.observe(sample, plan, 200, true, 30000);
    assert(power.spoken.last().startsWith("low"));
    sample.elapsedSeconds = 31;
    power.coach.observe(sample, plan, 200, true, 31000);
    assert(power.spoken.last().startsWith("high"));
    sample.state = WorkoutSnapshot::State::Paused;
    power.coach.observe(sample, plan, 200, true, 32000);
    assert(power.ready);

    Fake distance;
    sample = snapshot(plan);
    sample.interval.durationMeters = 1000;
    sample.interval.durationSeconds = 0;
    sample.intervalRemainingSeconds = 16;
    distance.coach.observe(sample, plan, 200, true, 0);
    distance.complete(100);
    assert(distance.spoken.last().startsWith("first_distance"));
    distance.complete(200);
    sample.intervalRemainingSeconds = 15;
    distance.coach.observe(sample, plan, 200, true, 1000);
    sample.intervalRemainingSeconds = 3;
    distance.coach.observe(sample, plan, 200, true, 2000);
    assert(distance.spoken.size() == 2);

    Fake paused;
    sample = snapshot(plan);
    sample.intervalRemainingSeconds = 16;
    paused.coach.observe(sample, plan, 200, true, 0);
    paused.complete(100);
    paused.complete(200);
    sample.state = WorkoutSnapshot::State::Paused;
    paused.coach.observe(sample, plan, 200, true, 300);
    sample.state = WorkoutSnapshot::State::Running;
    sample.intervalRemainingSeconds = 14;
    paused.coach.observe(sample, plan, 200, true, 400);
    assert(paused.spoken.size() == 2);

    Fake shortInterval;
    sample = snapshot(plan);
    sample.intervalRemainingSeconds = 3;
    shortInterval.coach.observe(sample, plan, 200, true, 0);
    assert(shortInterval.spoken.size() == 2);
    assert(shortInterval.spoken.first().startsWith("start "));
    assert(shortInterval.spoken.last().startsWith("first_timed "));
    shortInterval.complete(900); // The countdown waits until the first-interval announcement finishes and its delay expires.
    assert(shortInterval.spoken.last().startsWith("3"));

    Fake expired;
    expired.available = false;
    expired.coach.countdown(3, 0);
    expired.coach.poll(500); // The countdown is eligible immediately, but speech is still unavailable.
    assert(expired.spoken.isEmpty());
    expired.available = true;
    expired.coach.poll(1000); // It must be discarded once the next number is due.
    assert(expired.spoken.isEmpty());

    Fake disabled;
    sample = snapshot(plan);
    disabled.coach.observe(sample, plan, 200, false, 0);
    disabled.coach.poll(100);
    assert(disabled.spoken.isEmpty());
    sample.elapsedSeconds = 1;
    disabled.coach.observe(sample, plan, 200, true, 1000);
    assert(disabled.spoken.isEmpty());

    // Delayed TTS readiness (5 s and 15 s): initial workout & first interval announcements are preserved.
    for (const qint64 delayMs : {qint64(5000), qint64(15000)}) {
        Fake delayed;
        delayed.available = false;
        sample = snapshot(plan);
        delayed.coach.observe(sample, plan, 200, true, 0);
        assert(delayed.spoken.isEmpty());
        delayed.coach.poll(delayMs - 1000);
        assert(delayed.spoken.isEmpty());
        delayed.available = true;
        delayed.coach.poll(delayMs);
        assert(delayed.spoken.size() == 1);
        assert(delayed.spoken.last().startsWith("start "));
        delayed.complete(delayMs + 500);
        assert(delayed.spoken.size() == 2);
        assert(delayed.spoken.last().startsWith("first_timed "));
    }

    // TTS unavailable for >30 s across interval boundary: obsolete interval-0 messages are discarded,
    // and interval-1 coaching resumes once TTS becomes available.
    Fake acrossIntervals;
    acrossIntervals.available = false;
    sample = snapshot(plan);
    acrossIntervals.coach.observe(sample, plan, 200, true, 0);
    assert(acrossIntervals.spoken.isEmpty());
    acrossIntervals.coach.poll(31000);
    assert(acrossIntervals.spoken.isEmpty());
    sample.intervalIndex = 1;
    sample.interval = plan.intervals.last();
    sample.intervalRemainingSeconds = 120;
    sample.targetPowerWatts = 120;
    acrossIntervals.coach.observe(sample, plan, 200, true, 32000);
    assert(acrossIntervals.spoken.isEmpty());
    acrossIntervals.available = true;
    acrossIntervals.coach.poll(33000);
    assert(acrossIntervals.spoken.size() == 1);
    assert(acrossIntervals.spoken.last().startsWith("segment 0 120"));

    // Temporary TTS unavailability mid-ride: coaching resumes cleanly when TTS recovers.
    Fake tempOutage;
    sample = snapshot(plan);
    tempOutage.coach.observe(sample, plan, 200, true, 0);
    tempOutage.complete(100);
    tempOutage.complete(200);
    assert(tempOutage.spoken.size() == 2);
    tempOutage.available = false;
    sample.intervalIndex = 1;
    sample.interval = plan.intervals.last();
    sample.intervalRemainingSeconds = 120;
    sample.targetPowerWatts = 120;
    tempOutage.coach.observe(sample, plan, 200, true, 5000);
    assert(tempOutage.spoken.size() == 2);
    tempOutage.available = true;
    tempOutage.coach.poll(12000);
    assert(tempOutage.spoken.size() == 3);
    assert(tempOutage.spoken.last().startsWith("segment 0 120"));

    // Route coaching: start announcement + approaching climb intensity
    Fake routeCoach;
    QFile enFile(QStringLiteral(":/voice/coaching_en_GB.yaml"));
    if (enFile.open(QIODevice::ReadOnly)) {
        QString err;
        assert(routeCoach.coach.loadPhrases(enFile.readAll(), &err));
    }
    GpxRoute gpx;
    gpx.hasElevation = true;
    gpx.distanceMeters = 2000.0;
    RouteSegment s0;
    s0.index = 0;
    s0.kind = TerrainKind::Flat;
    s0.startDistanceMeters = 0.0;
    s0.endDistanceMeters = 800.0;
    RouteSegment s1;
    s1.index = 1;
    s1.kind = TerrainKind::HardClimb;
    s1.startDistanceMeters = 800.0;
    s1.endDistanceMeters = 2000.0;
    s1.averageGradePercent = 7.4;
    gpx.segments = {s0, s1};

    RouteRideSnapshot rs;
    rs.state = RouteRideSnapshot::State::Running;
    rs.currentSegmentIndex = 0;
    rs.nextSegmentIndex = 1;
    rs.distanceToNextSegmentMeters = 800.0;
    routeCoach.coach.observeRoute(rs, gpx, true, 0);
    assert(routeCoach.spoken.size() == 1);
    routeCoach.complete(100);
    rs.routePositionMeters = 600.0;
    rs.distanceToNextSegmentMeters = 200.0;
    routeCoach.coach.observeRoute(rs, gpx, true, 1000);
    assert(routeCoach.spoken.size() == 2);
    assert(routeCoach.spoken.last().contains("7.4"));
    return 0;
}
