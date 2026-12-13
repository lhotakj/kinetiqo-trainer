#include "androidantusb.h"
#include "antplusprotocol.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonDocument>
#include <QPointer>
#include <QThread>
#include <QWaitCondition>
#include <algorithm>
#include <atomic>
#include <vector>

#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace {

#ifdef Q_OS_ANDROID
QPointer<AndroidAntUsb> g_activePermissionListener;

void JNICALL onUsbPermissionResult(JNIEnv *env, jclass, jboolean granted, jstring deviceName)
{
    const QString name = deviceName ? QJniObject(deviceName).toString() : QString();
    Q_UNUSED(env);
    if (g_activePermissionListener) {
        QMetaObject::invokeMethod(g_activePermissionListener, [listener = g_activePermissionListener, granted, name] {
            if (listener) emit listener->usbPermissionResult(granted == JNI_TRUE, name);
        }, Qt::QueuedConnection);
    }
}

void ensureNativeRegistered()
{
    static bool registered = false;
    if (registered) return;
    QJniEnvironment env;
    jclass clazz = env.findClass("org/kinetiqo/trainer/AntUsbManager");
    if (!clazz) return;
    static const JNINativeMethod methods[] = {
        {"nativeOnUsbPermissionResult", "(ZLjava/lang/String;)V",
         reinterpret_cast<void *>(onUsbPermissionResult)},
    };
    env.registerNativeMethods(clazz, methods, 1);
    registered = true;
}

QJniObject androidContext()
{
    return QNativeInterface::QAndroidApplication::context();
}
#endif

} // namespace

class AndroidAntUsb::Worker final : public QObject {
    Q_OBJECT
public:
    Worker(QString target, QByteArray networkKey)
        : m_target(std::move(target)), m_networkKey(std::move(networkKey))
    {}

    struct Command {
        enum class Kind { Connect, Disconnect, DisconnectAll, SetTargetPower };
        Kind kind;
        uint16_t deviceNumber = 0;
        uint8_t deviceType = 0;
        uint8_t transmissionType = 0;
        int watts = 0;
    };

    void enqueueCommand(const Command &cmd)
    {
        QMutexLocker lock(&m_mutex);
        m_commands.append(cmd);
    }

    void requestStop()
    {
        m_stopRequested.store(true, std::memory_order_relaxed);
    }

public slots:
    void run()
    {
#ifdef Q_OS_ANDROID
        const QJniObject ctx = androidContext();
        const QJniObject jTarget = QJniObject::fromString(m_target);
        const jboolean opened = QJniObject::callStaticMethod<jboolean>(
            "org/kinetiqo/trainer/AntUsbManager",
            "open",
            "(Landroid/content/Context;Ljava/lang/String;)Z",
            ctx.object<jobject>(),
            jTarget.object<jstring>());
        if (!opened) {
            emit message(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("error")},
                {QStringLiteral("text"), QStringLiteral("Could not open ANT+ USB dongle (check USB permission)")},
            });
            emit done(1);
            return;
        }

        emit message(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("adapter")},
            {QStringLiteral("target"), m_target},
        });

        int exitCode = runSession(ctx);

        QJniObject::callStaticMethod<void>(
            "org/kinetiqo/trainer/AntUsbManager",
            "close",
            "()V");
        emit done(exitCode);
#else
        emit done(1);
#endif
    }

signals:
    void message(const QJsonObject &msg);
    void done(int exitCode);

private:
#ifdef Q_OS_ANDROID
    struct Slot {
        enum class Kind { Free, Search, Paired };
        Kind kind = Kind::Free;
        uint8_t searchType = 0;
        AntPlus::DeviceId id;
        qint64 connectedMs = 0;
        qint64 lastDataMs = 0;
        AntPlus::CrankCadenceState cadence;
        AntPlus::HeartRateRrState rr;
    };

    bool writeFrame(uint8_t msgId, const QByteArray &data)
    {
        const QByteArray frame = AntPlus::encodeFrame(msgId, data);
        QJniEnvironment env;
        jbyteArray arr = env->NewByteArray(frame.size());
        if (!arr) return false;
        env->SetByteArrayRegion(arr, 0, frame.size(), reinterpret_cast<const jbyte *>(frame.constData()));
        const jint written = QJniObject::callStaticMethod<jint>(
            "org/kinetiqo/trainer/AntUsbManager",
            "writeBulk",
            "([BI)I",
            arr,
            static_cast<jint>(200));
        env->DeleteLocalRef(arr);
        return written == frame.size();
    }

    QList<AntPlus::Frame> readFrames(int timeoutMs)
    {
        const QJniObject bytesObj = QJniObject::callStaticObjectMethod(
            "org/kinetiqo/trainer/AntUsbManager",
            "readBulk",
            "(I)[B",
            static_cast<jint>(timeoutMs));
        if (bytesObj.isValid()) {
            QJniEnvironment env;
            const auto arr = bytesObj.object<jbyteArray>();
            const jsize len = env->GetArrayLength(arr);
            if (len > 0) {
                QByteArray chunk(len, Qt::Uninitialized);
                env->GetByteArrayRegion(arr, 0, len, reinterpret_cast<jbyte *>(chunk.data()));
                m_rxBuffer.append(chunk);
            }
        }
        return AntPlus::decodeFrames(m_rxBuffer);
    }

    bool waitChannelResponse(uint8_t ch, int timeoutMs, uint8_t *outCode = nullptr)
    {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeoutMs && !m_stopRequested.load(std::memory_order_relaxed)) {
            const auto frames = readFrames(50);
            for (const auto &f : frames) {
                if (f.msgId == static_cast<uint8_t>(AntPlus::MessageId::ChannelResponse) && f.data.size() >= 3) {
                    const uint8_t respCh = static_cast<uint8_t>(f.data.at(0));
                    const uint8_t code = static_cast<uint8_t>(f.data.at(2));
                    if (respCh == ch) {
                        if (code == 0x03 || code == 0x01) { // TxComplete / RxFail
                            m_backlog.append(f);
                            continue;
                        }
                        if (outCode) *outCode = code;
                        return code == 0x00;
                    }
                }
                m_backlog.append(f);
            }
        }
        return false;
    }

    void closeAndUnassign(uint8_t ch)
    {
        writeFrame(static_cast<uint8_t>(AntPlus::MessageId::CloseChannel), QByteArray(1, static_cast<char>(ch)));
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 500 && !m_stopRequested.load(std::memory_order_relaxed)) {
            const auto frames = readFrames(40);
            bool closed = false;
            for (const auto &f : frames) {
                if (f.msgId == static_cast<uint8_t>(AntPlus::MessageId::ChannelResponse) && f.data.size() >= 3) {
                    const uint8_t respCh = static_cast<uint8_t>(f.data.at(0));
                    const uint8_t code = static_cast<uint8_t>(f.data.at(2));
                    if (respCh == ch && (code == 0x07 || code == 0x15)) {
                        closed = true;
                        break;
                    }
                }
            }
            if (closed) break;
        }
        writeFrame(static_cast<uint8_t>(AntPlus::MessageId::UnassignChannel), QByteArray(1, static_cast<char>(ch)));
        waitChannelResponse(ch, 300);
        if (ch < m_slots.size())
            m_slots[ch] = Slot{};
    }

    bool openChannel(uint8_t ch, const AntPlus::DeviceId &id, uint8_t searchTimeout,
                     uint8_t lowPrioTimeout, bool backgroundScan)
    {
        QByteArray assign;
        assign.append(static_cast<char>(ch));
        assign.append(static_cast<char>(0x00)); // Slave
        assign.append(static_cast<char>(0x00)); // Network 0
        if (backgroundScan) assign.append(static_cast<char>(0x01));
        if (!writeFrame(static_cast<uint8_t>(AntPlus::MessageId::AssignChannel), assign) ||
            !waitChannelResponse(ch, 800)) {
            if (!backgroundScan) return false;
            assign.truncate(3);
            if (!writeFrame(static_cast<uint8_t>(AntPlus::MessageId::AssignChannel), assign) ||
                !waitChannelResponse(ch, 800))
                return false;
        }

        QByteArray chanId(5, 0);
        chanId[0] = static_cast<char>(ch);
        chanId[1] = static_cast<char>(id.deviceNumber & 0xFF);
        chanId[2] = static_cast<char>((id.deviceNumber >> 8) & 0xFF);
        chanId[3] = static_cast<char>(id.deviceType);
        chanId[4] = static_cast<char>(id.transmissionType);
        if (!writeFrame(static_cast<uint8_t>(AntPlus::MessageId::SetChannelId), chanId) ||
            !waitChannelResponse(ch, 800))
            return false;

        const uint16_t period = AntPlus::channelPeriodForType(id.deviceType);
        QByteArray periodBytes(3, 0);
        periodBytes[0] = static_cast<char>(ch);
        periodBytes[1] = static_cast<char>(period & 0xFF);
        periodBytes[2] = static_cast<char>((period >> 8) & 0xFF);
        if (!writeFrame(static_cast<uint8_t>(AntPlus::MessageId::SetChannelPeriod), periodBytes) ||
            !waitChannelResponse(ch, 800))
            return false;

        QByteArray freq(2, 0);
        freq[0] = static_cast<char>(ch);
        freq[1] = static_cast<char>(AntPlus::kAntRfFrequency);
        if (!writeFrame(static_cast<uint8_t>(AntPlus::MessageId::SetChannelRfFreq), freq) ||
            !waitChannelResponse(ch, 800))
            return false;

        QByteArray st(2, 0);
        st[0] = static_cast<char>(ch);
        st[1] = static_cast<char>(searchTimeout);
        if (!writeFrame(static_cast<uint8_t>(AntPlus::MessageId::SetSearchTimeout), st) ||
            !waitChannelResponse(ch, 800))
            return false;

        QByteArray lp(2, 0);
        lp[0] = static_cast<char>(ch);
        lp[1] = static_cast<char>(lowPrioTimeout);
        writeFrame(static_cast<uint8_t>(AntPlus::MessageId::SetLowPrioritySearchTimeout), lp);
        waitChannelResponse(ch, 500);

        if (!writeFrame(static_cast<uint8_t>(AntPlus::MessageId::OpenChannel), QByteArray(1, static_cast<char>(ch))) ||
            !waitChannelResponse(ch, 800))
            return false;

        return true;
    }

    int findFreeSlot() const
    {
        for (int i = 0; i < static_cast<int>(m_slots.size()); ++i) {
            if (m_slots[i].kind == Slot::Kind::Free) return i;
        }
        return -1;
    }

    void ensureSearchChannels()
    {
        static constexpr uint8_t kSearchTypes[] = {
            static_cast<uint8_t>(AntPlus::DeviceType::HeartRate),
            static_cast<uint8_t>(AntPlus::DeviceType::BikePower),
            static_cast<uint8_t>(AntPlus::DeviceType::FitnessEquipment),
            static_cast<uint8_t>(AntPlus::DeviceType::BikeSpeedCadence),
            static_cast<uint8_t>(AntPlus::DeviceType::BikeCadence),
        };
        for (uint8_t dt : kSearchTypes) {
            bool active = false;
            for (const auto &s : m_slots) {
                if (s.kind == Slot::Kind::Search && s.searchType == dt) {
                    active = true;
                    break;
                }
            }
            if (active) continue;
            const int ch = findFreeSlot();
            if (ch < 0) break;
            AntPlus::DeviceId wild{0, dt, 0};
            if (openChannel(static_cast<uint8_t>(ch), wild, 0, 0xFF, true)) {
                m_slots[ch].kind = Slot::Kind::Search;
                m_slots[ch].searchType = dt;
            }
        }
    }

    void handleFrame(const AntPlus::Frame &f, qint64 nowMs)
    {
        if (f.msgId != static_cast<uint8_t>(AntPlus::MessageId::BroadcastData) &&
            f.msgId != static_cast<uint8_t>(AntPlus::MessageId::AcknowledgedData))
            return;
        if (f.data.size() < 9) return;
        const uint8_t ch = static_cast<uint8_t>(f.data.at(0));
        if (ch >= m_slots.size()) return;

        Slot &slot = m_slots[ch];
        const QByteArray payload = f.data.mid(1, 8);
        if (slot.kind == Slot::Kind::Search) {
            const AntPlus::DeviceId id = AntPlus::parseExtendedDeviceId(f.data);
            if (!id.isValid()) return;
            const QString key = id.key();
            if (!m_found.contains(key)) {
                m_found.insert(key, id);
                emit message(QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("device")},
                    {QStringLiteral("id"), id.toJson()},
                    {QStringLiteral("name"), QStringLiteral("%1 [%2]").arg(AntPlus::profileNameForType(id.deviceType)).arg(id.deviceNumber)},
                    {QStringLiteral("profile"), AntPlus::profileNameForType(id.deviceType)},
                });
            }
        } else if (slot.kind == Slot::Kind::Paired) {
            slot.lastDataMs = nowMs;
            const AntPlus::TelemetrySample sample = AntPlus::decodeTelemetryPayload(
                slot.id.deviceType, payload, slot.cadence, slot.rr, nowMs);
            if (!sample.isEmpty()) {
                emit message(QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("telemetry")},
                    {QStringLiteral("id"), slot.id.toJson()},
                    {QStringLiteral("data"), sample.toJson()},
                });
            }
        }
    }

    int runSession(const QJniObject &ctx)
    {
        m_slots.assign(8, Slot{});
        writeFrame(static_cast<uint8_t>(AntPlus::MessageId::ResetSystem), QByteArray(1, 0x00));
        QThread::msleep(550);
        readFrames(50);

        QByteArray netKey(1, 0x00);
        netKey.append(m_networkKey.size() == 8 ? m_networkKey : AntPlus::defaultNetworkKey());
        if (!writeFrame(static_cast<uint8_t>(AntPlus::MessageId::SetNetworkKey), netKey) ||
            !waitChannelResponse(0, 1000)) {
            emit message(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("error")},
                {QStringLiteral("text"), QStringLiteral("ANT+ USB dongle failed to set network key")},
            });
            return 1;
        }

        writeFrame(static_cast<uint8_t>(AntPlus::MessageId::EnableExtendedMessages), QByteArray::fromHex("0001"));
        waitChannelResponse(0, 600);

        ensureSearchChannels();
        emit message(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("status")},
            {QStringLiteral("text"), QStringLiteral("ANT+ USB scanning active")},
        });

        QElapsedTimer clock;
        clock.start();
        qint64 lastPresenceCheckMs = 0;

        while (!m_stopRequested.load(std::memory_order_relaxed)) {
            QList<Command> pending;
            {
                QMutexLocker lock(&m_mutex);
                pending.swap(m_commands);
            }
            for (const Command &cmd : pending) {
                if (cmd.kind == Command::Kind::Connect) {
                    AntPlus::DeviceId id{cmd.deviceNumber, cmd.deviceType, cmd.transmissionType};
                    bool already = false;
                    for (const auto &s : m_slots) {
                        if (s.kind == Slot::Kind::Paired && s.id == id) {
                            already = true;
                            break;
                        }
                    }
                    if (!already) {
                        int ch = findFreeSlot();
                        if (ch < 0) {
                            for (int i = 0; i < static_cast<int>(m_slots.size()); ++i) {
                                if (m_slots[i].kind == Slot::Kind::Search) {
                                    closeAndUnassign(static_cast<uint8_t>(i));
                                    ch = i;
                                    break;
                                }
                            }
                        }
                        if (ch >= 0 && openChannel(static_cast<uint8_t>(ch), id, 12, 0xFF, false)) {
                            m_slots[ch].kind = Slot::Kind::Paired;
                            m_slots[ch].id = id;
                            m_slots[ch].connectedMs = clock.elapsed();
                            m_slots[ch].lastDataMs = 0;
                            m_slots[ch].cadence = {};
                            m_slots[ch].rr = {};
                        } else {
                            emit message(QJsonObject{
                                {QStringLiteral("type"), QStringLiteral("error")},
                                {QStringLiteral("id"), id.toJson()},
                                {QStringLiteral("text"), QStringLiteral("Failed to open ANT+ channel")},
                            });
                        }
                    }
                } else if (cmd.kind == Command::Kind::Disconnect) {
                    AntPlus::DeviceId id{cmd.deviceNumber, cmd.deviceType, cmd.transmissionType};
                    for (int i = 0; i < static_cast<int>(m_slots.size()); ++i) {
                        if (m_slots[i].kind == Slot::Kind::Paired && m_slots[i].id == id) {
                            closeAndUnassign(static_cast<uint8_t>(i));
                            emit message(QJsonObject{
                                {QStringLiteral("type"), QStringLiteral("disconnected")},
                                {QStringLiteral("id"), id.toJson()},
                                {QStringLiteral("reason"), QStringLiteral("Disconnected")},
                            });
                        }
                    }
                    ensureSearchChannels();
                } else if (cmd.kind == Command::Kind::DisconnectAll) {
                    for (int i = 0; i < static_cast<int>(m_slots.size()); ++i) {
                        if (m_slots[i].kind == Slot::Kind::Paired) {
                            const auto id = m_slots[i].id;
                            closeAndUnassign(static_cast<uint8_t>(i));
                            emit message(QJsonObject{
                                {QStringLiteral("type"), QStringLiteral("disconnected")},
                                {QStringLiteral("id"), id.toJson()},
                                {QStringLiteral("reason"), QStringLiteral("Disconnected")},
                            });
                        }
                    }
                    ensureSearchChannels();
                } else if (cmd.kind == Command::Kind::SetTargetPower) {
                    for (int i = 0; i < static_cast<int>(m_slots.size()); ++i) {
                        if (m_slots[i].kind == Slot::Kind::Paired &&
                            m_slots[i].id.deviceType == static_cast<uint8_t>(AntPlus::DeviceType::FitnessEquipment)) {
                            QByteArray ack(1, static_cast<char>(i));
                            ack.append(AntPlus::encodeFecTargetPowerPayload(cmd.watts));
                            writeFrame(static_cast<uint8_t>(AntPlus::MessageId::AcknowledgedData), ack);
                        }
                    }
                }
            }

            const qint64 nowMs = clock.elapsed();
            if (!m_backlog.isEmpty()) {
                const auto backlog = std::move(m_backlog);
                m_backlog.clear();
                for (const auto &f : backlog)
                    handleFrame(f, nowMs);
            }
            const auto frames = readFrames(50);
            for (const auto &f : frames)
                handleFrame(f, nowMs);

            for (int i = 0; i < static_cast<int>(m_slots.size()); ++i) {
                if (m_slots[i].kind != Slot::Kind::Paired) continue;
                const qint64 elapsed = m_slots[i].lastDataMs > 0
                    ? (nowMs - m_slots[i].lastDataMs)
                    : (nowMs - m_slots[i].connectedMs);
                const qint64 timeoutMs = m_slots[i].lastDataMs > 0 ? 8000 : 15000;
                if (elapsed >= timeoutMs) {
                    const auto id = m_slots[i].id;
                    closeAndUnassign(static_cast<uint8_t>(i));
                    emit message(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("disconnected")},
                        {QStringLiteral("id"), id.toJson()},
                        {QStringLiteral("reason"), QStringLiteral("Data timed out")},
                    });
                    ensureSearchChannels();
                }
            }

            if (nowMs - lastPresenceCheckMs >= 1000) {
                lastPresenceCheckMs = nowMs;
                const jboolean present = QJniObject::callStaticMethod<jboolean>(
                    "org/kinetiqo/trainer/AntUsbManager",
                    "isConnected",
                    "(Landroid/content/Context;)Z",
                    ctx.object<jobject>());
                if (!present) {
                    emit message(QJsonObject{
                        {QStringLiteral("type"), QStringLiteral("error")},
                        {QStringLiteral("text"), QStringLiteral("ANT+ USB dongle disconnected")},
                    });
                    return 1;
                }
            }
        }

        for (int i = 0; i < static_cast<int>(m_slots.size()); ++i) {
            if (m_slots[i].kind != Slot::Kind::Free)
                closeAndUnassign(static_cast<uint8_t>(i));
        }
        return 0;
    }
#endif

    QString m_target;
    QByteArray m_networkKey;
    QMutex m_mutex;
    QList<Command> m_commands;
    std::atomic_bool m_stopRequested{false};
    QByteArray m_rxBuffer;
    QList<AntPlus::Frame> m_backlog;
    std::vector<Slot> m_slots;
    QHash<QString, AntPlus::DeviceId> m_found;
};

AndroidAntUsb::AndroidAntUsb(QObject *parent)
    : QObject(parent)
{
#ifdef Q_OS_ANDROID
    ensureNativeRegistered();
    g_activePermissionListener = this;
#endif
}

AndroidAntUsb::~AndroidAntUsb()
{
    stop();
#ifdef Q_OS_ANDROID
    if (g_activePermissionListener == this)
        g_activePermissionListener = nullptr;
#endif
}

QJsonArray AndroidAntUsb::listAdapters()
{
#ifdef Q_OS_ANDROID
    const QJniObject ctx = androidContext();
    const QJniObject jsonStr = QJniObject::callStaticObjectMethod(
        "org/kinetiqo/trainer/AntUsbManager",
        "listAdaptersJson",
        "(Landroid/content/Context;)Ljava/lang/String;",
        ctx.object<jobject>());
    if (!jsonStr.isValid()) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toString().toUtf8());
    return doc.isArray() ? doc.array() : QJsonArray{};
#else
    return {};
#endif
}

bool AndroidAntUsb::hasPermission(const QString &target)
{
#ifdef Q_OS_ANDROID
    const QJniObject ctx = androidContext();
    const QJniObject jTarget = QJniObject::fromString(target);
    return QJniObject::callStaticMethod<jboolean>(
        "org/kinetiqo/trainer/AntUsbManager",
        "hasPermission",
        "(Landroid/content/Context;Ljava/lang/String;)Z",
        ctx.object<jobject>(),
        jTarget.object<jstring>()) == JNI_TRUE;
#else
    Q_UNUSED(target);
    return false;
#endif
}

void AndroidAntUsb::requestPermission(const QString &target)
{
#ifdef Q_OS_ANDROID
    ensureNativeRegistered();
    const QJniObject ctx = androidContext();
    const QJniObject jTarget = QJniObject::fromString(target);
    QJniObject::callStaticMethod<void>(
        "org/kinetiqo/trainer/AntUsbManager",
        "requestPermission",
        "(Landroid/content/Context;Ljava/lang/String;)V",
        ctx.object<jobject>(),
        jTarget.object<jstring>());
#else
    Q_UNUSED(target);
#endif
}

bool AndroidAntUsb::isRunning() const
{
    return m_thread != nullptr && m_thread->isRunning();
}

void AndroidAntUsb::start(const QString &adapterTarget, const QByteArray &networkKey)
{
    stop();
    m_thread = new QThread(this);
    m_worker = new Worker(adapterTarget, networkKey);
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::started, m_worker, &Worker::run);
    connect(m_worker, &Worker::message, this, &AndroidAntUsb::messageReceived);
    connect(m_worker, &Worker::done, this, [this](int code) {
        if (m_thread) m_thread->quit();
        emit finished(code);
    });
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_thread, &QThread::finished, m_thread, &QObject::deleteLater);
    m_thread->start();
}

void AndroidAntUsb::stop()
{
    if (!m_thread) return;
    if (m_worker) m_worker->requestStop();
    m_thread->quit();
    m_thread->wait(2000);
    m_worker = nullptr;
    m_thread = nullptr;
}

void AndroidAntUsb::connectDevice(uint16_t deviceNumber, uint8_t deviceType, uint8_t transmissionType)
{
    if (m_worker) {
        m_worker->enqueueCommand({Worker::Command::Kind::Connect, deviceNumber, deviceType, transmissionType, 0});
    }
}

void AndroidAntUsb::disconnectDevice(uint16_t deviceNumber, uint8_t deviceType, uint8_t transmissionType)
{
    if (m_worker) {
        m_worker->enqueueCommand({Worker::Command::Kind::Disconnect, deviceNumber, deviceType, transmissionType, 0});
    }
}

void AndroidAntUsb::disconnectAll()
{
    if (m_worker) {
        m_worker->enqueueCommand({Worker::Command::Kind::DisconnectAll, 0, 0, 0, 0});
    }
}

void AndroidAntUsb::setTargetPower(int watts)
{
    if (m_worker) {
        m_worker->enqueueCommand({Worker::Command::Kind::SetTargetPower, 0, 0, 0, watts});
    }
}

#include "androidantusb.moc"
