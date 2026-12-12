#include "speechservice.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

SpeechService::SpeechService(QObject *parent, const QString &engineOverride, const QVariantMap &engineParameters)
    : QObject(parent), m_engineOverride(engineOverride), m_engineParameters(engineParameters)
{
    m_status = tr("Speech engine not initialized.");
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
    m_speech = new QTextToSpeech(engine, m_engineParameters, this);
    m_usable = false;
    m_inFlight = false;
    connect(m_speech, &QTextToSpeech::stateChanged, this, [this](QTextToSpeech::State state) {
        if (state == QTextToSpeech::Error) {
            m_usable = false;
            const QString error = m_speech->errorString().isEmpty()
                ? tr("Install or enable a system speech service.") : m_speech->errorString();
            setStatus(tr("Speech unavailable: %1").arg(error));
        } else if (state == QTextToSpeech::Ready && !m_configuring) {
            const bool wasSpeaking = m_inFlight;
            m_inFlight = false;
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
        m_usable = false;
        setStatus(tr("Speech unavailable: %1").arg(error.isEmpty()
            ? tr("Install or enable a system speech service.") : error));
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

void SpeechService::retry()
{
    stop();
    createEngine();
}

void SpeechService::stop()
{
    // Stopping the WinRT engine mid-utterance is suspected to crash in queued QAudioSink
    // callbacks on Windows; utterances are short, so let them finish there.
    const bool skipStop = m_speech && m_speech->engine() == QStringLiteral("winrt");
    if (m_speech && !skipStop && m_speech->state() != QTextToSpeech::Error)
        m_speech->stop(QTextToSpeech::BoundaryHint::Immediate);
    m_inFlight = false;
}

QList<QLocale> SpeechService::locales() const
{
    QList<QLocale> result;
    if (!m_speech || m_speech->state() == QTextToSpeech::Error) return result;
    for (const auto &locale : m_speech->availableLocales())
        if (locale.language() == QLocale::English && !result.contains(locale))
            result.append(locale);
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
    if (!m_speech || m_speech->state() != QTextToSpeech::Ready ||
        m_speech->locale().language() != QLocale::English) return result;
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
    const auto available = locales();
    QLocale selected;
    bool found = false;
    if (m_localePreference.isEmpty()) {
        const QLocale current = m_speech->locale();
        if (current.language() == QLocale::English && available.contains(current)) {
            selected = current;
            found = true;
        } else if (!available.isEmpty()) {
            selected = available.first();
            found = true;
        }
    } else {
        for (const auto &locale : available) {
            if (locale.bcp47Name() == m_localePreference) {
                selected = locale;
                found = true;
                break;
            }
        }
    }
    if (!found) {
        m_configuring = false;
        setStatus(tr("No selected English speech language is available. Install a voice in system settings."));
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
    const auto availableVoices = m_speech->availableVoices();
    if (availableVoices.isEmpty()) {
        m_configuring = false;
        setStatus(tr("No voice is available for the selected language. Install one in system settings."));
        emit changed();
        return;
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
    setStatus(tr("Voice coaching ready."));
    emit changed();
}

bool SpeechService::speak()
{
    return speak(tr("Get ready for the next segment."));
}

bool SpeechService::isReady() const
{
    return m_usable && !m_inFlight && m_speech && m_speech->state() == QTextToSpeech::Ready;
}

bool SpeechService::speak(const QString &text)
{
    if (text.isEmpty() || !isReady())
        return false;
    m_inFlight = true;
    m_speech->say(text);
    return true;
}
