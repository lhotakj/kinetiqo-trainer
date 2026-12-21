#pragma once

#include <QObject>
#include <QLocale>
#include <QTextToSpeech>
#include <QTimer>
#include <QVoice>

class SpeechService : public QObject {
    Q_OBJECT
public:
    struct VoiceOption {
        QString descriptor;
        QString label;
    };

    explicit SpeechService(QObject *parent = nullptr, const QString &engineOverride = {},
                           const QVariantMap &engineParameters = {});
    ~SpeechService() override;

    void setPreferences(const QString &locale, const QString &voice);
    void start();
    void stop();
    bool speak();
    bool speak(const QString &text);
    QString defaultPreviewText() const;
    bool isReady() const;
    bool isUsable() const { return m_usable; }
    QString status() const { return m_status; }
    QString activeLocale() const;
    bool usingFallbackLanguage() const { return m_usingFallbackLanguage; }
    QString setupGuidance() const;
    QList<QLocale> locales() const;
    QList<VoiceOption> voices() const;
    void setStallTimeout(int baseMs, int perCharacterMs);

signals:
    void changed();
    void wordSpoken(int start, int length);
    void utteranceFinished();

private:
    void createEngine();
    void configure();
    void setStatus(const QString &status);
    QString describeVoice(const QVoice &voice) const;
    void recoverStalledEngine();

    QTextToSpeech *m_speech = nullptr;
    QTimer *m_stallTimer = nullptr;
    int m_stallBaseMs = 8000;
    int m_stallPerCharacterMs = 150;
    QString m_localePreference;
    QString m_voicePreference;
    QString m_status;
    QString m_engineOverride;
    QVariantMap m_engineParameters;
    bool m_configuring = false;
    bool m_usable = false;
    bool m_inFlight = false;
    bool m_usingFallbackLanguage = false;
};
