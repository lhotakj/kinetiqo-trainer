#include "../src/speechservice.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <tuple>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

using VoiceData = QList<std::tuple<QString, QLocale, QVoice::Gender, QVoice::Age>>;
Q_DECLARE_METATYPE(VoiceData)

static void pump(int milliseconds)
{
    QElapsedTimer timer;
    timer.start();
    do {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    } while (timer.elapsed() < milliseconds);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    SpeechService speech(nullptr, QStringLiteral("mock"),
                         {{QStringLiteral("delayedInitialization"), true},
                          {QStringLiteral("delayedStart"), true}});
    speech.setPreferences({}, {});
    speech.start();
    assert(!speech.speak());
    pump(100);
    assert(speech.status().contains(QStringLiteral("Voice coaching ready")));
    assert(!speech.setupGuidance().isEmpty());
    assert(!speech.activeLocale().isEmpty());
    assert(speech.locales().size() >= 2);
    const auto voices = speech.voices();
    assert(voices.size() == 2);
    assert(voices.first().descriptor != voices.last().descriptor);
    speech.setPreferences({}, voices.last().descriptor);
    assert(speech.status().contains(QStringLiteral("Voice coaching ready")));
    assert(speech.speak());
    assert(!speech.isReady());
    assert(!speech.speak(QStringLiteral("must not interrupt")));
    speech.stop();
    pump(20);
    assert(speech.findChild<QTextToSpeech *>()->state() == QTextToSpeech::Ready);
    assert(speech.speak(QStringLiteral("One")));
    pump(2000);
    assert(speech.isReady());

    // An engine that never reports completion must be replaced so speech can continue.
    int finished = 0;
    QObject::connect(&speech, &SpeechService::utteranceFinished, [&finished] { ++finished; });
    speech.setStallTimeout(300, 0);
    assert(speech.speak(QStringLiteral("One two three four five six seven eight nine ten")));
    speech.findChild<QTextToSpeech *>()->pause(QTextToSpeech::BoundaryHint::Immediate);
    pump(1000);
    assert(finished == 1);
    assert(speech.status().contains(QStringLiteral("Voice coaching ready")));
    assert(speech.isReady());
    assert(speech.speak(QStringLiteral("One")));
    pump(2000);
    assert(speech.isReady());
    assert(finished == 2);
    speech.setStallTimeout(8000, 150);
    speech.setPreferences({}, QStringLiteral("unavailable"));
    assert(!speech.speak());
    assert(speech.status().contains(QStringLiteral("unavailable")));
    speech.setPreferences({}, {});
    pump(100);
    assert(speech.status().contains(QStringLiteral("Voice coaching ready")));
    speech.setPreferences(QStringLiteral("fr-FR"), {});
    assert(!speech.speak());
    assert(speech.status().contains(QStringLiteral("selected language")));

    const QLocale english(QLocale::English, QLocale::UnitedKingdom);
    const VoiceData duplicates{
        {QStringLiteral("Same"), english, QVoice::Unknown, QVoice::Adult},
        {QStringLiteral("Same"), english, QVoice::Unknown, QVoice::Adult}
    };
    SpeechService ambiguous(nullptr, QStringLiteral("mock"),
                            {{QStringLiteral("voices"), QVariant::fromValue(duplicates)}});
    ambiguous.start();
    pump(10);
    const auto duplicateVoices = ambiguous.voices();
    assert(duplicateVoices.size() == 2);
    assert(duplicateVoices.first().descriptor == duplicateVoices.last().descriptor);
    ambiguous.setPreferences({}, duplicateVoices.first().descriptor);
    assert(!ambiguous.speak());
    assert(ambiguous.status().contains(QStringLiteral("ambiguous")));

    const VoiceData unsupported{
        {QStringLiteral("Voice"), QLocale(QLocale::Japanese, QLocale::Japan), QVoice::Unknown, QVoice::Adult}
    };
    SpeechService unsupportedLanguage(nullptr, QStringLiteral("mock"),
                                      {{QStringLiteral("voices"), QVariant::fromValue(unsupported)}});
    unsupportedLanguage.start();
    pump(10);
    assert(unsupportedLanguage.locales().isEmpty());
    assert(!unsupportedLanguage.speak());

    // Delayed initialization & recovery after an unavailable voice keeps speech usable.
    SpeechService delayedInit(nullptr, QStringLiteral("mock"),
                              {{QStringLiteral("delayedInitialization"), true},
                               {QStringLiteral("delayedStart"), true}});
    delayedInit.start();
    assert(!delayedInit.isReady());
    assert(!delayedInit.speak(QStringLiteral("too early")));
    pump(100);
    assert(delayedInit.isReady());
    assert(delayedInit.speak(QStringLiteral("now ready")));
    pump(2000);
    assert(delayedInit.isReady());

    SpeechService missing(nullptr, QStringLiteral("missing-test-engine"));
    missing.start();
    assert(!missing.speak());
    assert(missing.status().contains(QStringLiteral("unavailable")));
    return 0;
}
