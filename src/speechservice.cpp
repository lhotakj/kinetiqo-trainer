#include "speechservice.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTimer>

SpeechService::SpeechService(QObject *parent, const QString &engineOverride, const QVariantMap &engineParameters)
    : QObject(parent), m_engineOverride(engineOverride), m_engineParameters(engineParameters)
{
    m_status = tr("Speech engine not initialized.");
    m_stallTimer = new QTimer(this);
    m_stallTimer->setSingleShot(true);
    connect(m_stallTimer, &QTimer::timeout, this, &SpeechService::recoverStalledEngine);
}

SpeechService::~SpeechService()
{
    stop();
}

void SpeechService::createEngine()
{
    if (m_speech) disconnect(m_speech, nullptr, this, nullptr);
    delete m_speech;
    QString engine = m_engineOverride;
    if (engine.isEmpty()) {
#ifdef Q_OS_ANDROID
        engine = QStringLiteral("android");
#elif defined(Q_OS_WIN)
        const auto engines = QTextToSpeech::availableEngines();
        engine = engines.contains(QStringLiteral("winrt")) ? QStringLiteral("winrt") : QStringLiteral("sapi");
#else
        engine = QStringLiteral("speechd");
#endif
    }
    qInfo() << "[TTS] Creating speech engine" << engine;
    m_speech = new QTextToSpeech(engine, m_engineParameters, this);
    m_usable = false;
    m_inFlight = false;
    m_stallTimer->stop();
    connect(m_speech, &QTextToSpeech::stateChanged, this, [this](QTextToSpeech::State state) {
        qDebug() << "[TTS] Engine state" << state;
        if (state == QTextToSpeech::Error) {
            const bool wasSpeaking = m_inFlight;
            m_inFlight = false;
            m_stallTimer->stop();
            m_usable = false;
            const QString error = m_speech->errorString().isEmpty()
                ? tr("Install or enable a system speech service.") : m_speech->errorString();
            setStatus(tr("Speech unavailable: %1").arg(error));
            if (wasSpeaking) emit utteranceFinished();
        } else if (state == QTextToSpeech::Ready && !m_configuring) {
            const bool wasSpeaking = m_inFlight;
            m_inFlight = false;
            m_stallTimer->stop();
            if (!m_usable) configure();
            else emit changed();
            if (wasSpeaking) emit utteranceFinished();
        }
    });
    connect(m_speech, &QTextToSpeech::sayingWord, this,
            [this](const QString &, qsizetype, qsizetype start, qsizetype length) {
        emit wordSpoken(static_cast<int>(start), static_cast<int>(length));
    });
    connect(m_speech, &QTextToSpeech::errorOccurred, this,
            [this](QTextToSpeech::ErrorReason, const QString &error) {
        qWarning() << "[TTS] Engine error:" << error;
        const bool wasSpeaking = m_inFlight;
        m_inFlight = false;
        m_stallTimer->stop();
        m_usable = false;
        setStatus(tr("Speech unavailable: %1").arg(error.isEmpty()
            ? tr("Install or enable a system speech service.") : error));
        if (wasSpeaking) emit utteranceFinished();
    });
    if (m_speech->state() == QTextToSpeech::Error &&
        m_speech->errorReason() != QTextToSpeech::ErrorReason::NoError) {
        qWarning() << "[TTS] Cannot initialize speech engine" << engine << ":" << m_speech->errorString();
        const QString error = m_speech->errorString().isEmpty()
            ? tr("Install or enable a system speech service.") : m_speech->errorString();
        setStatus(tr("Speech unavailable: %1").arg(error));
    } else {
        setStatus(tr("Initializing speech engine..."));
        QTimer::singleShot(0, this, [this] { configure(); });
    }
}

void SpeechService::start()
{
    if (!m_speech) createEngine();
}

void SpeechService::setStatus(const QString &status)
{
    if (m_status == status) return;
    m_status = status;
    emit changed();
}

void SpeechService::setPreferences(const QString &locale, const QString &voice)
{
    const bool resetDefaultVoice = !m_voicePreference.isEmpty() && voice.isEmpty();
    stop();
    m_localePreference = locale;
    m_voicePreference = voice;
    m_usable = false;
    if (resetDefaultVoice && m_speech) {
        createEngine();
        return;
    }
    configure();
}

void SpeechService::stop()
{
    // Stopping the WinRT engine mid-utterance is suspected to crash in queued QAudioSink
    // callbacks on Windows; utterances are short, so let them finish there.
    const bool skipStop = m_speech && m_speech->engine() == QStringLiteral("winrt");
    if (m_speech && !skipStop && m_speech->state() != QTextToSpeech::Error)
        m_speech->stop(QTextToSpeech::BoundaryHint::Immediate);
    if (!skipStop || !m_speech || m_speech->state() != QTextToSpeech::Speaking) {
        m_inFlight = false;
        m_stallTimer->stop();
    }
}

QString SpeechService::activeLocale() const
{
    return m_speech && m_speech->state() == QTextToSpeech::Ready
        ? m_speech->locale().bcp47Name() : QString();
}

QString SpeechService::setupGuidance() const
{
#ifdef Q_OS_ANDROID
    return tr("Coaching phrases are included for English, Czech, Slovak, Polish, German, French, Italian, Hungarian and other major European languages. Android: open Settings → System → Languages & input → Text-to-speech output. Select an installed engine (for example Speech Services by Google), download the matching voice, then restart the application. Menu names vary by phone and TV manufacturer.");
#elif defined(Q_OS_WIN)
    return tr("Coaching phrases are included for English, Czech, Slovak, Polish, German, French, Italian, Hungarian and other major European languages. Windows: open Settings → Time & language → Speech. Install the matching language or speech pack, then restart the application. Also check that Windows has a default speech voice selected.");
#else
    return tr("Coaching phrases are included for English, Czech, Slovak, Polish, German, French, Italian, Hungarian and other major European languages. Linux: install and start Speech Dispatcher and a matching speech synthesizer/voice (for example espeak-ng with speech-dispatcher). Ensure the speech-dispatcher service is running in your desktop session, then restart the application. Package names vary by distribution.");
#endif
}

QList<QLocale> SpeechService::locales() const
{
    QList<QLocale> result;
    if (!m_speech || m_speech->state() == QTextToSpeech::Error) return result;
    for (const auto &locale : m_speech->availableLocales()) {
        if (QStringList{QStringLiteral("en"), QStringLiteral("cs"), QStringLiteral("sk"), QStringLiteral("pl"), QStringLiteral("de"), QStringLiteral("fr"), QStringLiteral("it"), QStringLiteral("hu"), QStringLiteral("nl"), QStringLiteral("es"), QStringLiteral("pt"), QStringLiteral("ro"), QStringLiteral("bg"), QStringLiteral("el"), QStringLiteral("hr"), QStringLiteral("sr"), QStringLiteral("sl"), QStringLiteral("uk"), QStringLiteral("ru"), QStringLiteral("da"), QStringLiteral("sv"), QStringLiteral("nb"), QStringLiteral("fi"), QStringLiteral("et"), QStringLiteral("lv"), QStringLiteral("lt"), QStringLiteral("tr")}.contains(locale.bcp47Name().section(QLatin1Char('-'), 0, 0).toLower()) &&
            !result.contains(locale))
            result.append(locale);
    }
    return result;
}

QString SpeechService::describeVoice(const QVoice &voice) const
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("version"), 1},
        {QStringLiteral("engine"), m_speech->engine()},
        {QStringLiteral("locale"), voice.locale().bcp47Name()},
        {QStringLiteral("name"), voice.name()},
        {QStringLiteral("gender"), static_cast<int>(voice.gender())},
        {QStringLiteral("age"), static_cast<int>(voice.age())}
    }).toJson(QJsonDocument::Compact));
}

QList<SpeechService::VoiceOption> SpeechService::voices() const
{
    QList<VoiceOption> result;
    if (!m_speech || m_speech->state() != QTextToSpeech::Ready) return result;
    for (const auto &voice : m_speech->availableVoices()) {
        result.append({describeVoice(voice),
                       QStringLiteral("%1 (%2, %3)").arg(
                           voice.name(), voice.locale().bcp47Name(),
                           QVoice::genderName(voice.gender()))});
    }
    return result;
}

void SpeechService::configure()
{
    if (!m_speech || m_configuring || m_speech->state() != QTextToSpeech::Ready) return;
    m_configuring = true;
    m_usable = false;
    m_usingFallbackLanguage = false;
    const auto available = locales();
    QLocale selected;
    bool found = false;
    if (m_localePreference.isEmpty()) {
        // Respect the operating-system language when we have a matching coaching
        // catalog and installed TTS locale. English is the preferred fallback.
        const QLocale systemLocale = QLocale::system();
        // Prefer an exact language-and-region match so en-GB and en-US
        // select their corresponding phrase catalogs when both voices exist.
        for (const auto &locale : available) {
            if (locale.language() == systemLocale.language() &&
                locale.territory() == systemLocale.territory()) {
                selected = locale;
                found = true;
                break;
            }
        }
        if (!found) {
            for (const auto &locale : available) {
                if (locale.language() == systemLocale.language()) {
                    selected = locale;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (const auto &locale : available) {
                if (locale.language() == QLocale::English) {
                    selected = locale;
                    found = true;
                    break;
                }
            }
        }
        if (!found && !available.isEmpty()) {
            selected = available.first();
            found = true;
        }
    } else {
        const QLocale requested(m_localePreference);
        for (const auto &locale : available) {
            if (locale.bcp47Name().compare(m_localePreference, Qt::CaseInsensitive) == 0) {
                selected = locale;
                found = true;
                break;
            }
        }
        if (!found) {
            for (const auto &locale : available) {
                if (requested.language() != QLocale::C &&
                    locale.language() == requested.language()) {
                    selected = locale;
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found) {
        m_configuring = false;
        setStatus(m_localePreference.isEmpty()
            ? tr("No supported speech voice is installed. Install an English, Czech, Slovak, Polish, German, French, Italian, Hungarian or another supported European language voice.")
            : tr("The selected language is not available in the supported coaching catalogs or installed speech voices. Choose English, Czech, Slovak, Polish, German, French, Italian, Hungarian or another supported European language, or install a matching voice."));
        emit changed();
        return;
    }
    if (m_speech->locale() != selected) m_speech->setLocale(selected);
    if (m_speech->state() != QTextToSpeech::Ready) {
        m_configuring = false;
        setStatus(tr("Initializing speech language..."));
        return;
    }
    if (m_speech->locale() != selected) {
        m_configuring = false;
        setStatus(tr("The selected speech language could not be activated."));
        emit changed();
        return;
    }
    auto availableVoices = m_speech->availableVoices();
    if (availableVoices.isEmpty() && m_localePreference.isEmpty() &&
        selected.language() != QLocale::English) {
        // Some providers advertise a locale but do not have its voice data
        // installed. In automatic mode, retry with English before failing.
        for (const auto &locale : available) {
            if (locale.language() == QLocale::English) {
                selected = locale;
                m_speech->setLocale(selected);
                if (m_speech->state() == QTextToSpeech::Ready &&
                    m_speech->locale() == selected)
                    availableVoices = m_speech->availableVoices();
                break;
            }
        }
    }
    if (availableVoices.isEmpty()) {
        m_configuring = false;
        setStatus(tr("No voice is available for the selected language. Install its voice in system settings or choose another language."));
        emit changed();
        return;
    }
    if (!m_voicePreference.isEmpty()) {
        // A saved voice from a previous language must not block automatic
        // system-language selection after the OS language has changed.
        const auto savedDescriptor = QJsonDocument::fromJson(m_voicePreference.toUtf8()).object();
        const QLocale savedVoiceLocale(savedDescriptor.value(QStringLiteral("locale")).toString());
        if (!savedDescriptor.isEmpty() && savedVoiceLocale.language() != selected.language())
            m_voicePreference.clear();
    }
    if (!m_voicePreference.isEmpty()) {
        QList<QVoice> matches;
        for (const auto &voice : availableVoices)
            if (describeVoice(voice) == m_voicePreference) matches.append(voice);
        if (matches.size() != 1) {
            m_configuring = false;
            setStatus(tr("Selected voice is unavailable or ambiguous. Choose another voice."));
            emit changed();
            return;
        }
        m_speech->setVoice(matches.first());
        if (m_speech->voice().name() != matches.first().name() ||
            m_speech->voice().locale() != matches.first().locale()) {
            m_configuring = false;
            setStatus(tr("The selected voice could not be activated."));
            emit changed();
            return;
        }
    }
    m_usable = true;
    m_configuring = false;
    m_usingFallbackLanguage = m_localePreference.isEmpty() &&
        selected.language() != QLocale::system().language();
    qInfo() << "[TTS] Configured engine" << m_speech->engine()
            << "locale=" << selected.bcp47Name()
            << "fallback=" << m_usingFallbackLanguage;
    if (m_usingFallbackLanguage) {
        setStatus(tr("Voice coaching ready in %1. The system language is not supported by the coaching catalog or its voice is unavailable; using this language as a fallback.")
                      .arg(selected.nativeLanguageName()));
    } else {
        setStatus(tr("Voice coaching ready."));
    }
    emit changed();
}

QString SpeechService::defaultPreviewText() const
{
    return tr("Get ready for the next segment.");
}

bool SpeechService::speak()
{
    return speak(defaultPreviewText());
}

bool SpeechService::isReady() const
{
    return m_usable && !m_inFlight && m_speech && m_speech->state() == QTextToSpeech::Ready;
}

bool SpeechService::speak(const QString &text)
{
    if (text.isEmpty() || !isReady())
        return false;
    qDebug() << "[TTS] Speaking" << text;
    m_inFlight = true;
    m_stallTimer->start(m_stallBaseMs + m_stallPerCharacterMs * static_cast<int>(text.size()));
    m_speech->say(text);
    return true;
}

void SpeechService::setStallTimeout(int baseMs, int perCharacterMs)
{
    m_stallBaseMs = qMax(0, baseMs);
    m_stallPerCharacterMs = qMax(0, perCharacterMs);
}

// Some backends never report completion; Qt's WinRT engine suspends its audio sink on an
// underrun and stays in Speaking forever. Replace the engine so coaching can continue.
void SpeechService::recoverStalledEngine()
{
    if (!m_inFlight || !m_speech) return;
    qWarning() << "[TTS] Utterance did not finish within" << m_stallTimer->interval()
               << "ms; engine" << m_speech->engine() << "state" << m_speech->state()
               << "- recreating speech engine";
    QTextToSpeech *stalled = m_speech;
    disconnect(stalled, nullptr, this, nullptr);
    m_speech = nullptr;
    stalled->deleteLater();
    m_inFlight = false;
    emit utteranceFinished();
    createEngine();
}
