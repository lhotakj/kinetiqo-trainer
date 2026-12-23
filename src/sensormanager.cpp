#include "sensormanager.h"
#include "antplusprotocol.h"
#include "ftmscontrol.h"

#include <QBluetoothLocalDevice>
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaType>
#include <QProcessEnvironment>
#ifdef Q_OS_ANDROID
#include "androidantusb.h"
#include <QJniObject>
#include <QPermissions>
#endif
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QtEndian>
#include <algorithm>
#include <memory>

namespace {
const QBluetoothUuid ftmsService(QStringLiteral("00001826-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid indoorBikeData(QStringLiteral("00002ad2-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid ftmsControlPointUuid(QStringLiteral("00002ad9-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cyclingPowerService(QStringLiteral("00001818-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cyclingPowerMeasurement(QStringLiteral("00002a63-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cscService(QStringLiteral("00001816-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cscMeasurement(QStringLiteral("00002a5b-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid heartRateService(QStringLiteral("0000180d-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid heartRateMeasurement(QStringLiteral("00002a37-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cccdUuid(QStringLiteral("00002902-0000-1000-8000-00805f9b34fb"));

constexpr int kBleDiscoveryWindowMs = 8000;
constexpr int kBleDiscoveryRestartDelayMs = 1200;
constexpr int kBleScanStopSettleMs = 350;
constexpr int kBlePostScanStopDelayMs = 150;
constexpr int kBlePostConnectSettleMs = 150;
constexpr int kBleServiceDiscoverDelayMs = 100;
constexpr int kBleHandshakeTimeoutMs = 25000;
constexpr int kCachedAutoConnectDelayMs = 1500;
constexpr int kMaxReconnectAttempts = 6;
constexpr int kReconnectDelaysMs[kMaxReconnectAttempts] = {2000, 4000, 8000, 15000, 30000, 30000};
constexpr int kBleBlindFallbackIntervalMs = 10000;
constexpr int kBleFreshAdvSettleMs = 150;

const QStringList kRoleKeys = {
    QStringLiteral("heartRate"),
    QStringLiteral("cadence"),
    QStringLiteral("power"),
    QStringLiteral("trainer")
};

quint16 readU16(const QByteArray &data, qsizetype offset)
{
    return qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(data.constData() + offset));
}

int signalBarsFromRssi(qint16 rssi)
{
    if (rssi == 0) return 4;
    if (rssi >= -60) return 4;
    if (rssi >= -72) return 3;
    if (rssi >= -84) return 2;
    return 1;
}

QString antPlusKeyForId(const QJsonObject &id)
{
    return QString("%1:%2:%3")
        .arg(id.value("deviceNumber").toInt())
        .arg(id.value("deviceType").toInt())
        .arg(id.value("transmissionType").toInt());
}

bool parseAntPlusKey(const QString &key, int *deviceNumber, int *deviceType, int *transmissionType)
{
    const QStringList parts = key.split(QLatin1Char(':'));
    if (parts.size() != 3) return false;
    bool ok1 = false, ok2 = false, ok3 = false;
    const int num = parts.at(0).toInt(&ok1);
    const int type = parts.at(1).toInt(&ok2);
    const int tx = parts.at(2).toInt(&ok3);
    if (!ok1 || !ok2 || !ok3 || num <= 0 || type <= 0) return false;
    if (deviceNumber) *deviceNumber = num;
    if (deviceType) *deviceType = type;
    if (transmissionType) *transmissionType = tx;
    return true;
}

QString antPlusBridgePath()
{
    QString program = QCoreApplication::applicationDirPath() + "/antplus-bridge";
#ifdef Q_OS_WIN
    program += ".bin";
#endif
    return program;
}

QString reconnectMapKey(const QString &protocol, const QString &id)
{
    return protocol + QLatin1Char(':') + id;
}

bool isRelevantBleDevice(const QBluetoothDeviceInfo &info)
{
    const QString deviceName = info.name().toLower();
    static const QStringList relevantNames = {
        QStringLiteral("garmin"), QStringLiteral("fenix"), QStringLiteral("forerunner"),
        QStringLiteral("epix"), QStringLiteral("hr"), QStringLiteral("hrm"),
        QStringLiteral("heart"), QStringLiteral("polar"), QStringLiteral("wahoo"),
        QStringLiteral("tickr"), QStringLiteral("tacx"), QStringLiteral("thinkrider"),
        QStringLiteral("kickr"), QStringLiteral("elite"), QStringLiteral("saris"),
        QStringLiteral("cadence"), QStringLiteral("power"), QStringLiteral("trainer"),
        QStringLiteral("cycling"), QStringLiteral("stages"), QStringLiteral("assioma"),
        QStringLiteral("favero"), QStringLiteral("magene"), QStringLiteral("coospo"),
        QStringLiteral("4iiii"), QStringLiteral("quarq")
    };
    const bool nameLooksRelevant = std::any_of(
        relevantNames.cbegin(), relevantNames.cend(),
        [&deviceName](const QString &token) { return deviceName.contains(token); });
    const auto uuids = info.serviceUuids();
    const bool advertisesRelevantService =
        uuids.contains(ftmsService) ||
        uuids.contains(cyclingPowerService) ||
        uuids.contains(cscService) ||
        uuids.contains(heartRateService);
    return nameLooksRelevant || advertisesRelevantService;
}

bool matchesBleRole(const QBluetoothDeviceInfo &device, const QString &roleKey,
                    bool peerHr, bool peerPower, bool peerCadence, bool peerTrainer)
{
    if (roleKey.isEmpty()) return true;

    const auto uuids = device.serviceUuids();
    const bool hasHrService = uuids.contains(heartRateService) || peerHr;
    const bool hasPowerService = uuids.contains(cyclingPowerService) || peerPower;
    const bool hasCscService = uuids.contains(cscService) || peerCadence;
    const bool hasFtmsService = uuids.contains(ftmsService) || peerTrainer;

    if (hasHrService || hasPowerService || hasCscService || hasFtmsService) {
        if (roleKey == QStringLiteral("heartRate")) return hasHrService;
        if (roleKey == QStringLiteral("cadence")) return hasCscService || hasPowerService || hasFtmsService;
        if (roleKey == QStringLiteral("power")) return hasPowerService || hasFtmsService;
        if (roleKey == QStringLiteral("trainer")) return hasFtmsService;
    }

    const QString name = device.name();
    static const QRegularExpression hrRe(QStringLiteral("\\bhr\\b|\\bhrm\\b|heart|belt|strap|tickr|polar|oh1|verity|coospo"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression powerRe(QStringLiteral("power|watt|crank|assioma|rally|vector|stages|4iii|quarq|favero|srm"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression cadenceRe(QStringLiteral("cadence|\\bcsc\\b|speed|\\brpm\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression trainerRe(QStringLiteral("trainer|kickr|tacx|elite|saris|thinkrider|zwift|neo|flux|direto|suito|smart\\s*bike"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression watchRe(QStringLiteral("garmin|fenix|forerunner|epix"), QRegularExpression::CaseInsensitiveOption);

    const bool isHr = hrRe.match(name).hasMatch();
    const bool isPower = powerRe.match(name).hasMatch();
    const bool isCadence = cadenceRe.match(name).hasMatch();
    const bool isTrainer = trainerRe.match(name).hasMatch();
    const bool isWatch = watchRe.match(name).hasMatch();

    if (roleKey == QStringLiteral("heartRate")) return isHr || (isWatch && !isPower && !isTrainer);
    if (roleKey == QStringLiteral("cadence")) return isCadence || isPower || isTrainer;
    if (roleKey == QStringLiteral("power")) return isPower || isTrainer;
    if (roleKey == QStringLiteral("trainer")) return isTrainer;
    return true;
}

bool matchesAntPlusRole(const QJsonObject &device, const QString &roleKey)
{
    if (roleKey.isEmpty()) return true;
    const int deviceType = device.value("id").toObject().value("deviceType").toInt();
    const QString profile = device.value("profile").toString();

    if (roleKey == QStringLiteral("heartRate")) {
        return deviceType == 120 || profile.contains("heart", Qt::CaseInsensitive);
    }
    if (roleKey == QStringLiteral("power")) {
        return deviceType == 11 || deviceType == 17 ||
               profile.contains("power", Qt::CaseInsensitive) ||
               profile.contains("fitness", Qt::CaseInsensitive);
    }
    if (roleKey == QStringLiteral("cadence")) {
        return deviceType == 121 || deviceType == 122 || deviceType == 11 || deviceType == 17 ||
               profile.contains("cadence", Qt::CaseInsensitive) ||
               profile.contains("power", Qt::CaseInsensitive) ||
               profile.contains("fitness", Qt::CaseInsensitive);
    }
    if (roleKey == QStringLiteral("trainer")) {
        return deviceType == 17 ||
               profile.contains("fitness", Qt::CaseInsensitive) ||
               profile.contains("trainer", Qt::CaseInsensitive);
    }
    return true;
}

QString bleIdentifier(const QBluetoothDeviceInfo &device)
{
    const QString label = device.name().isEmpty() ? QStringLiteral("Unknown device") : device.name();
    return QString("%1 (%2)").arg(label, device.address().toString());
}
} // namespace

SensorManager::SensorManager(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<WorkoutTelemetry>();
    m_bluetoothEnabled = QSettings().value("protocols/bluetoothEnabled", true).toBool();
    m_antPlusEnabled = QSettings().value("protocols/antPlusEnabled", true).toBool();

    m_discovery = new QBluetoothDeviceDiscoveryAgent(this);
#ifdef Q_OS_ANDROID
    m_androidAnt = new AndroidAntUsb(this);
    connect(m_androidAnt, &AndroidAntUsb::messageReceived, this, &SensorManager::handleAntPlusMessage);
    connect(m_androidAnt, &AndroidAntUsb::finished, this, [this](int exitCode) {
        m_antPlusSessions.clear();
        m_activeAntPlusAdapterTarget.clear();
        clearAntPlusTelemetry();
        emit sensorStateChanged();
        if (exitCode != 0) refreshProtocolSupport();
    });
    connect(m_androidAnt, &AndroidAntUsb::usbPermissionResult, this, [this](bool granted, const QString &) {
        m_antUsbPermissionPending = false;
        if (granted) {
            refreshProtocolSupport();
            startAntPlusDiscovery(false);
        } else {
            m_antPlusSupported = false;
            m_antPlusUnsupportedReason = QStringLiteral("ANT+ USB permission denied");
            setStatus("ANT+ USB permission denied");
            emit sensorStateChanged();
        }
    });
#endif
    m_discovery->setLowEnergyDiscoveryTimeout(kBleDiscoveryWindowMs);

    m_discoveryRestartTimer = new QTimer(this);
    m_discoveryRestartTimer->setSingleShot(true);
    connect(m_discoveryRestartTimer, &QTimer::timeout, this, [this] {
        resumeDiscoveryIfWanted();
    });

    m_cachedAutoConnectTimer = new QTimer(this);
    m_cachedAutoConnectTimer->setSingleShot(true);
    connect(m_cachedAutoConnectTimer, &QTimer::timeout, this, [this] {
        tryAutoConnectRemembered(true);
    });

    // Periodic GATT keepalive (25s) prevents Windows WinRT from idling out BLE links.
    m_bleKeepaliveTimer = new QTimer(this);
    m_bleKeepaliveTimer->setInterval(25000);
    connect(m_bleKeepaliveTimer, &QTimer::timeout, this, [this] {
        for (const auto &peer : std::as_const(m_peers)) {
            if (!peer || !peer->hadConnected || !peer->controller ||
                peer->controller->state() != QLowEnergyController::DiscoveredState) {
                continue;
            }
            for (QLowEnergyService *svc : std::as_const(peer->services)) {
                if (!svc || svc->state() != QLowEnergyService::RemoteServiceDiscovered) continue;
                if (svc->serviceUuid() == QBluetoothUuid(QBluetoothUuid::ServiceClassUuid::BatteryService)) {
                    const QLowEnergyCharacteristic batt = svc->characteristic(
                        QBluetoothUuid(QBluetoothUuid::CharacteristicType::BatteryLevel));
                    if (batt.isValid() && (batt.properties() & QLowEnergyCharacteristic::Read)) {
                        svc->readCharacteristic(batt);
                    }
                }
            }
        }
    });
    m_bleKeepaliveTimer->start();

    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this,
            [this](const QBluetoothDeviceInfo &info) {
        upsertBleDevice(info, false);
    });
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::deviceUpdated, this,
            [this](const QBluetoothDeviceInfo &info, QBluetoothDeviceInfo::Fields) {
        upsertBleDevice(info, true);
    });
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::finished, this, [this] {
        m_idleSetupScanPending = false;
        qInfo() << "[BLE-SCAN] Discovery window finished; devices=" << m_bleDevices.size()
                << "wanted=" << m_discoveryWanted
                << "continue=" << shouldContinueBleDiscovery();
        setStatus(QString("Discovery finished — %1 BLE device(s) found").arg(m_bleDevices.size()));
        if (shouldContinueBleDiscovery() && !hasPendingConnection()) {
            m_discoveryRestartTimer->start(kBleDiscoveryRestartDelayMs);
        }
    });
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::canceled, this, [this] {
        qDebug() << "[BLE-SCAN] Discovery canceled; pendingConn=" << hasPendingConnection();
        if (!hasPendingConnection()) {
            setStatus("Discovery stopped");
        }
    });
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this,
            [this](QBluetoothDeviceDiscoveryAgent::Error error) {
        qWarning() << "[BLE-SCAN] Discovery error=" << error << m_discovery->errorString();
        if (error == QBluetoothDeviceDiscoveryAgent::PoweredOffError ||
            error == QBluetoothDeviceDiscoveryAgent::InvalidBluetoothAdapterError ||
            error == QBluetoothDeviceDiscoveryAgent::UnsupportedDiscoveryMethod) {
            m_bluetoothSupported = false;
            m_discoveryWanted = false;
            emit sensorStateChanged();
        }
        setStatus("Bluetooth discovery error: " + m_discovery->errorString());
    });
    refreshProtocolSupport();
}

SensorManager::~SensorManager()
{
    disconnectAll();
}

void SensorManager::upsertBleDevice(const QBluetoothDeviceInfo &info, bool isUpdate)
{
    if (!m_bluetoothEnabled) return;
    if (!(info.coreConfigurations() & QBluetoothDeviceInfo::LowEnergyCoreConfiguration)) return;

    const QString addr = info.address().toString();
    const bool alreadyTracked = std::any_of(m_peers.cbegin(), m_peers.cend(), [&addr](const Peer *p) {
        return p && p->info.address().toString() == addr;
    }) || m_reconnects.contains(reconnectMapKey(QStringLiteral("BLE"), addr));

    if (!alreadyTracked && !isRelevantBleDevice(info)) return;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const bool liveAdv = (info.rssi() != 0);

    auto it = std::find_if(m_bleDevices.begin(), m_bleDevices.end(), [&info](const BleDeviceEntry &item) {
        return item.info.address() == info.address();
    });

    bool notifyDevices = false;
    QBluetoothDeviceInfo latestInfo = info;
    if (it == m_bleDevices.end()) {
        // Avoid calling QBluetoothLocalDevice::allDevices()/pairingStatus() synchronously inside
        // WinRT scan callbacks, which can deadlock the UI thread while discovery is active.
        const QBluetoothLocalDevice::Pairing pairing = liveAdv
            ? QBluetoothLocalDevice::Unpaired
            : QBluetoothLocalDevice::Paired;
        BleDeviceEntry entry{info, nowMs, liveAdv, pairing};
        m_bleDevices.append(entry);
        notifyDevices = true;
        qInfo() << "[BLE-DISCOVERED]" << info.name() << addr
                << "rssi=" << info.rssi() << "live=" << liveAdv
                << "pairing=" << pairing << "uuids=" << info.serviceUuids();
    } else {
        QBluetoothDeviceInfo mergedInfo = info;
        if (mergedInfo.serviceUuids().isEmpty() && !it->info.serviceUuids().isEmpty()) {
            mergedInfo.setServiceUuids(it->info.serviceUuids());
        } else if (!mergedInfo.serviceUuids().isEmpty() && !it->info.serviceUuids().isEmpty()) {
            auto uuids = it->info.serviceUuids();
            for (const auto &u : mergedInfo.serviceUuids()) {
                if (!uuids.contains(u)) uuids.append(u);
            }
            mergedInfo.setServiceUuids(uuids);
        }
        const int prevBars = signalBarsFromRssi(it->info.rssi());
        const int nextBars = signalBarsFromRssi(mergedInfo.rssi());
        const bool becameLive = !it->liveAdvertisement && liveAdv;
        const bool uuidsChanged = it->info.serviceUuids() != mergedInfo.serviceUuids();
        const bool nameChanged = it->info.name() != mergedInfo.name();
        const bool barsChanged = (prevBars != nextBars);
        it->info = mergedInfo;
        it->lastSeenMs = nowMs;
        it->liveAdvertisement = it->liveAdvertisement || liveAdv;
        latestInfo = mergedInfo;
        if (becameLive || uuidsChanged || nameChanged) {
            notifyDevices = true;
            qInfo() << "[BLE-UPDATED]" << mergedInfo.name() << addr
                    << "rssi=" << mergedInfo.rssi() << "live=" << it->liveAdvertisement
                    << "uuids=" << mergedInfo.serviceUuids();
        } else {
            if (barsChanged) notifyDevices = true;
            if (isUpdate) {
                qDebug() << "[BLE-UPDATED]" << mergedInfo.name() << addr << "rssi=" << mergedInfo.rssi();
            }
        }
    }

    if (notifyDevices) {
        emit devicesChanged(discoveredDeviceNames());
    }

    const QString reconnectKey = reconnectMapKey(QStringLiteral("BLE"), addr);
    if (liveAdv && m_reconnects.contains(reconnectKey)) {
        ReconnectState &rc = m_reconnects[reconnectKey];
        rc.bleInfo = latestInfo;
        if (!rc.sawFreshAdvertisement) {
            rc.sawFreshAdvertisement = true;
            const qint64 remainingMs = rc.nextAttemptEarliestMs - nowMs;
            const int triggerMs = remainingMs > kBleFreshAdvSettleMs
                ? static_cast<int>(remainingMs)
                : kBleFreshAdvSettleMs;
            qInfo() << "[BLE-RETRY] Live advertisement seen for" << rc.displayName << addr
                    << "rssi=" << latestInfo.rssi() << "-> scheduling connect in" << triggerMs << "ms";
            if (rc.timer && (!rc.timer->isActive() || rc.timer->remainingTime() > triggerMs)) {
                rc.timer->start(triggerMs);
            }
        }
    }

    tryAutoConnectRemembered(false);
}

QStringList SensorManager::discoveredDeviceNames() const
{
    QStringList names;
    for (const auto &entry : m_bleDevices) {
        names.append(bleIdentifier(entry.info));
    }
    return names;
}

QList<DiscoveredSensor> SensorManager::discoveredSensors(const QString &roleKey) const
{
    QList<DiscoveredSensor> sensors;
    for (int i = 0; i < m_bleDevices.size(); ++i) {
        const auto &entry = m_bleDevices.at(i);
        const auto &device = entry.info;
        const QString addr = device.address().toString();
        const Peer *matchedPeer = nullptr;
        for (const auto *peer : m_peers) {
            if (peer && peer->info.address() == device.address()) {
                matchedPeer = peer;
                break;
            }
        }
        const bool peerHr = matchedPeer && matchedPeer->heartRateSensor;
        const bool peerPower = matchedPeer && matchedPeer->powerSensor;
        const bool peerCadence = matchedPeer && matchedPeer->cadenceSensor;
        const bool peerTrainer = matchedPeer && matchedPeer->trainer;
        if (!matchesBleRole(device, roleKey, peerHr, peerPower, peerCadence, peerTrainer)) {
            continue;
        }
        const QString label = device.name().isEmpty() ? QStringLiteral("Unknown device") : device.name();
        DiscoveredSensor sensor;
        sensor.displayName = label;
        sensor.identifier = bleIdentifier(device);
        sensor.protocol = QStringLiteral("BLE");
        sensor.id = addr;
        sensor.index = i;
        sensor.signalBars = signalBarsFromRssi(device.rssi());
        sensor.liveAdvertisement = entry.liveAdvertisement;
        sensor.pairedInOs = (entry.pairingStatus != QBluetoothLocalDevice::Unpaired);
        if (matchedPeer) {
            sensor.connected = (matchedPeer->phase == Peer::Phase::Connected);
            sensor.connecting = !sensor.connected && (matchedPeer->phase != Peer::Phase::Closing);
        } else if (m_reconnects.contains(reconnectMapKey(QStringLiteral("BLE"), addr))) {
            sensor.connecting = true;
        }
        sensors.append(sensor);
    }
    for (int i = 0; i < m_antPlusDevices.size(); ++i) {
        const auto &device = m_antPlusDevices.at(i);
        if (!matchesAntPlusRole(device, roleKey)) {
            continue;
        }
        const QString name = device.value("name").toString();
        const QString profile = device.value("profile").toString();
        const QString key = antPlusKeyForId(device.value("id").toObject());
        DiscoveredSensor sensor;
        sensor.displayName = name;
        sensor.identifier = QString("%1  ·  %2  ·  ANT+").arg(name, profile);
        sensor.protocol = QStringLiteral("ANT+");
        sensor.id = key;
        sensor.index = i;
        sensor.signalBars = 4;
        if (const auto sessionIt = m_antPlusSessions.constFind(key); sessionIt != m_antPlusSessions.cend()) {
            sensor.connected = sessionIt->connected;
            sensor.connecting = !sessionIt->connected;
        } else if (m_reconnects.contains(reconnectMapKey(QStringLiteral("ANT+"), key))) {
            sensor.connecting = true;
        }
        sensors.append(sensor);
    }
    return sensors;
}

void SensorManager::disconnectSensor(const QString &protocol, int index)
{
    if (protocol == QStringLiteral("ANT+")) {
        if (index >= 0 && index < m_antPlusDevices.size()) {
            disconnectSensorById(protocol, antPlusKeyForId(m_antPlusDevices.at(index).value("id").toObject()));
        } else {
            disconnectSensorById(protocol, QString());
        }
        return;
    }
    if (index < 0 || index >= m_bleDevices.size()) return;
    disconnectSensorById(protocol, m_bleDevices.at(index).info.address().toString());
}

void SensorManager::disconnectSensorById(const QString &protocol, const QString &id)
{
    if (id.isEmpty() && protocol != QStringLiteral("ANT+")) return;

    if (!id.isEmpty()) {
        m_userDisconnectedIds.insert(reconnectMapKey(protocol, id));
        cancelReconnect(protocol, id);
    }

    if (protocol == QStringLiteral("ANT+")) {
        qInfo() << "[ANT+-DISCONNECT] User requested disconnect for" << (id.isEmpty() ? QStringLiteral("ALL") : id);
        if (id.isEmpty()) {
            for (auto it = m_reconnects.begin(); it != m_reconnects.end();) {
                if (it->protocol == QStringLiteral("ANT+")) {
                    if (it->timer) {
                        it->timer->stop();
                        it->timer->deleteLater();
                    }
                    it = m_reconnects.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = m_antPlusSessions.cbegin(); it != m_antPlusSessions.cend(); ++it) {
                m_userDisconnectedIds.insert(reconnectMapKey(QStringLiteral("ANT+"), it.key()));
            }
            m_antPlusSessions.clear();
#ifdef Q_OS_ANDROID
            if (m_androidAnt && m_androidAnt->isRunning()) m_androidAnt->disconnectAll();
#else
            if (m_antPlusProcess && m_antPlusProcess->state() != QProcess::NotRunning) {
                m_antPlusProcess->write("{\"command\":\"disconnect\"}\n");
            }
#endif
        } else {
            m_antPlusSessions.remove(id);
#ifdef Q_OS_ANDROID
            if (m_androidAnt && m_androidAnt->isRunning()) {
                int num = 0, type = 0, tx = 0;
                if (parseAntPlusKey(id, &num, &type, &tx)) {
                    m_androidAnt->disconnectDevice(static_cast<uint16_t>(num),
                                                   static_cast<uint8_t>(type),
                                                   static_cast<uint8_t>(tx));
                } else {
                    m_androidAnt->disconnectAll();
                }
            }
#else
            if (m_antPlusProcess && m_antPlusProcess->state() != QProcess::NotRunning) {
                int num = 0, type = 0, tx = 0;
                if (parseAntPlusKey(id, &num, &type, &tx)) {
                    const QJsonObject cmd{
                        {"command", "disconnect"},
                        {"deviceNumber", num},
                        {"deviceType", type},
                        {"transmissionType", tx}
                    };
                    m_antPlusProcess->write(QJsonDocument(cmd).toJson(QJsonDocument::Compact) + "\n");
                } else {
                    m_antPlusProcess->write("{\"command\":\"disconnect\"}\n");
                }
            }
#endif
        }
        reconcileAntPlusTelemetry();
        setStatus("ANT+ sensor disconnected");
        emit sensorStateChanged();
        return;
    }

    for (auto *peer : m_peers) {
        if (peer && peer->info.address().toString() == id) {
            qInfo() << "[BLE-DISCONNECT] User requested disconnect for" << peer->info.name() << id;
            peer->userInitiatedDisconnect = true;
            cleanupPeer(peer, peer->info.name() + " disconnected", false);
            return;
        }
    }
    if (!shouldContinueBleDiscovery()) {
        m_discoveryRestartTimer->stop();
        if (isDiscovering() && !hasPendingConnection()) {
            m_discovery->stop();
        }
    }
    emit sensorStateChanged();
}

bool SensorManager::peerMatchesRole(const Peer *peer, const QString &roleKey) const
{
    if (!peer) return false;
    if (roleKey == QStringLiteral("heartRate")) return peer->heartRateSensor;
    if (roleKey == QStringLiteral("cadence")) return peer->cadenceSensor;
    if (roleKey == QStringLiteral("power")) return peer->powerSensor;
    if (roleKey == QStringLiteral("trainer")) return peer->trainer;
    return false;
}

QStringList SensorManager::connectedDeviceDetails() const
{
    auto phaseText = [](Peer::Phase phase) {
        switch (phase) {
        case Peer::Phase::WaitingForScanStop: return QStringLiteral("waiting for scan stop");
        case Peer::Phase::Connecting: return QStringLiteral("connecting");
        case Peer::Phase::DiscoveringServices: return QStringLiteral("discovering services");
        case Peer::Phase::Subscribing: return QStringLiteral("subscribing");
        case Peer::Phase::Connected: return QStringLiteral("connected");
        case Peer::Phase::Closing: return QStringLiteral("closing");
        }
        return QStringLiteral("unknown");
    };
    QStringList lines;
    for (const auto *peer : m_peers) {
        if (!peer) continue;
        QStringList roles;
        if (peer->trainer) roles << QStringLiteral("trainer");
        if (peer->powerSensor) roles << QStringLiteral("power");
        if (peer->cadenceSensor) roles << QStringLiteral("cadence");
        if (peer->heartRateSensor) roles << QStringLiteral("heart rate");
        QString line = QStringLiteral("[BLE] %1 · %2 · roles: %3")
            .arg(bleIdentifier(peer->info), phaseText(peer->phase),
                 roles.isEmpty() ? QStringLiteral("-") : roles.join(QStringLiteral(", ")));
        if (!peer->preferredRole.isEmpty())
            line += QStringLiteral(" · assigned: %1").arg(peer->preferredRole);
        if (peer->info.rssi() != 0)
            line += QStringLiteral(" · RSSI %1 dBm").arg(peer->info.rssi());
        if (peer->trainer)
            line += QStringLiteral(" · FTMS control: %1").arg(peer->ftmsControlGranted ? QStringLiteral("granted") : QStringLiteral("not granted"));
        lines << line;
    }
    for (const auto &session : m_antPlusSessions) {
        QStringList values;
        if (session.powerAvailable) values << QStringLiteral("%1 W").arg(qRound(session.powerWatts));
        if (session.cadenceAvailable) values << QStringLiteral("%1 rpm").arg(session.cadenceRpm);
        if (session.heartRateAvailable) values << QStringLiteral("%1 bpm").arg(session.heartRateBpm);
        QString line = QStringLiteral("[ANT+] %1 (%2) · %3")
            .arg(antPlusDisplayNameForKey(session.key), session.key,
                 session.connected ? QStringLiteral("connected") : QStringLiteral("connecting"));
        if (!session.preferredRole.isEmpty())
            line += QStringLiteral(" · assigned: %1").arg(session.preferredRole);
        if (!values.isEmpty())
            line += QStringLiteral(" · ") + values.join(QStringLiteral(", "));
        lines << line;
    }
    return lines;
}

bool SensorManager::hasConnectedRole(const QString &roleKey) const
{
    for (const auto *peer : m_peers) {
        if (!peer || peer->phase != Peer::Phase::Connected) continue;
        if (peerMatchesRole(peer, roleKey)) return true;
    }
    for (const auto &session : m_antPlusSessions) {
        if (!session.connected) continue;
        if (session.preferredRole == roleKey || antPlusKeyMatchesRole(session.key, roleKey)) {
            return true;
        }
    }
    return false;
}

bool SensorManager::isConnectingRole(const QString &roleKey) const
{
    for (const auto *peer : m_peers) {
        if (!peer || peer->phase == Peer::Phase::Connected || peer->phase == Peer::Phase::Closing) continue;
        if (peer->preferredRole == roleKey ||
            matchesBleRole(peer->info, roleKey, peer->heartRateSensor, peer->powerSensor, peer->cadenceSensor, peer->trainer)) {
            return true;
        }
    }
    for (const auto &rc : m_reconnects) {
        if (rc.preferredRole == roleKey) return true;
    }
    for (const auto &session : m_antPlusSessions) {
        if (session.connected) continue;
        if (session.preferredRole == roleKey || antPlusKeyMatchesRole(session.key, roleKey)) {
            return true;
        }
    }
    return false;
}

QString SensorManager::roleStateHint(const QString &roleKey) const
{
    for (const auto *peer : m_peers) {
        if (!peer || peer->phase == Peer::Phase::Connected || peer->phase == Peer::Phase::Closing) continue;
        if (peer->preferredRole == roleKey ||
            matchesBleRole(peer->info, roleKey, peer->heartRateSensor, peer->powerSensor, peer->cadenceSensor, peer->trainer)) {
            return QString("Connecting to %1…").arg(peer->info.name());
        }
    }
    for (const auto &rc : m_reconnects) {
        if (rc.preferredRole == roleKey) {
            return QString("Reconnecting to %1…").arg(rc.displayName);
        }
    }
    for (const auto &session : m_antPlusSessions) {
        if (!session.connected && session.preferredRole == roleKey) {
            return QString("Connecting to %1…").arg(antPlusDisplayNameForKey(session.key));
        }
    }
    return m_roleHints.value(roleKey);
}

void SensorManager::clearRememberedRole(const QString &roleKey)
{
    if (roleKey.isEmpty()) return;
    QSettings().remove("devices/" + roleKey);
    m_roleHints.remove(roleKey);
    for (auto it = m_reconnects.begin(); it != m_reconnects.end();) {
        if (it->preferredRole == roleKey) {
            if (it->timer) {
                it->timer->stop();
                it->timer->deleteLater();
            }
            it = m_reconnects.erase(it);
        } else {
            ++it;
        }
    }
    if (!shouldContinueBleDiscovery()) {
        m_discoveryRestartTimer->stop();
        if (isDiscovering() && !hasPendingConnection()) {
            m_discovery->stop();
        }
    }
    emit sensorStateChanged();
}

void SensorManager::resetAutoConnectHistory(bool preserveUserDisconnects)
{
    m_autoConnectTriedIds.clear();
    if (!preserveUserDisconnects) {
        m_userDisconnectedIds.clear();
    }
    m_roleHints.clear();
}

void SensorManager::startBackgroundAutoConnect()
{
    if (m_antPlusEnabled && !isAntPlusRunning()) {
        if (m_antPlusSupported) {
            startAntPlusDiscovery(false);
        } else {
            m_backgroundAntAutoConnectPending = true;
        }
    }
    if (m_bluetoothSupported && m_bluetoothEnabled && hasMissingRememberedBleRole()) {
        startDiscovery(false);
    }
}

bool SensorManager::hasPendingConnection() const
{
    for (const auto *peer : m_peers) {
        if (!peer) continue;
        if (peer->phase != Peer::Phase::Connected && peer->phase != Peer::Phase::Closing) {
            return true;
        }
    }
    return false;
}

bool SensorManager::isDiscovering() const
{
    return m_discovery && m_discovery->isActive();
}

ProtocolState SensorManager::bluetoothState() const
{
    if (!m_bluetoothSupported) return ProtocolState::Unsupported;
    return m_bluetoothEnabled ? ProtocolState::Active : ProtocolState::Disabled;
}

ProtocolState SensorManager::antPlusState() const
{
    if (!m_antPlusSupported) return ProtocolState::Unsupported;
    return m_antPlusEnabled ? ProtocolState::Active : ProtocolState::Disabled;
}

bool SensorManager::isBluetoothSupported() const { return m_bluetoothSupported; }
bool SensorManager::isAntPlusSupported() const { return m_antPlusSupported; }
bool SensorManager::isBluetoothEnabled() const { return m_bluetoothEnabled; }
bool SensorManager::isAntPlusEnabled() const { return m_antPlusEnabled; }

void SensorManager::setBluetoothEnabled(bool enabled)
{
    qInfo() << "[SYS] Setting Bluetooth enabled=" << enabled;
    m_bluetoothEnabled = enabled;
    QSettings().setValue("protocols/bluetoothEnabled", enabled);
    if (!enabled) {
        m_discoveryWanted = false;
        m_pickerOpen = false;
        m_idleSetupScanPending = false;
        m_discoveryRestartTimer->stop();
        m_cachedAutoConnectTimer->stop();
        disconnectAllBluetooth();
        m_bleDevices.clear();
        emit devicesChanged({});
        setStatus("Bluetooth disabled");
    } else if (m_bluetoothSupported) {
        resetAutoConnectHistory();
        startDiscovery(true);
    }
    emit sensorStateChanged();
}

void SensorManager::setAntPlusEnabled(bool enabled)
{
    qInfo() << "[SYS] Setting ANT+ enabled=" << enabled;
    m_antPlusEnabled = enabled;
    QSettings().setValue("protocols/antPlusEnabled", enabled);
    if (!enabled) {
        stopAntPlus();
        m_antPlusDevices.clear();
        emit antPlusDevicesChanged({});
        setStatus("ANT+ disabled");
    } else if (m_antPlusSupported) {
        resetAutoConnectHistory();
        startAntPlusDiscovery();
    }
    emit sensorStateChanged();
}

void SensorManager::refreshProtocolSupport()
{
    bool btOk = false;
#ifdef Q_OS_ANDROID
    QBluetoothPermission bluetoothPermission;
    bluetoothPermission.setCommunicationModes(QBluetoothPermission::Access);
    const Qt::PermissionStatus btPerm =
        QCoreApplication::instance()->checkPermission(bluetoothPermission);
    if (btPerm != Qt::PermissionStatus::Granted) {
        // On Android 12+ (API 31+), QBluetoothLocalDevice cannot reliably query
        // adapter state before BLUETOOTH_CONNECT is granted. Check the hardware
        // feature instead so startDiscovery() can still prompt for permission.
        btOk = true;
        const QJniObject context = QNativeInterface::QAndroidApplication::context();
        if (context.isValid()) {
            const QJniObject pm = context.callObjectMethod(
                "getPackageManager", "()Landroid/content/pm/PackageManager;");
            if (pm.isValid()) {
                btOk = pm.callMethod<jboolean>(
                    "hasSystemFeature", "(Ljava/lang/String;)Z",
                    QJniObject::fromString(QStringLiteral("android.hardware.bluetooth_le")).object<jstring>());
            }
        }
        qInfo() << "[BT-CHECK] Android permission status=" << static_cast<int>(btPerm)
                << "hasBleFeature=" << btOk;
    } else
#endif
    {
        const auto adapters = QBluetoothLocalDevice::allDevices();
        btOk = !adapters.isEmpty();
        qInfo() << "[BT-CHECK] adapterCount=" << adapters.size();
        if (btOk) {
            const QBluetoothLocalDevice local(adapters.first().address());
            qInfo() << "[BT-CHECK] adapter=" << adapters.first().name()
                    << adapters.first().address().toString()
                    << "valid=" << local.isValid() << "hostMode=" << local.hostMode();
            if (!local.isValid() || local.hostMode() == QBluetoothLocalDevice::HostPoweredOff) {
                btOk = false;
            }
        }
    }
    if (m_bluetoothSupported != btOk) {
        m_bluetoothSupported = btOk;
        if (!m_bluetoothSupported) stopDiscovery();
        emit sensorStateChanged();
    }

    if (isAntPlusRunning()) {
        if (!m_antPlusSupported) {
            m_antPlusSupported = true;
            emit sensorStateChanged();
        }
        return;
    }

#ifdef Q_OS_ANDROID
    const QJsonArray arr = AndroidAntUsb::listAdapters();
    QList<HardwareAdapter> probedAdapters;
    bool supported = false;
    for (const QJsonValue &val : arr) {
        const QJsonObject obj = val.toObject();
        HardwareAdapter adapter;
        adapter.protocol = QStringLiteral("ANT+");
        const QString vid = obj.value(QStringLiteral("vid")).toString();
        const QString pid = obj.value(QStringLiteral("pid")).toString();
        const int bus = obj.value(QStringLiteral("bus")).toInt();
        const int addr = obj.value(QStringLiteral("address")).toInt();
        const QString serial = obj.value(QStringLiteral("serial")).toString();
        adapter.name = obj.value(QStringLiteral("name")).toString();
        adapter.identifier = serial.isEmpty()
            ? QString("%1:%2 · Bus %3 Addr %4").arg(vid, pid).arg(bus).arg(addr)
            : QString("%1:%2 · Bus %3 Addr %4 · SN %5").arg(vid, pid).arg(bus).arg(addr).arg(serial);
        adapter.available = obj.value(QStringLiteral("available")).toBool();
        adapter.active = adapter.available && m_antPlusEnabled;
        adapter.statusText = obj.value(QStringLiteral("status")).toString();
        adapter.target = obj.value(QStringLiteral("target")).toString();
        probedAdapters.append(adapter);
        if (adapter.available) supported = true;
    }
    m_antPlusAdapters = probedAdapters;
    m_antPlusUnsupportedReason = supported
        ? QString()
        : QStringLiteral("ANT+ is not supported (no ANT+ USB receiver detected)");
    if (m_antPlusSupported != supported)
        m_antPlusSupported = supported;
    emit sensorStateChanged();
    if (supported && m_antPlusEnabled && !isAntPlusRunning() &&
        (m_backgroundAntAutoConnectPending || m_discoveryWanted || m_pickerOpen)) {
        m_backgroundAntAutoConnectPending = false;
        startAntPlusDiscovery(false);
    }
    return;
#endif

    const QString program = antPlusBridgePath();
    if (!QFileInfo::exists(program)) {
        if (m_antPlusSupported) {
            m_antPlusSupported = false;
            emit sensorStateChanged();
        }
        return;
    }

    if (m_antPlusProbe) return;
    m_antPlusProbe = new QProcess(this);
    connect(m_antPlusProbe, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
        bool supported = false;
        QString detail;
        QList<HardwareAdapter> probedAdapters;
        if (m_antPlusProbe) {
            const QByteArray stdOutBytes = m_antPlusProbe->readAllStandardOutput();
            const QString errOut = QString::fromUtf8(m_antPlusProbe->readAllStandardError()).trimmed();
            const QJsonDocument doc = QJsonDocument::fromJson(stdOutBytes);
            if (exitStatus == QProcess::NormalExit && exitCode == 0 && doc.isObject()) {
                const QJsonArray arr = doc.object().value(QStringLiteral("adapters")).toArray();
                for (const QJsonValue &val : arr) {
                    const QJsonObject obj = val.toObject();
                    HardwareAdapter adapter;
                    adapter.protocol = QStringLiteral("ANT+");
                    const QString vid = obj.value(QStringLiteral("vid")).toString();
                    const QString pid = obj.value(QStringLiteral("pid")).toString();
                    const int bus = obj.value(QStringLiteral("bus")).toInt();
                    const int addr = obj.value(QStringLiteral("address")).toInt();
                    const QString serial = obj.value(QStringLiteral("serial")).toString();
                    adapter.name = obj.value(QStringLiteral("name")).toString();
                    adapter.identifier = serial.isEmpty()
                        ? QString("%1:%2 · Bus %3 Addr %4").arg(vid, pid).arg(bus).arg(addr)
                        : QString("%1:%2 · Bus %3 Addr %4 · SN %5").arg(vid, pid).arg(bus).arg(addr).arg(serial);
                    adapter.available = obj.value(QStringLiteral("available")).toBool();
                    adapter.active = adapter.available && m_antPlusEnabled;
                    adapter.statusText = obj.value(QStringLiteral("status")).toString();
                    adapter.target = obj.value(QStringLiteral("target")).toString();
                    probedAdapters.append(adapter);
                    if (adapter.available) supported = true;
                }
                if (!supported && !probedAdapters.isEmpty()) {
                    detail = QString("ANT+ USB receiver detected (%1), but unavailable: %2")
                                 .arg(probedAdapters.first().identifier, probedAdapters.first().statusText);
                }
            } else {
                detail = !errOut.isEmpty() ? errOut : QString::fromUtf8(stdOutBytes).trimmed();
            }
            m_antPlusProbe->deleteLater();
            m_antPlusProbe = nullptr;
        }
        m_antPlusAdapters = probedAdapters;
        if (supported) {
            m_antPlusUnsupportedReason.clear();
            qInfo() << "[ANT+-CHECK] adapters=" << m_antPlusAdapters.size() << "supported= true";
        } else {
            m_antPlusUnsupportedReason = detail.isEmpty()
                ? QStringLiteral("ANT+ is not supported (no ANT+ USB receiver detected)")
                : detail;
            qWarning() << "[ANT+-CHECK] adapters=" << m_antPlusAdapters.size()
                       << "supported= false detail=" << m_antPlusUnsupportedReason;
        }
        if (m_antPlusSupported != supported) {
            m_antPlusSupported = supported;
        }
        emit sensorStateChanged();
        if (supported && m_antPlusEnabled && !isAntPlusRunning() &&
            (m_backgroundAntAutoConnectPending || m_discoveryWanted || m_pickerOpen)) {
            m_backgroundAntAutoConnectPending = false;
            startAntPlusDiscovery(false);
        }
    });
    connect(m_antPlusProbe, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (m_antPlusProbe) {
            m_antPlusProbe->deleteLater();
            m_antPlusProbe = nullptr;
        }
        m_antPlusAdapters.clear();
        if (m_antPlusSupported) {
            m_antPlusSupported = false;
            emit sensorStateChanged();
        }
    });
    m_antPlusProbe->start(program, {QStringLiteral("--list-adapters")});
}

void SensorManager::startDiscovery(bool rescan)
{
    m_discoveryWanted = true;
    m_idleSetupScanPending = true;
    if (!m_bluetoothSupported || !m_bluetoothEnabled) return;

#ifdef Q_OS_ANDROID
    // Qt 6.6+ no longer requests Android Bluetooth runtime permissions itself.
    // Ask only for peripheral access (scan + connect), and only when BLE is
    // actually needed. The callback resumes this exact scan after user consent.
    QBluetoothPermission bluetoothPermission;
    bluetoothPermission.setCommunicationModes(QBluetoothPermission::Access);
    const Qt::PermissionStatus permissionStatus =
        QCoreApplication::instance()->checkPermission(bluetoothPermission);
    if (permissionStatus == Qt::PermissionStatus::Undetermined) {
        if (m_blePermissionRequestPending) return;
        m_blePermissionRequestPending = true;
        qInfo() << "[BLE-PERMISSION] Requesting Android Bluetooth scan/connect permission";
        QCoreApplication::instance()->requestPermission(
            bluetoothPermission, this,
            [this, rescan](const QPermission &permission) {
                m_blePermissionRequestPending = false;
                if (permission.status() == Qt::PermissionStatus::Granted) {
                    qInfo() << "[BLE-PERMISSION] Android Bluetooth access granted";
                    refreshProtocolSupport();
                    startDiscovery(rescan);
                } else {
                    qWarning() << "[BLE-PERMISSION] Android Bluetooth access denied";
                    m_discoveryWanted = false;
                    m_idleSetupScanPending = false;
                    setStatus("Bluetooth permission denied — allow Nearby devices access in Android settings.");
                    emit sensorStateChanged();
                }
            });
        return;
    }
    if (permissionStatus == Qt::PermissionStatus::Denied) {
        qWarning() << "[BLE-PERMISSION] Android Bluetooth access is denied";
        setStatus("Bluetooth permission denied — allow Nearby devices access in Android settings.");
        emit sensorStateChanged();
        return;
    }
#endif

    m_discoveryRestartTimer->stop();

    if (rescan) {
        m_autoConnectTriedIds.clear();
        const qint64 cutoffMs = QDateTime::currentMSecsSinceEpoch() - 15000;
        const auto oldCount = m_bleDevices.size();
        m_bleDevices.erase(
            std::remove_if(m_bleDevices.begin(), m_bleDevices.end(), [this, cutoffMs](const BleDeviceEntry &entry) {
                const QString addr = entry.info.address().toString();
                const bool hasPeer = std::any_of(m_peers.cbegin(), m_peers.cend(), [&addr](const Peer *p) {
                    return p && p->info.address().toString() == addr;
                });
                return !hasPeer && entry.lastSeenMs < cutoffMs;
            }),
            m_bleDevices.end());
        if (m_bleDevices.size() != oldCount) {
            emit devicesChanged(discoveredDeviceNames());
        }
        if (m_discovery->isActive()) {
            m_discovery->stop();
        }
    }

    if (hasPendingConnection()) {
        qInfo() << "[BLE-SCAN] Deferring startDiscovery while a BLE handshake is in progress";
        return;
    }

    if (m_discovery->isActive()) {
        qDebug() << "[BLE-SCAN] Discovery already active";
        return;
    }

    qInfo() << "[BLE-SCAN] Starting BLE discovery (timeout=" << kBleDiscoveryWindowMs << "ms, cachedEntries=" << m_bleDevices.size() << ")";
    setStatus("Scanning for Bluetooth Low Energy devices…");
    m_discovery->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
    m_cachedAutoConnectTimer->start(kCachedAutoConnectDelayMs);
}

void SensorManager::stopDiscovery()
{
    m_discoveryWanted = false;
    m_idleSetupScanPending = false;
    if (shouldContinueBleDiscovery()) {
        qDebug() << "[BLE-SCAN] Keeping discovery available for active BLE reconnect/picker";
        return;
    }
    m_discoveryRestartTimer->stop();
    m_cachedAutoConnectTimer->stop();
    if (m_discovery && m_discovery->isActive()) {
        qInfo() << "[BLE-SCAN] Stopping BLE discovery";
        m_discovery->stop();
    }
}

void SensorManager::setSensorPickerOpen(bool open)
{
    m_pickerOpen = open;
    if (open) {
        if (!m_bluetoothSupported || !m_bluetoothEnabled) return;
        if (!isDiscovering() && !hasPendingConnection()) {
            startDiscovery(false);
        } else if (!isDiscovering()) {
            scheduleDiscoveryResume(250);
        }
        return;
    }
    if (!shouldContinueBleDiscovery()) {
        m_discoveryRestartTimer->stop();
        m_cachedAutoConnectTimer->stop();
        if (isDiscovering() && !hasPendingConnection()) {
            qInfo() << "[BLE-SCAN] Stopping BLE discovery after picker closed";
            m_discovery->stop();
        }
    }
}

bool SensorManager::hasPendingBleReconnect() const
{
    for (const auto &rc : m_reconnects) {
        if (rc.protocol == QStringLiteral("BLE")) return true;
    }
    return false;
}

bool SensorManager::hasMissingRememberedBleRole() const
{
    const QSettings settings;
    for (const auto &roleKey : kRoleKeys) {
        if (hasConnectedRole(roleKey)) continue;
        const QString saved = settings.value("devices/" + roleKey).toString();
        if (saved.isEmpty() || saved.endsWith(QStringLiteral("ANT+"))) continue;

        bool peerAlreadyConnected = false;
        for (const auto *peer : m_peers) {
            if (!peer || peer->phase != Peer::Phase::Connected) continue;
            const QString addr = peer->info.address().toString();
            if (!addr.isEmpty() && saved.contains(addr, Qt::CaseInsensitive)) {
                peerAlreadyConnected = true;
                break;
            }
        }
        if (peerAlreadyConnected) continue;

        bool userDisconnected = false;
        for (const auto &uKey : m_userDisconnectedIds) {
            if (uKey.startsWith(QStringLiteral("BLE:"))) {
                const QString addr = uKey.mid(4);
                if (!addr.isEmpty() && saved.contains(addr, Qt::CaseInsensitive)) {
                    userDisconnected = true;
                    break;
                }
            }
        }
        if (!userDisconnected) return true;
    }
    return false;
}

bool SensorManager::shouldContinueBleDiscovery() const
{
    if (!m_bluetoothSupported || !m_bluetoothEnabled) return false;
    if (m_pickerOpen || hasPendingBleReconnect()) return true;
    return m_discoveryWanted && (m_idleSetupScanPending || hasMissingRememberedBleRole());
}

void SensorManager::scheduleDiscoveryResume(int delayMs)
{
    if (!shouldContinueBleDiscovery()) return;
    if (!m_discoveryRestartTimer->isActive() || m_discoveryRestartTimer->remainingTime() > delayMs) {
        m_discoveryRestartTimer->start(delayMs);
    }
}

bool SensorManager::hasImminentReconnect(int windowMs) const
{
    for (const auto &rc : m_reconnects) {
        if (rc.protocol == QStringLiteral("BLE") && rc.sawFreshAdvertisement &&
            rc.timer && rc.timer->isActive() && rc.timer->remainingTime() <= windowMs) {
            return true;
        }
    }
    return false;
}

void SensorManager::resumeDiscoveryIfWanted()
{
    if (!shouldContinueBleDiscovery()) return;
    if (hasPendingConnection()) return;
    if (hasImminentReconnect(2500)) {
        qDebug() << "[BLE-SCAN] Deferring discovery resume while BLE retry is imminent";
        scheduleDiscoveryResume(1500);
        return;
    }
    if (m_discovery && !m_discovery->isActive()) {
        qInfo() << "[BLE-SCAN] Resuming BLE discovery window";
        m_discovery->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
        m_cachedAutoConnectTimer->start(kCachedAutoConnectDelayMs);
    }
}

bool SensorManager::connectDevice(int index)
{
    if (index < 0 || index >= m_bleDevices.size()) return false;
    const QString addr = m_bleDevices.at(index).info.address().toString();
    return connectSensor(QStringLiteral("BLE"), addr);
}

bool SensorManager::connectSensor(const QString &protocol, const QString &id, const QString &preferredRole)
{
    if (id.isEmpty()) return false;
    m_userDisconnectedIds.remove(reconnectMapKey(protocol, id));
    if (!preferredRole.isEmpty()) m_roleHints.remove(preferredRole);

    if (protocol == QStringLiteral("ANT+")) {
        return sendAntPlusConnect(id, preferredRole);
    }
    for (const auto &entry : m_bleDevices) {
        if (entry.info.address().toString() == id) {
            connectPeer(entry.info, preferredRole, false);
            return true;
        }
    }
    qWarning() << "[BLE-CONNECT] Unknown BLE device id=" << id;
    return false;
}

void SensorManager::connectPeer(const QBluetoothDeviceInfo &info, const QString &preferredRole, bool isRetry)
{
    const QString addr = info.address().toString();
    for (const auto *existing : m_peers) {
        if (existing && existing->info.address() == info.address()) {
            qInfo() << "[BLE-CONNECT] Already connecting/connected:" << info.name() << addr;
            setStatus("Already connecting/connected: " + info.name());
            return;
        }
    }

    if (!isRetry) {
        cancelReconnect(QStringLiteral("BLE"), addr);
    } else if (m_reconnects.contains(reconnectMapKey(QStringLiteral("BLE"), addr))) {
        if (auto *t = m_reconnects[reconnectMapKey(QStringLiteral("BLE"), addr)].timer.data()) {
            t->stop();
        }
    }

    QBluetoothLocalDevice::Pairing pairing = QBluetoothLocalDevice::Unpaired;
    bool liveAdv = (info.rssi() != 0);
    for (const auto &entry : m_bleDevices) {
        if (entry.info.address() == info.address()) {
            pairing = entry.pairingStatus;
            liveAdv = entry.liveAdvertisement;
            break;
        }
    }

    qInfo() << "[BLE-CONNECT] Creating central controller for" << info.name() << addr
            << "rssi=" << info.rssi() << "live=" << liveAdv
            << "pairing=" << pairing << "retry=" << isRetry
            << "role=" << preferredRole << "uuids=" << info.serviceUuids();

    auto *peer = new Peer;
    peer->info = info;
    peer->phase = Peer::Phase::WaitingForScanStop;
    peer->pairingStatus = pairing;
    peer->liveAdvertisement = liveAdv;
    peer->preferredRole = preferredRole;
    m_peers.append(peer);

    auto *controller = QLowEnergyController::createCentral(info, this);
    peer->controller = controller;
    qInfo() << "[BLE-CONNECT] remoteAddressType=" << controller->remoteAddressType();

    // Timeout covers WaitingForScanStop -> Connecting -> DiscoveringServices -> Subscribing.
    peer->handshakeTimer = new QTimer(controller);
    peer->handshakeTimer->setSingleShot(true);
    connect(peer->handshakeTimer, &QTimer::timeout, controller, [this, peer] {
        if (!m_peers.contains(peer) || peer->phase == Peer::Phase::Connected || peer->phase == Peer::Phase::Closing) {
            return;
        }
        const auto st = peer->controller ? peer->controller->state() : QLowEnergyController::UnconnectedState;
        qWarning() << "[BLE-TIMEOUT]" << peer->info.name() << peer->info.address().toString()
                   << "phase=" << static_cast<int>(peer->phase) << "controllerState=" << st;
        if (!peer->preferredRole.isEmpty()) {
            m_roleHints.insert(peer->preferredRole, QStringLiteral("Connection timed out"));
        }
        const bool allowRetry = !peer->userInitiatedDisconnect &&
                                (peer->hadConnected || peer->liveAdvertisement || peer->pairingStatus == QBluetoothLocalDevice::Unpaired);
        cleanupPeer(peer, QString("Connection timed out for %1").arg(peer->info.name()), allowRetry);
    });
    peer->handshakeTimer->start(kBleHandshakeTimeoutMs);

    connect(controller, &QLowEnergyController::stateChanged, this,
            [this, peer, controller](QLowEnergyController::ControllerState state) {
        if (!m_peers.contains(peer)) return;
        qInfo() << "[BLE-STATE]" << peer->info.name() << peer->info.address().toString() << "state=" << state;
        emit sensorStateChanged();
        if (state == QLowEnergyController::UnconnectedState &&
            peer->phase != Peer::Phase::WaitingForScanStop &&
            peer->phase != Peer::Phase::Closing) {
            const bool allowRetry = !peer->userInitiatedDisconnect &&
                                    (peer->hadConnected || peer->liveAdvertisement || peer->pairingStatus == QBluetoothLocalDevice::Unpaired);
            cleanupPeer(peer, peer->info.name() + " disconnected", allowRetry);
        }
    });

    connect(controller, &QLowEnergyController::connected, this, [this, peer, controller] {
        if (!m_peers.contains(peer)) return;
        qInfo() << "[BLE-CONNECTED]" << peer->info.name() << peer->info.address().toString()
                << "-> settling" << kBlePostConnectSettleMs << "ms before discoverServices()";
        peer->phase = Peer::Phase::DiscoveringServices;
        setStatus("Connected to " + peer->info.name() + " — discovering sensor services…");
        emit sensorStateChanged();
        QTimer::singleShot(kBlePostConnectSettleMs, controller, [this, peer, controller] {
            if (!m_peers.contains(peer) || peer->phase != Peer::Phase::DiscoveringServices) return;
            controller->discoverServices();
        });
    });

    connect(controller, &QLowEnergyController::disconnected, this, [this, peer] {
        if (!m_peers.contains(peer)) return;
        qInfo() << "[BLE-DISCONNECTED]" << peer->info.name() << peer->info.address().toString()
                << "hadConnected=" << peer->hadConnected
                << "userInitiated=" << peer->userInitiatedDisconnect;
        const bool allowRetry = peer->hadConnected && !peer->userInitiatedDisconnect;
        cleanupPeer(peer, peer->info.name() + " disconnected", allowRetry);
    });

    connect(controller, &QLowEnergyController::serviceDiscovered, this,
            [peer](const QBluetoothUuid &uuid) {
        qInfo() << "[BLE-SVC-FOUND]" << peer->info.name() << "uuid=" << uuid.toString();
        if (uuid == ftmsService || uuid == cyclingPowerService || uuid == cscService || uuid == heartRateService) {
            if (!peer->pendingServices.contains(uuid)) {
                peer->pendingServices.append(uuid);
            }
        }
    });

    connect(controller, &QLowEnergyController::discoveryFinished, this, [this, peer, controller] {
        if (!m_peers.contains(peer)) return;
        qInfo() << "[BLE-SVC-DISCOVERY-DONE]" << peer->info.name()
                << "allServices=" << controller->services()
                << "matching=" << peer->pendingServices;
        if (peer->pendingServices.isEmpty()) {
            if (!peer->preferredRole.isEmpty()) {
                m_roleHints.insert(peer->preferredRole, QStringLiteral("No supported services"));
            }
            cleanupPeer(peer, peer->info.name() + ": no supported cycling services found", false);
            return;
        }
        peer->phase = Peer::Phase::Subscribing;
        subscribeNextService(peer);
    });

    connect(controller, &QLowEnergyController::errorOccurred, this,
            [this, peer, controller, isRetry](QLowEnergyController::Error error) {
        if (!m_peers.contains(peer)) return;
        qCritical() << "[BLE-ERROR]" << peer->info.name() << peer->info.address().toString()
                   << "error=" << error << controller->errorString()
                   << "state=" << controller->state()
                   << "pairing=" << peer->pairingStatus
                   << "live=" << peer->liveAdvertisement;

        QString message = QString("Connection error for %1: %2").arg(peer->info.name(), controller->errorString());
        if (error == QLowEnergyController::ConnectionError &&
            peer->pairingStatus != QBluetoothLocalDevice::Unpaired &&
            !peer->liveAdvertisement) {
            message = QString("Cannot reach paired device %1 — ensure it is awake, not connected elsewhere, or unpair it in Windows Bluetooth settings")
                          .arg(peer->info.name());
        }
        if (!peer->preferredRole.isEmpty()) {
            m_roleHints.insert(peer->preferredRole, QStringLiteral("Connection failed"));
        }

        const bool retryableLive = peer->liveAdvertisement && error != QLowEnergyController::UnknownRemoteDeviceError;
        const bool allowRetry = !peer->userInitiatedDisconnect && (peer->hadConnected || retryableLive);
        cleanupPeer(peer, message, allowRetry);
    });

    setStatus("Connecting to " + info.name() + "…");
    emit sensorStateChanged();

    // Stopping active BLE scanning before connectToDevice() avoids WinRT GATT stalls.
    if (isDiscovering()) {
        qInfo() << "[BLE-CONNECT] Stopping active BLE discovery before connectToDevice()";
        m_discoveryRestartTimer->stop();
        m_discovery->stop();
        auto waitConn = std::make_shared<QMetaObject::Connection>();
        auto started = std::make_shared<bool>(false);
        auto *fallback = new QTimer(controller);
        fallback->setSingleShot(true);
        auto startNow = [this, peer, controller, waitConn, started, fallback] {
            if (*started) return;
            *started = true;
            QObject::disconnect(*waitConn);
            fallback->stop();
            QTimer::singleShot(kBlePostScanStopDelayMs, controller, [this, peer] {
                beginConnectToDevice(peer);
            });
        };
        *waitConn = connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::canceled, controller, startNow);
        connect(fallback, &QTimer::timeout, controller, startNow);
        fallback->start(kBleScanStopSettleMs);
    } else {
        beginConnectToDevice(peer);
    }
}

void SensorManager::beginConnectToDevice(Peer *peer)
{
    if (!m_peers.contains(peer) || !peer->controller || peer->phase != Peer::Phase::WaitingForScanStop) {
        return;
    }
    peer->phase = Peer::Phase::Connecting;
    qInfo() << "[BLE-CONNECT] Calling connectToDevice() for" << peer->info.name() << peer->info.address().toString();
    peer->controller->connectToDevice();
}

void SensorManager::subscribeNextService(Peer *peer)
{
    if (!m_peers.contains(peer) || !peer->controller || peer->phase != Peer::Phase::Subscribing) {
        return;
    }

    while (!peer->pendingServices.isEmpty()) {
        const QBluetoothUuid uuid = peer->pendingServices.takeFirst();
        if (uuid != ftmsService && uuid != cyclingPowerService && uuid != cscService && uuid != heartRateService) {
            continue;
        }
        if (peer->services.contains(uuid)) {
            continue;
        }
        auto *service = peer->controller->createServiceObject(uuid, peer->controller);
        if (!service) {
            qWarning() << "[BLE-SVC] Failed to create service object for" << peer->info.name() << uuid.toString();
            continue;
        }

        qInfo() << "[BLE-SVC] Discovering details (SkipValueDiscovery) for" << peer->info.name() << uuid.toString();
        peer->services.insert(uuid, service);

        auto advanceFlag = std::make_shared<bool>(false);
        auto advance = [this, peer, advanceFlag] {
            if (*advanceFlag) return;
            *advanceFlag = true;
            QTimer::singleShot(0, this, [this, peer] {
                subscribeNextService(peer);
            });
        };
        auto controlPointDescriptorPending = std::make_shared<bool>(false);
        auto enableFtmsControlPoint = [service, peer, advance, controlPointDescriptorPending] {
            if (!peer->ftmsControlPoint.isValid() ||
                !peer->ftmsControlPoint.properties().testFlag(QLowEnergyCharacteristic::Indicate) ||
                !peer->ftmsControlPoint.properties().testFlag(QLowEnergyCharacteristic::Write)) {
                qWarning() << "[FTMS] Control Point write/indication support is not available on" << peer->info.name();
                peer->ftmsControlPoint = QLowEnergyCharacteristic();
                advance();
                return;
            }
            const auto controlDescriptor = peer->ftmsControlPoint.descriptor(cccdUuid);
            if (!controlDescriptor.isValid()) {
                qWarning() << "[FTMS] Control Point indication descriptor missing on" << peer->info.name();
                peer->ftmsControlPoint = QLowEnergyCharacteristic();
                advance();
                return;
            }
            *controlPointDescriptorPending = true;
            qInfo() << "[FTMS] Enabling Control Point indications on" << peer->info.name();
            service->writeDescriptor(controlDescriptor, QByteArray::fromHex("0200"));
        };

        connect(service, &QLowEnergyService::stateChanged, this,
                [this, peer, uuid, service, advance, enableFtmsControlPoint](QLowEnergyService::ServiceState state) {
            if (!m_peers.contains(peer)) return;
            qInfo() << "[BLE-SVC-STATE]" << peer->info.name() << uuid.toString() << "state=" << state;
            if (state != QLowEnergyService::RemoteServiceDiscovered) return;

            QBluetoothUuid characteristicUuid;
            if (uuid == ftmsService) {
                peer->trainer = true;
                peer->ftmsControlPoint = service->characteristic(ftmsControlPointUuid);
                if (peer->ftmsControlPoint.isValid()) {
                    qInfo() << "[FTMS] Control Point available on" << peer->info.name();
                } else {
                    qInfo() << "[FTMS] Telemetry-only trainer; no Control Point on" << peer->info.name();
                }
                characteristicUuid = indoorBikeData;
            } else if (uuid == cyclingPowerService) {
                peer->powerSensor = true;
                characteristicUuid = cyclingPowerMeasurement;
            } else if (uuid == cscService) {
                peer->cadenceSensor = true;
                characteristicUuid = cscMeasurement;
            } else {
                peer->heartRateSensor = true;
                characteristicUuid = heartRateMeasurement;
            }

            const auto chars = service->characteristics();
            for (const auto &ch : chars) {
                qInfo() << "[BLE-CHAR]" << peer->info.name() << ch.uuid().toString() << "props=" << ch.properties();
            }
            const auto characteristic = service->characteristic(characteristicUuid);
            if (!characteristic.isValid()) {
                qWarning() << "[BLE-CHAR-MISSING]" << peer->info.name() << characteristicUuid.toString();
                advance();
                return;
            }

            connect(service, &QLowEnergyService::characteristicChanged, this,
                    [this, peer](const QLowEnergyCharacteristic &changed, const QByteArray &value) {
                if (!m_peers.contains(peer)) return;
                if (!peer->telemetryLogged) {
                    peer->telemetryLogged = true;
                    qInfo() << "[BLE-DATA]" << peer->info.name() << changed.uuid().toString() << "hex=" << value.toHex();
                }
                if (changed.uuid() == ftmsControlPointUuid) handleFtmsControlPointResponse(peer, value);
                else if (changed.uuid() == indoorBikeData) parseIndoorBikeData(peer, value);
                else if (changed.uuid() == cyclingPowerMeasurement) parseCyclingPowerMeasurement(peer, value);
                else if (changed.uuid() == cscMeasurement) parseCscMeasurement(peer, value);
                else if (changed.uuid() == heartRateMeasurement) parseHeartRate(peer, value);
            });

            if (uuid == cscService && !m_telemetry.cadenceAvailable) {
                m_telemetry.cadenceAvailable = true;
                m_telemetry.cadenceRpm = 0;
                publishTelemetry();
            } else if (uuid == cyclingPowerService && !m_telemetry.powerAvailable) {
                m_telemetry.powerAvailable = true;
                m_telemetry.powerWatts = 0.0;
                publishTelemetry();
            }

            const auto descriptor = characteristic.descriptor(cccdUuid);
            if (descriptor.isValid()) {
                const bool supportsNotify = characteristic.properties().testFlag(QLowEnergyCharacteristic::Notify);
                const QByteArray cccdValue = supportsNotify ? QByteArray::fromHex("0100") : QByteArray::fromHex("0200");
                qInfo() << "[BLE-CCCD] Writing" << cccdValue.toHex() << "to" << peer->info.name() << characteristicUuid.toString();
                service->writeDescriptor(descriptor, cccdValue);
            } else {
                qWarning() << "[BLE-CCCD-MISSING]" << peer->info.name() << characteristicUuid.toString();
                if (uuid == ftmsService) enableFtmsControlPoint();
                else advance();
            }
        });

        connect(service, &QLowEnergyService::descriptorWritten, this,
                [peer, uuid, enableFtmsControlPoint, controlPointDescriptorPending, advance]
                (const QLowEnergyDescriptor &desc, const QByteArray &val) {
            qInfo() << "[BLE-CCCD-WRITTEN]" << peer->info.name() << desc.uuid().toString() << "val=" << val.toHex();
            if (uuid == ftmsService && !*controlPointDescriptorPending) {
                enableFtmsControlPoint();
                return;
            }
            *controlPointDescriptorPending = false;
            advance();
        });

        connect(service, &QLowEnergyService::errorOccurred, this,
                [this, peer, uuid, advance](QLowEnergyService::ServiceError err) {
            qCritical() << "[BLE-SVC-ERROR]" << peer->info.name() << uuid.toString() << "err=" << err;
            setStatus("Sensor service error on " + peer->info.name());
            advance();
        });

        QTimer::singleShot(kBleServiceDiscoverDelayMs, service, [this, peer, service] {
            if (!m_peers.contains(peer) || peer->phase != Peer::Phase::Subscribing) return;
            service->discoverDetails(QLowEnergyService::SkipValueDiscovery);
        });
        return;
    }

    // All matching services have finished subscribing.
    const bool anySubscribed = peer->trainer || peer->powerSensor || peer->cadenceSensor || peer->heartRateSensor;
    if (!anySubscribed) {
        cleanupPeer(peer, peer->info.name() + ": no usable sensor services found", false);
        return;
    }

    peer->phase = Peer::Phase::Connected;
    peer->hadConnected = true;
    if (peer->handshakeTimer) peer->handshakeTimer->stop();
    cancelReconnect(QStringLiteral("BLE"), peer->info.address().toString());

    saveRememberedRoles(peer);
    if (!peer->preferredRole.isEmpty()) m_roleHints.remove(peer->preferredRole);
    for (const auto &roleKey : kRoleKeys) {
        if (peerMatchesRole(peer, roleKey)) m_roleHints.remove(roleKey);
    }

    qInfo() << "[BLE-SUBSCRIBED]" << peer->info.name() << peer->info.address().toString()
            << "hr=" << peer->heartRateSensor << "cadence=" << peer->cadenceSensor
            << "power=" << peer->powerSensor << "trainer=" << peer->trainer;
    setStatus("Subscribed to " + peer->info.name() + " sensor data");
    m_idleSetupScanPending = false;
    emit sensorStateChanged();
    if (shouldContinueBleDiscovery()) {
        scheduleDiscoveryResume(800);
    } else {
        m_discoveryRestartTimer->stop();
    }
}

static void retireControllerSafely(QObject *owner,
                                   const QPointer<QLowEnergyController> &controllerPtr,
                                   QHash<QBluetoothUuid, QPointer<QLowEnergyService>> &services)
{
    for (const auto &servicePointer : services) {
        if (servicePointer) {
            QObject::disconnect(servicePointer.data(), nullptr, owner, nullptr);
        }
    }
    services.clear();

    if (!controllerPtr) return;
    auto *controller = controllerPtr.data();
    QObject::disconnect(controller, nullptr, owner, nullptr);

    // Give WinRT async GATT/proxy callbacks time to drain after disconnectFromDevice()
    // before deleting controller (and its child QLowEnergyService instances).
    auto scheduleDelete = [controller](int delayMs) {
        QTimer::singleShot(delayMs, controller, &QObject::deleteLater);
    };
    if (controller->state() != QLowEnergyController::UnconnectedState) {
        QObject::connect(controller, &QLowEnergyController::disconnected, controller, [scheduleDelete] {
            scheduleDelete(400);
        });
        QObject::connect(controller, &QLowEnergyController::stateChanged, controller,
                         [scheduleDelete](QLowEnergyController::ControllerState state) {
            if (state == QLowEnergyController::UnconnectedState) {
                scheduleDelete(400);
            }
        });
        controller->disconnectFromDevice();
        scheduleDelete(1500);
    } else {
        scheduleDelete(400);
    }
}

void SensorManager::cleanupPeer(Peer *peer, const QString &reason, bool allowRetry)
{
    if (!peer || !m_peers.contains(peer)) return;

    const QBluetoothDeviceInfo info = peer->info;
    const QString addr = info.address().toString();
    const QString name = info.name().isEmpty() ? addr : info.name();
    const QString preferredRole = peer->preferredRole;
    const bool userRequested = peer->userInitiatedDisconnect;

    peer->phase = Peer::Phase::Closing;
    m_peers.removeOne(peer);

    if (peer->handshakeTimer) {
        peer->handshakeTimer->stop();
    }

    retireControllerSafely(this, peer->controller, peer->services);
    delete peer;

    reconcileDisconnectedTelemetry();
    publishTelemetry();
    setStatus(reason);

    if (allowRetry && !userRequested && m_bluetoothSupported && m_bluetoothEnabled) {
        scheduleReconnect(QStringLiteral("BLE"), addr, name, preferredRole, info);
    }

    emit sensorStateChanged();
    if (shouldContinueBleDiscovery()) {
        scheduleDiscoveryResume(hasPendingBleReconnect() ? 300 : 600);
    }
}

void SensorManager::saveRememberedRoles(const Peer *peer)
{
    if (!peer) return;
    const QString identifier = bleIdentifier(peer->info);
    QSettings settings;
    if (!peer->preferredRole.isEmpty()) {
        settings.setValue("devices/" + peer->preferredRole, identifier);
    }
    for (const auto &roleKey : kRoleKeys) {
        if (peerMatchesRole(peer, roleKey)) {
            settings.setValue("devices/" + roleKey, identifier);
        }
    }
}

void SensorManager::saveRememberedAntPlusRoles(const QString &antKey)
{
    if (antKey.isEmpty()) return;
    const QString preferredRole = m_antPlusSessions.value(antKey).preferredRole;
    for (const auto &device : m_antPlusDevices) {
        if (antPlusKeyForId(device.value("id").toObject()) != antKey) continue;
        const QString name = device.value("name").toString();
        const QString profile = device.value("profile").toString();
        const QString identifier = QString("%1  ·  %2  ·  ANT+").arg(name, profile);
        QSettings settings;
        if (!preferredRole.isEmpty()) {
            settings.setValue("devices/" + preferredRole, identifier);
        }
        for (const auto &roleKey : kRoleKeys) {
            if (matchesAntPlusRole(device, roleKey)) {
                settings.setValue("devices/" + roleKey, identifier);
            }
        }
        break;
    }
}

void SensorManager::tryAutoConnectRemembered(bool allowCachedPaired)
{
    if (hasPendingConnection()) return;
    QSettings settings;

    for (const auto &roleKey : kRoleKeys) {
        if (hasConnectedRole(roleKey) || isConnectingRole(roleKey)) continue;
        const QString saved = settings.value("devices/" + roleKey).toString();
        if (saved.isEmpty()) continue;

        if (m_bluetoothSupported && m_bluetoothEnabled) {
            for (const auto &entry : m_bleDevices) {
                const QString id = entry.info.address().toString();
                const QString fullId = bleIdentifier(entry.info);
                const QString key = reconnectMapKey(QStringLiteral("BLE"), id);
                if (m_autoConnectTriedIds.contains(key) || m_userDisconnectedIds.contains(key)) continue;
                if (!fullId.contains(saved, Qt::CaseInsensitive) && !saved.contains(id, Qt::CaseInsensitive)) continue;

                // Delay auto-connecting cached Windows-paired entries (rssi == 0) so live
                // advertisements from other devices (e.g. a watch broadcasting HR) are not aborted.
                if (!entry.liveAdvertisement && !allowCachedPaired) continue;

                m_autoConnectTriedIds.insert(key);
                qInfo() << "[BLE-AUTOCONNECT] Remembered role=" << roleKey << "device=" << fullId
                        << "live=" << entry.liveAdvertisement;
                connectPeer(entry.info, roleKey, false);
                return;
            }
        }

        if (m_antPlusSupported && m_antPlusEnabled && isAntPlusRunning()) {
            for (const auto &device : m_antPlusDevices) {
                const QString antKey = antPlusKeyForId(device.value("id").toObject());
                const QString fullId = QString("%1  ·  %2  ·  ANT+")
                    .arg(device.value("name").toString(), device.value("profile").toString());
                const QString mapKey = reconnectMapKey(QStringLiteral("ANT+"), antKey);
                if (m_antPlusSessions.contains(antKey) ||
                    m_autoConnectTriedIds.contains(mapKey) ||
                    m_userDisconnectedIds.contains(mapKey)) {
                    continue;
                }
                if (!fullId.contains(saved, Qt::CaseInsensitive) && !saved.contains(antKey, Qt::CaseInsensitive)) continue;

                m_autoConnectTriedIds.insert(mapKey);
                qInfo() << "[ANT+-AUTOCONNECT] Remembered role=" << roleKey << "device=" << fullId;
                sendAntPlusConnect(antKey, roleKey);
                break;
            }
        }
    }
}

void SensorManager::launchBleReconnect(const QString &key)
{
    if (!m_reconnects.contains(key)) return;
    const ReconnectState state = m_reconnects.value(key);
    if (m_userDisconnectedIds.contains(key)) {
        m_reconnects.remove(key);
        return;
    }
    if (!m_bluetoothSupported || !m_bluetoothEnabled) return;
    if (hasPendingConnection()) {
        qDebug() << "[BLE-RETRY] Deferring retry while another handshake is active:" << state.displayName;
        if (m_reconnects[key].timer) m_reconnects[key].timer->start(1000);
        return;
    }
    QBluetoothDeviceInfo targetInfo = state.bleInfo;
    for (const auto &entry : m_bleDevices) {
        if (entry.info.address().toString() == state.id) {
            targetInfo = entry.info;
            break;
        }
    }
    qInfo() << "[BLE-RETRY] Attempt" << state.attempts
            << (state.sawFreshAdvertisement ? "(advertisement seen)" : "(fallback probe)")
            << "for" << state.displayName << state.id;
    connectPeer(targetInfo, state.preferredRole, true);
}

void SensorManager::scheduleReconnect(const QString &protocol, const QString &id,
                                      const QString &displayName, const QString &preferredRole,
                                      const QBluetoothDeviceInfo &bleInfo)
{
    const QString key = reconnectMapKey(protocol, id);
    if (m_userDisconnectedIds.contains(key)) return;

    ReconnectState &rc = m_reconnects[key];
    rc.protocol = protocol;
    rc.id = id;
    rc.displayName = displayName;
    if (!preferredRole.isEmpty()) rc.preferredRole = preferredRole;
    if (bleInfo.isValid()) rc.bleInfo = bleInfo;

    if (protocol != QStringLiteral("BLE") && rc.attempts >= kMaxReconnectAttempts) {
        qWarning() << "[RECONNECT] Exhausted" << kMaxReconnectAttempts << "retries for" << protocol << displayName << id;
        if (!rc.preferredRole.isEmpty()) {
            m_roleHints.insert(rc.preferredRole, QStringLiteral("Connection lost"));
        }
        if (rc.timer) rc.timer->stop();
        m_reconnects.remove(key);
        setStatus("Could not reconnect to " + displayName);
        emit sensorStateChanged();
        return;
    }

    const int delayIdx = qMin(rc.attempts, kMaxReconnectAttempts - 1);
    const int baseMs = kReconnectDelaysMs[delayIdx];
    const int jitterMs = QRandomGenerator::global()->bounded(0, 400);
    const int delayMs = baseMs + jitterMs;
    rc.attempts += 1;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    rc.waitingSinceMs = nowMs;
    rc.nextAttemptEarliestMs = nowMs + delayMs;
    rc.sawFreshAdvertisement = false;

    if (!rc.timer) {
        rc.timer = new QTimer(this);
        rc.timer->setSingleShot(true);
        connect(rc.timer, &QTimer::timeout, this, [this, key] {
            if (!m_reconnects.contains(key)) return;
            const ReconnectState state = m_reconnects.value(key);
            if (m_userDisconnectedIds.contains(key)) {
                m_reconnects.remove(key);
                return;
            }
            if (state.protocol == QStringLiteral("BLE")) {
                if (!m_bluetoothSupported || !m_bluetoothEnabled) return;
                if (state.sawFreshAdvertisement) {
                    launchBleReconnect(key);
                    return;
                }
                const qint64 elapsedMs = QDateTime::currentMSecsSinceEpoch() - state.waitingSinceMs;
                if (elapsedMs < kBleBlindFallbackIntervalMs) {
                    scheduleDiscoveryResume(200);
                    const int waitMore = static_cast<int>(kBleBlindFallbackIntervalMs - elapsedMs);
                    if (m_reconnects[key].timer) m_reconnects[key].timer->start(qMax(1000, waitMore));
                    return;
                }
                launchBleReconnect(key);
            } else if (state.protocol == QStringLiteral("ANT+")) {
                if (!m_antPlusSupported || !m_antPlusEnabled) return;
                if (!isAntPlusRunning()) {
                    startAntPlusDiscovery();
                    if (m_reconnects[key].timer) m_reconnects[key].timer->start(1500);
                    return;
                }
                qInfo() << "[ANT+-RETRY] Attempt" << state.attempts << "/" << kMaxReconnectAttempts
                        << "for" << state.displayName << state.id;
                sendAntPlusConnect(state.id, state.preferredRole);
            }
        });
    }

    if (protocol == QStringLiteral("BLE")) {
        qInfo() << "[RECONNECT] Watching BLE advertisements for" << displayName << id
                << "attempt=" << rc.attempts << "minCooldown=" << delayMs
                << "ms fallback=" << kBleBlindFallbackIntervalMs << "ms";
        rc.timer->start(kBleBlindFallbackIntervalMs);
    } else {
        qInfo() << "[RECONNECT] Scheduling" << protocol << displayName << id
                << "attempt=" << rc.attempts << "/" << kMaxReconnectAttempts
                << "in" << delayMs << "ms";
        rc.timer->start(delayMs);
    }
}

void SensorManager::cancelReconnect(const QString &protocol, const QString &id)
{
    const QString key = reconnectMapKey(protocol, id);
    if (!m_reconnects.contains(key)) return;
    if (auto *timer = m_reconnects[key].timer.data()) {
        timer->stop();
        timer->deleteLater();
    }
    m_reconnects.remove(key);
}

void SensorManager::cancelAllReconnects()
{
    for (auto &rc : m_reconnects) {
        if (rc.timer) {
            rc.timer->stop();
            rc.timer->deleteLater();
        }
    }
    m_reconnects.clear();
}

void SensorManager::setTrainerTargetPower(int watts)
{
    const int requested = watts < 0 ? -1 : qBound(0, watts, 2000);
    bool bleFtmsControlCandidate = false;
    for (auto *peer : m_peers) {
        if (!peer || peer->phase != Peer::Phase::Connected || !peer->trainer ||
            !peer->ftmsControlPoint.isValid()) continue;
        bleFtmsControlCandidate = true;
        peer->ftmsResistanceMode = false;
        peer->ftmsSimulationMode = false;
        peer->ftmsTargetPowerWatts = requested;
        if (!peer->ftmsControlGranted) {
            // Do not request trainer control while the app is idle. If a
            // request is already in flight, its eventual grant will be stopped.
            if (requested < 0 || peer->ftmsControlRequestSent) continue;
            const auto props = peer->ftmsControlPoint.properties();
            if (!props.testFlag(QLowEnergyCharacteristic::Write)) {
                qWarning() << "[FTMS] Control Point is not writable on" << peer->info.name();
                continue;
            }
            auto *service = peer->services.value(ftmsService).data();
            if (!service) continue;
            peer->ftmsControlRequestSent = true;
            service->writeCharacteristic(peer->ftmsControlPoint, FtmsControl::requestControlCommand(),
                                         QLowEnergyService::WriteWithResponse); // Request Control
            qInfo() << "[FTMS] Requested control from" << peer->info.name();
            continue;
        }
        writeFtmsTargetPower(peer);
    }

    // ANT+ FE-C uses acknowledged Data Page 49 (Target Power, 0.25 W units).
    // Send to connected FE-C trainers only; other ANT+ sensors remain read-only.
    bool antTrainerConnected = false;
    for (const auto &session : m_antPlusSessions) {
        if (session.connected &&
            (session.preferredRole == QStringLiteral("trainer") ||
             antPlusKeyMatchesRole(session.key, QStringLiteral("trainer")))) {
            antTrainerConnected = true;
            break;
        }
    }
    m_lastAntPlusResistancePercent = -2;
    if (!antTrainerConnected || bleFtmsControlCandidate) {
        // Prefer a connected BLE FTMS Control Point over ANT+ to avoid two
        // simultaneous control channels trying to drive the same trainer.
        m_lastAntPlusTargetPowerWatts = -2;
        m_lastAntPlusTargetPowerAtMs = 0;
    } else if (isAntPlusRunning()) {
        // FE-C has no generic pause command: flatten slope mode before leaving
        // route riding so a paused session does not hold its last gradient.
        if (m_lastAntPlusSimulationGradeHundredths != 99999) {
#ifndef Q_OS_ANDROID
            const QJsonObject flatCommand{{QStringLiteral("command"), QStringLiteral("setTrackResistance")},
                                          {QStringLiteral("gradePercent"), 0.0}};
            m_antPlusProcess->write(QJsonDocument(flatCommand).toJson(QJsonDocument::Compact) + '\n');
            qInfo() << "[ANT-FEC] Reset route simulation to 0% grade";
#endif
            m_lastAntPlusSimulationGradeHundredths = 99999;
        }
        // Do not switch a connected FE-C trainer into 0 W ERG merely because
        // the application is idle before a workout has ever started.
        if (requested < 0 && m_lastAntPlusTargetPowerWatts == -2) return;
        const int antTarget = requested < 0 ? 0 : requested;
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (antTarget != m_lastAntPlusTargetPowerWatts &&
            (requested < 0 || m_lastAntPlusTargetPowerAtMs == 0 || nowMs - m_lastAntPlusTargetPowerAtMs >= 1000)) {
#ifdef Q_OS_ANDROID
            if (m_androidAnt) m_androidAnt->setTargetPower(antTarget);
#else
            const QJsonObject command{{QStringLiteral("command"), QStringLiteral("setTargetPower")},
                                      {QStringLiteral("watts"), antTarget}};
            m_antPlusProcess->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n');
#endif
            m_lastAntPlusTargetPowerWatts = antTarget;
            m_lastAntPlusTargetPowerAtMs = nowMs;
            qInfo() << "[ANT-FEC] Requested target power" << antTarget << "W";
        }
    }
}

void SensorManager::setTrainerResistanceLevel(int percent)
{
    const int requested = qBound(0, percent, 100);
    bool bleFtmsControlCandidate = false;
    for (auto *peer : m_peers) {
        if (!peer || peer->phase != Peer::Phase::Connected || !peer->trainer ||
            !peer->ftmsControlPoint.isValid()) continue;
        bleFtmsControlCandidate = true;
        peer->ftmsResistanceMode = true;
        peer->ftmsSimulationMode = false;
        peer->ftmsTargetResistancePercent = requested;
        peer->ftmsTargetPowerWatts = 0;
        if (!peer->ftmsControlGranted) {
            if (peer->ftmsControlRequestSent) continue;
            const auto props = peer->ftmsControlPoint.properties();
            if (!props.testFlag(QLowEnergyCharacteristic::Write)) {
                qWarning() << "[FTMS] Control Point is not writable on" << peer->info.name();
                continue;
            }
            auto *service = peer->services.value(ftmsService).data();
            if (!service) continue;
            peer->ftmsControlRequestSent = true;
            service->writeCharacteristic(peer->ftmsControlPoint, FtmsControl::requestControlCommand(),
                                         QLowEnergyService::WriteWithResponse);
            qInfo() << "[FTMS] Requested control (resistance) from" << peer->info.name();
            continue;
        }
        writeFtmsTargetPower(peer);
    }

    bool antTrainerConnected = false;
    for (const auto &session : m_antPlusSessions) {
        if (session.connected &&
            (session.preferredRole == QStringLiteral("trainer") ||
             antPlusKeyMatchesRole(session.key, QStringLiteral("trainer")))) {
            antTrainerConnected = true;
            break;
        }
    }
    m_lastAntPlusTargetPowerWatts = -2;
    if (!antTrainerConnected || bleFtmsControlCandidate) {
        m_lastAntPlusResistancePercent = -2;
        m_lastAntPlusTargetPowerAtMs = 0;
    } else if (isAntPlusRunning()) {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (m_lastAntPlusSimulationGradeHundredths != 99999) {
#ifndef Q_OS_ANDROID
            const QJsonObject flatCommand{{QStringLiteral("command"), QStringLiteral("setTrackResistance")},
                                          {QStringLiteral("gradePercent"), 0.0}};
            m_antPlusProcess->write(QJsonDocument(flatCommand).toJson(QJsonDocument::Compact) + '\n');
#endif
            m_lastAntPlusSimulationGradeHundredths = 99999;
        }
        if (requested != m_lastAntPlusResistancePercent &&
            (m_lastAntPlusTargetPowerAtMs == 0 || nowMs - m_lastAntPlusTargetPowerAtMs >= 1000)) {
#ifndef Q_OS_ANDROID
            const QJsonObject command{{QStringLiteral("command"), QStringLiteral("setTargetResistance")},
                                      {QStringLiteral("percent"), requested}};
            m_antPlusProcess->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n');
#endif
            m_lastAntPlusResistancePercent = requested;
            m_lastAntPlusTargetPowerAtMs = nowMs;
            qInfo() << "[ANT-FEC] Requested resistance level" << requested << "%";
        }
    }
}

void SensorManager::setTrainerSimulationGrade(double gradePercent)
{
    if (!std::isfinite(gradePercent)) return;
    const double requested = qBound(-20.0, gradePercent, 25.0);
    const int gradeHundredths = qRound(requested * 100.0);
    bool bleFtmsControlCandidate = false;

    for (auto *peer : m_peers) {
        if (!peer || peer->phase != Peer::Phase::Connected || !peer->trainer ||
            !peer->ftmsControlPoint.isValid()) continue;
        bleFtmsControlCandidate = true;
        peer->ftmsSimulationMode = true;
        peer->ftmsResistanceMode = false;
        peer->ftmsTargetGradePercent = requested;
        peer->ftmsTargetPowerWatts = 0;
        if (!peer->ftmsControlGranted) {
            if (peer->ftmsControlRequestSent) continue;
            const auto props = peer->ftmsControlPoint.properties();
            if (!props.testFlag(QLowEnergyCharacteristic::Write)) {
                qWarning() << "[FTMS] Simulation Control Point is not writable on" << peer->info.name();
                setStatus("Trainer cannot accept route simulation commands");
                continue;
            }
            auto *service = peer->services.value(ftmsService).data();
            if (!service) continue;
            peer->ftmsControlRequestSent = true;
            service->writeCharacteristic(peer->ftmsControlPoint, FtmsControl::requestControlCommand(),
                                         QLowEnergyService::WriteWithResponse);
            qInfo() << "[FTMS] Requested control for route simulation from" << peer->info.name();
            continue;
        }
        writeFtmsTargetPower(peer);
    }

    bool antTrainerConnected = false;
    for (const auto &session : m_antPlusSessions) {
        if (session.connected &&
            (session.preferredRole == QStringLiteral("trainer") ||
             antPlusKeyMatchesRole(session.key, QStringLiteral("trainer")))) {
            antTrainerConnected = true;
            break;
        }
    }

    m_lastAntPlusTargetPowerWatts = -2;
    m_lastAntPlusResistancePercent = -2;
    if (!antTrainerConnected || bleFtmsControlCandidate) {
        m_lastAntPlusSimulationGradeHundredths = 99999;
        m_lastAntPlusTargetPowerAtMs = 0;
    } else if (isAntPlusRunning()) {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (gradeHundredths != m_lastAntPlusSimulationGradeHundredths &&
            (m_lastAntPlusTargetPowerAtMs == 0 || nowMs - m_lastAntPlusTargetPowerAtMs >= 1000)) {
#ifdef Q_OS_ANDROID
            setStatus("ANT+ route simulation is not available on Android yet");
#else
            const QJsonObject command{{QStringLiteral("command"), QStringLiteral("setTrackResistance")},
                                      {QStringLiteral("gradePercent"), requested}};
            m_antPlusProcess->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n');
            m_lastAntPlusSimulationGradeHundredths = gradeHundredths;
            m_lastAntPlusTargetPowerAtMs = nowMs;
            qInfo() << "[ANT-FEC] Requested simulated grade" << requested << "%";
#endif
        }
    }
}

void SensorManager::writeFtmsTargetPower(Peer *peer)
{
    if (!peer || !peer->ftmsControlGranted || !peer->ftmsControlPoint.isValid()) return;
    auto *service = peer->services.value(ftmsService).data();
    if (!service) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (peer->ftmsSimulationMode) {
        if (peer->ftmsLastWrittenSimulationMode &&
            qRound(peer->ftmsTargetGradePercent * 100.0) == qRound(peer->ftmsLastWrittenGradePercent * 100.0)) {
            return;
        }
        if (peer->ftmsLastCommandAtMs > 0 && nowMs - peer->ftmsLastCommandAtMs < 1000) return;
        const QByteArray command = FtmsControl::setIndoorBikeSimulationCommand(peer->ftmsTargetGradePercent);
        service->writeCharacteristic(peer->ftmsControlPoint, command, QLowEnergyService::WriteWithResponse);
        peer->ftmsLastWrittenSimulationMode = true;
        peer->ftmsLastWrittenGradePercent = peer->ftmsTargetGradePercent;
        peer->ftmsLastWrittenResistanceMode = false;
        peer->ftmsLastWrittenResistancePercent = -2;
        peer->ftmsLastWrittenTargetPowerWatts = -2;
        peer->ftmsLastCommandAtMs = nowMs;
        qInfo() << "[FTMS] Wrote indoor bike simulation grade" << peer->ftmsTargetGradePercent
                << "% to" << peer->info.name();
        return;
    }

    if (peer->ftmsResistanceMode) {
        if (peer->ftmsLastWrittenResistanceMode &&
            peer->ftmsTargetResistancePercent == peer->ftmsLastWrittenResistancePercent) {
            return;
        }
        if (peer->ftmsLastCommandAtMs > 0 && nowMs - peer->ftmsLastCommandAtMs < 1000) return;
        const QByteArray command = FtmsControl::setTargetResistanceLevelCommand(peer->ftmsTargetResistancePercent);
        service->writeCharacteristic(peer->ftmsControlPoint, command, QLowEnergyService::WriteWithResponse);
        peer->ftmsLastWrittenResistanceMode = true;
        peer->ftmsLastWrittenSimulationMode = false;
        peer->ftmsLastWrittenGradePercent = 999.0;
        peer->ftmsLastWrittenResistancePercent = peer->ftmsTargetResistancePercent;
        peer->ftmsLastWrittenTargetPowerWatts = -2;
        peer->ftmsLastCommandAtMs = nowMs;
        qInfo() << "[FTMS] Wrote resistance command" << command.toHex() << "to" << peer->info.name();
        return;
    }

    if (!peer->ftmsLastWrittenResistanceMode &&
        peer->ftmsTargetPowerWatts == peer->ftmsLastWrittenTargetPowerWatts) {
        return;
    }
    // Avoid flooding the trainer while a ramp is interpolating; keep the latest target
    // and send it at most once per second. Stop sends FTMS Stop immediately.
    if (peer->ftmsTargetPowerWatts >= 0 && peer->ftmsLastCommandAtMs > 0 &&
        nowMs - peer->ftmsLastCommandAtMs < 1000) return;
    const QByteArray command = peer->ftmsTargetPowerWatts < 0
        ? FtmsControl::stopCommand()
        : FtmsControl::setTargetPowerCommand(peer->ftmsTargetPowerWatts);
    service->writeCharacteristic(peer->ftmsControlPoint, command, QLowEnergyService::WriteWithResponse);
    peer->ftmsLastWrittenResistanceMode = false;
    peer->ftmsLastWrittenSimulationMode = false;
    peer->ftmsLastWrittenGradePercent = 999.0;
    peer->ftmsLastWrittenTargetPowerWatts = peer->ftmsTargetPowerWatts;
    peer->ftmsLastWrittenResistancePercent = -2;
    peer->ftmsLastCommandAtMs = nowMs;
    qInfo() << "[FTMS] Wrote ERG command" << command.toHex() << "to" << peer->info.name();
}

void SensorManager::handleFtmsControlPointResponse(Peer *peer, const QByteArray &data)
{
    if (!peer || data.size() < 3 || static_cast<quint8>(data[0]) != 0x80) return;
    const quint8 requestOpcode = static_cast<quint8>(data[1]);
    const quint8 resultCode = static_cast<quint8>(data[2]);
    qInfo() << "[FTMS] Control Point response" << peer->info.name()
            << "request=" << requestOpcode << "result=" << resultCode;
    if (requestOpcode == 0x00) {
        peer->ftmsControlGranted = FtmsControl::isSuccessfulResponse(data, 0x00);
        if (peer->ftmsControlGranted) writeFtmsTargetPower(peer);
        else {
            qWarning() << "[FTMS] Trainer rejected control request on" << peer->info.name()
                       << "result=" << resultCode;
            setStatus("Trainer does not allow ERG control");
        }
    } else if (resultCode != 0x01) {
        if (requestOpcode == 0x11)
            setStatus("Trainer rejected FTMS route simulation; choose visual-only or another control mode");
        qWarning() << "[FTMS] Trainer rejected ERG command" << peer->info.name()
                   << "opcode=" << requestOpcode << "result=" << resultCode;
        setStatus("Smart trainer rejected an ERG command");
    }
}

void SensorManager::parseIndoorBikeData(Peer *peer, const QByteArray &data)
{
    if (data.size() < 2) return;
    const quint16 flags = readU16(data, 0);
    qsizetype offset = 2;
    bool capabilityChanged = false;
    if (!(flags & 0x0001)) { // Instantaneous speed (0.01 km/h) is present unless More Data is set.
        if (offset + 2 > data.size()) return;
        m_telemetry.speedKmh = readU16(data, offset) * 0.01;
        m_telemetry.speedAvailable = true;
        offset += 2;
    }
    if (flags & 0x0002) offset += 2;    // Average speed.
    if (flags & 0x0004) {
        if (offset + 2 > data.size()) return;
        if (peer && !peer->cadenceSensor) {
            peer->cadenceSensor = true;
            capabilityChanged = true;
        }
        m_telemetry.cadenceRpm = qRound(readU16(data, offset) / 2.0);
        m_telemetry.cadenceAvailable = true;
        offset += 2;
    }
    if (flags & 0x0008) offset += 2;    // Average cadence.
    if (flags & 0x0010) offset += 3;    // Total distance.
    if (flags & 0x0020) offset += 2;    // Resistance level.
    if (flags & 0x0040) {
        if (offset + 2 > data.size()) return;
        if (peer && !peer->powerSensor) {
            peer->powerSensor = true;
            capabilityChanged = true;
        }
        m_telemetry.powerWatts = static_cast<qint16>(readU16(data, offset));
        m_telemetry.powerAvailable = true;
        offset += 2;
    }
    if (flags & 0x0080) offset += 2;    // Average power.
    if (flags & 0x0100) offset += 5;    // Expended energy.
    if (flags & 0x0200) {
        if (offset >= data.size()) return;
        m_telemetry.heartRateBpm = static_cast<quint8>(data.at(offset));
        m_telemetry.heartRateAvailable = true;
        if (peer && !peer->heartRateSensor && m_telemetry.heartRateBpm > 0) {
            peer->heartRateSensor = true;
            capabilityChanged = true;
        }
    }
    if (capabilityChanged) emit sensorStateChanged();
    publishTelemetry();
}

void SensorManager::updateCrankCadence(Peer *peer, quint16 revolutions, quint16 eventTime)
{
    if (!peer) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (!peer->haveCrankSample) {
        peer->lastCrankRevolutions = revolutions;
        peer->lastCrankEventTime = eventTime;
        peer->haveCrankSample = true;
        peer->lastCrankMotionMs = 0;
        if (!m_telemetry.cadenceAvailable) {
            m_telemetry.cadenceRpm = 0;
            m_telemetry.cadenceAvailable = true;
        }
        return;
    }

    const quint16 revDelta = static_cast<quint16>(revolutions - peer->lastCrankRevolutions);
    const quint16 timeDelta = static_cast<quint16>(eventTime - peer->lastCrankEventTime);
    if (revDelta > 0 && timeDelta > 0) {
        peer->lastCrankMotionMs = nowMs;
        const int rpm = qRound((static_cast<double>(revDelta) * 60.0 * 1024.0) / timeDelta);
        m_telemetry.cadenceRpm = qBound(0, rpm, 300);
        m_telemetry.cadenceAvailable = true;
    } else if (peer->lastCrankMotionMs == 0 || (nowMs - peer->lastCrankMotionMs) >= 3500) {
        m_telemetry.cadenceRpm = 0;
        m_telemetry.cadenceAvailable = true;
    }
    peer->lastCrankRevolutions = revolutions;
    peer->lastCrankEventTime = eventTime;
}

void SensorManager::reconcileDisconnectedTelemetry()
{
    bool anyHr = false;
    bool anyPower = false;
    bool anyCadence = false;
    bool anyTrainer = false;
    for (const auto *peer : m_peers) {
        if (!peer || peer->phase != Peer::Phase::Connected) continue;
        if (peer->heartRateSensor) anyHr = true;
        if (peer->powerSensor || peer->trainer) anyPower = true;
        if (peer->cadenceSensor || peer->trainer) anyCadence = true;
        if (peer->trainer) anyTrainer = true;
    }
    if (!anyTrainer) {
        m_telemetry.speedAvailable = false;
        m_telemetry.speedKmh = 0.0;
    }
    if (!anyHr) {
        m_telemetry.heartRateAvailable = false;
        m_telemetry.heartRateBpm = 0;
    }
    if (!anyPower) {
        m_telemetry.powerAvailable = false;
        m_telemetry.powerWatts = 0.0;
    }
    if (!anyCadence) {
        m_telemetry.cadenceAvailable = false;
        m_telemetry.cadenceRpm = 0;
    }
}

void SensorManager::parseCyclingPowerMeasurement(Peer *peer, const QByteArray &data)
{
    if (data.size() < 4) return;
    const quint16 flags = readU16(data, 0);
    const qint16 watts = static_cast<qint16>(readU16(data, 2));
    m_telemetry.powerWatts = watts;
    m_telemetry.powerAvailable = true;

    qsizetype offset = 4;
    if (flags & 0x0001) offset += 1; // Pedal Power Balance
    if (flags & 0x0004) offset += 2; // Accumulated Torque
    if (flags & 0x0010) offset += 6; // Wheel Revolution Data
    bool crankMoved = false;
    if ((flags & 0x0020) && offset + 4 <= data.size()) {
        const bool newlyCadence = peer && !peer->cadenceSensor;
        if (peer) peer->cadenceSensor = true;
        const quint16 revolutions = readU16(data, offset);
        const quint16 eventTime = readU16(data, offset + 2);
        crankMoved = peer && peer->haveCrankSample && revolutions != peer->lastCrankRevolutions;
        updateCrankCadence(peer, revolutions, eventTime);
        if (newlyCadence) {
            qInfo() << "[BLE-CAPABILITY]" << peer->info.name() << "provides crank cadence in 0x2A63";
            emit sensorStateChanged();
        }
    }
    if (peer && (watts != 0 || crankMoved)) {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (peer->lastLivePowerLogMs == 0 || (nowMs - peer->lastLivePowerLogMs) >= 3000) {
            peer->lastLivePowerLogMs = nowMs;
            qInfo() << "[BLE-POWER-LIVE]" << peer->info.name() << "watts=" << watts
                    << "cadenceRpm=" << m_telemetry.cadenceRpm << "hex=" << data.toHex();
        }
    }
    publishTelemetry();
}

void SensorManager::parseCscMeasurement(Peer *peer, const QByteArray &data)
{
    if (data.isEmpty()) return;
    const quint8 flags = static_cast<quint8>(data.at(0));
    qsizetype offset = 1;
    if (flags & 0x01) offset += 6; // Wheel revolutions + event time.
    if (flags & 0x02) {
        if (offset + 4 > data.size()) return;
        const quint16 revolutions = readU16(data, offset);
        const quint16 eventTime = readU16(data, offset + 2);
        updateCrankCadence(peer, revolutions, eventTime);
        publishTelemetry();
    }
}

void SensorManager::parseHeartRate(Peer *, const QByteArray &data)
{
    if (data.size() < 2) return;
    const quint8 flags = static_cast<quint8>(data.at(0));
    qsizetype offset = 1;
    m_telemetry.heartRateBpm = (flags & 0x01) && data.size() >= 3 ? static_cast<int>(readU16(data, offset)) : static_cast<quint8>(data.at(offset));
    offset += (flags & 0x01) ? 2 : 1;
    m_telemetry.heartRateAvailable = true;
    QList<double> rrIntervalsMs;
    // BLE HRS bit 3 indicates Energy Expended; bit 4 indicates RR intervals.
    if (flags & 0x08) offset += 2;
    if (flags & 0x10) {
        while (offset + 2 <= data.size()) {
            const quint16 raw = readU16(data, offset); offset += 2;
            const double rrMs = raw * (1000.0 / 1024.0);
            if (rrMs >= 250.0 && rrMs <= 2500.0) rrIntervalsMs.append(rrMs);
        }
    }
    if (!rrIntervalsMs.isEmpty()) emit rrIntervalsReceived(rrIntervalsMs);
    publishTelemetry();
}

void SensorManager::disconnectAllBluetooth()
{
    for (auto it = m_reconnects.begin(); it != m_reconnects.end();) {
        if (it->protocol == QStringLiteral("BLE")) {
            if (it->timer) {
                it->timer->stop();
                it->timer->deleteLater();
            }
            it = m_reconnects.erase(it);
        } else {
            ++it;
        }
    }
    stopDiscovery();

    const auto peers = m_peers;
    m_peers.clear();
    for (auto *peer : peers) {
        if (!peer) continue;
        peer->userInitiatedDisconnect = true;
        peer->phase = Peer::Phase::Closing;
        if (peer->handshakeTimer) peer->handshakeTimer->stop();
        retireControllerSafely(this, peer->controller, peer->services);
        delete peer;
    }

    m_telemetry = {};
    publishTelemetry();
    emit sensorStateChanged();
}

void SensorManager::disconnectAll()
{
    cancelAllReconnects();
    stopAntPlus();
    disconnectAllBluetooth();
    setStatus("No sensors connected");
}

void SensorManager::publishTelemetry()
{
    WorkoutTelemetry telemetry = m_telemetry;
    if (m_antPlusTelemetry.powerAvailable) {
        telemetry.powerWatts = m_antPlusTelemetry.powerWatts;
        telemetry.powerAvailable = true;
    }
    if (m_antPlusTelemetry.speedAvailable) {
        telemetry.speedKmh = m_antPlusTelemetry.speedKmh;
        telemetry.speedAvailable = true;
    }
    if (m_antPlusTelemetry.cadenceAvailable) {
        telemetry.cadenceRpm = m_antPlusTelemetry.cadenceRpm;
        telemetry.cadenceAvailable = true;
    }
    if (m_antPlusTelemetry.heartRateAvailable) {
        telemetry.heartRateBpm = m_antPlusTelemetry.heartRateBpm;
        telemetry.heartRateAvailable = true;
    }
    emit telemetryChanged(telemetry);
}

void SensorManager::reconcileAntPlusTelemetry()
{
    m_antPlusTelemetry = {};
    for (const auto &session : m_antPlusSessions) {
        if (!session.connected) continue;
        if (session.powerAvailable) {
            m_antPlusTelemetry.powerWatts = session.powerWatts;
            m_antPlusTelemetry.powerAvailable = true;
        }
        if (session.speedAvailable) {
            m_antPlusTelemetry.speedKmh = session.speedKmh;
            m_antPlusTelemetry.speedAvailable = true;
        }
        if (session.cadenceAvailable) {
            m_antPlusTelemetry.cadenceRpm = session.cadenceRpm;
            m_antPlusTelemetry.cadenceAvailable = true;
        }
        if (session.heartRateAvailable) {
            m_antPlusTelemetry.heartRateBpm = session.heartRateBpm;
            m_antPlusTelemetry.heartRateAvailable = true;
        }
    }
    publishTelemetry();
}

void SensorManager::clearAntPlusTelemetry()
{
    m_antPlusTelemetry = {};
    publishTelemetry();
}

bool SensorManager::hasAnyConnectedAntPlus() const
{
    return std::any_of(m_antPlusSessions.cbegin(), m_antPlusSessions.cend(), [](const AntPlusSession &s) {
        return s.connected;
    });
}

bool SensorManager::antPlusKeyMatchesRole(const QString &antKey, const QString &roleKey) const
{
    for (const auto &device : m_antPlusDevices) {
        if (antPlusKeyForId(device.value("id").toObject()) == antKey) {
            return matchesAntPlusRole(device, roleKey);
        }
    }
    int deviceType = 0;
    if (parseAntPlusKey(antKey, nullptr, &deviceType, nullptr)) {
        const QJsonObject synthetic{{"id", QJsonObject{{"deviceType", deviceType}}}};
        return matchesAntPlusRole(synthetic, roleKey);
    }
    return false;
}

QString SensorManager::antPlusDisplayNameForKey(const QString &antKey) const
{
    for (const auto &dev : m_antPlusDevices) {
        if (antPlusKeyForId(dev.value("id").toObject()) == antKey) {
            return dev.value("name").toString();
        }
    }
    return antKey;
}

void SensorManager::setStatus(const QString &status)
{
    m_status = status;
    emit statusChanged(m_status);
}

QString SensorManager::statusText() const { return m_status; }

QString SensorManager::antPlusUnsupportedReason() const
{
    return m_antPlusUnsupportedReason;
}

QList<HardwareAdapter> SensorManager::hardwareAdapters() const
{
    QList<HardwareAdapter> list;
    const auto btAdapters = QBluetoothLocalDevice::allDevices();
    for (int i = 0; i < btAdapters.size(); ++i) {
        const auto &info = btAdapters.at(i);
        const QBluetoothLocalDevice local(info.address());
        const bool valid = local.isValid();
        const auto mode = local.hostMode();
        const bool poweredOn = valid && mode != QBluetoothLocalDevice::HostPoweredOff;

        HardwareAdapter item;
        item.protocol = QStringLiteral("BLE");
        item.name = info.name().isEmpty() ? QStringLiteral("Bluetooth Adapter") : info.name();
        item.identifier = info.address().toString();
        item.available = poweredOn;
        item.active = poweredOn && m_bluetoothEnabled && (i == 0);
        if (!valid) {
            item.statusText = QStringLiteral("Invalid adapter");
        } else if (mode == QBluetoothLocalDevice::HostPoweredOff) {
            item.statusText = QStringLiteral("Powered off");
        } else if (!m_bluetoothEnabled) {
            item.statusText = QStringLiteral("Disabled in app");
        } else if (i == 0) {
            item.statusText = QStringLiteral("Active");
        } else {
            item.statusText = QStringLiteral("Available (secondary)");
        }
        list.append(item);
    }

    int connectedCount = 0;
    for (const auto &session : m_antPlusSessions) {
        if (session.connected) ++connectedCount;
    }
    bool markedActiveAnt = false;
    for (const auto &ant : m_antPlusAdapters) {
        HardwareAdapter item = ant;
        if (item.available && !m_antPlusEnabled) {
            item.active = false;
            item.statusText = QStringLiteral("Disabled in app");
        } else if (item.available && isAntPlusRunning()) {
            const bool isThisTarget = !m_activeAntPlusAdapterTarget.isEmpty()
                ? (item.target == m_activeAntPlusAdapterTarget)
                : !markedActiveAnt;
            if (isThisTarget) {
                markedActiveAnt = true;
                item.active = true;
                item.statusText = connectedCount > 0
                    ? QString("Active · %1 sensor(s) connected").arg(connectedCount)
                    : QStringLiteral("Active · scanning");
            } else {
                item.active = false;
                item.statusText = QStringLiteral("Ready (standby)");
            }
        } else {
            item.active = false;
        }
        list.append(item);
    }
    return list;
}

QStringList SensorManager::antPlusDeviceNames() const
{
    QStringList names;
    for (const auto &device : m_antPlusDevices) {
        names.append(QString("%1  ·  %2  ·  ANT+")
                     .arg(device.value("name").toString(), device.value("profile").toString()));
    }
    return names;
}

bool SensorManager::antPlusNetworkKeyConfigured() const
{
    return !QSettings().value("antplus/networkKey").toString().isEmpty() ||
           !qEnvironmentVariable("KINETIQO_ANTPLUS_NETWORK_KEY").isEmpty();
}

bool SensorManager::isAntPlusRunning() const
{
#ifdef Q_OS_ANDROID
    return m_androidAnt && m_androidAnt->isRunning();
#else
    return m_antPlusProcess && m_antPlusProcess->state() != QProcess::NotRunning;
#endif
}

void SensorManager::configureAntPlusNetworkKey(const QString &key)
{
    const QString compact = QString(key).remove(QRegularExpression("[\\s:-]"));
    if (compact.size() != 16 || !QRegularExpression("^[0-9A-Fa-f]{16}$").match(compact).hasMatch()) {
        setStatus("ANT+ key must be 8 bytes (16 hexadecimal characters)");
        return;
    }
    QSettings().setValue("antplus/networkKey", compact.toUpper());
    setStatus("ANT+ network key saved locally");
}

void SensorManager::startAntPlusDiscovery(bool restartIfRunning)
{
    if (!m_antPlusEnabled) return;
    if (isAntPlusRunning()) {
        if (!restartIfRunning || !m_antPlusSessions.isEmpty()) {
            emit antPlusDevicesChanged(antPlusDeviceNames());
            tryAutoConnectRemembered(false);
            return;
        }
        stopAntPlus();
    }

    QString key = QSettings().value("antplus/networkKey").toString();
    if (key.isEmpty()) {
        key = qEnvironmentVariable("KINETIQO_ANTPLUS_NETWORK_KEY");
    }

#ifdef Q_OS_ANDROID
    QString target;
    for (const auto &adapter : m_antPlusAdapters) {
        if (adapter.available && !adapter.target.isEmpty()) {
            target = adapter.target;
            break;
        }
    }
    if (target.isEmpty()) {
        const QJsonArray arr = AndroidAntUsb::listAdapters();
        if (!arr.isEmpty()) target = arr.first().toObject().value(QStringLiteral("target")).toString();
    }
    if (target.isEmpty()) {
        m_antPlusSupported = false;
        emit sensorStateChanged();
        setStatus("No ANT+ USB receiver detected");
        return;
    }
    if (!AndroidAntUsb::hasPermission(target)) {
        if (!m_antUsbPermissionPending) {
            m_antUsbPermissionPending = true;
            setStatus("Requesting ANT+ USB permission…");
            AndroidAntUsb::requestPermission(target);
        }
        return;
    }
    QByteArray netKey = key.isEmpty() ? AntPlus::defaultNetworkKey() : AntPlus::parseNetworkKey(key);
    if (netKey.size() != 8) netKey = AntPlus::defaultNetworkKey();

    m_antPlusDevices.clear();
    m_antPlusSessions.clear();
    m_activeAntPlusAdapterTarget.clear();
    emit antPlusDevicesChanged({});
    if (m_androidAnt) m_androidAnt->start(target, netKey);
    setStatus("Starting ANT+ USB scan…");
    return;
#endif

    const QString program = antPlusBridgePath();
    if (!QFileInfo::exists(program)) {
        m_antPlusSupported = false;
        emit sensorStateChanged();
        setStatus("ANT+ bridge is missing from this installation");
        return;
    }

    m_antPlusDevices.clear();
    m_antPlusSessions.clear();
    m_activeAntPlusAdapterTarget.clear();
    m_antPlusBuffer.clear();
    m_antPlusErrBuffer.clear();
    emit antPlusDevicesChanged({});
    m_antPlusProcess = new QProcess(this);
    auto environment = QProcessEnvironment::systemEnvironment();
    if (!key.isEmpty()) {
        environment.insert("KINETIQO_ANTPLUS_NETWORK_KEY", key);
    } else {
        environment.remove("KINETIQO_ANTPLUS_NETWORK_KEY");
    }
    for (const auto &adapter : m_antPlusAdapters) {
        if (adapter.available && !adapter.target.isEmpty()) {
            environment.insert("KINETIQO_ANTPLUS_ADAPTER", adapter.target);
            break;
        }
    }
    m_antPlusProcess->setProcessEnvironment(environment);
    connect(m_antPlusProcess, &QProcess::readyReadStandardOutput,
            this, &SensorManager::handleAntPlusOutput);
    connect(m_antPlusProcess, &QProcess::readyReadStandardError,
            this, &SensorManager::handleAntPlusErrorOutput);
    connect(m_antPlusProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        qCritical() << "[ANT+-PROC] Bridge process error:" << m_antPlusProcess->errorString();
        setStatus("ANT+ bridge error: " + m_antPlusProcess->errorString());
    });
    connect(m_antPlusProcess, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
        handleAntPlusOutput();
        handleAntPlusErrorOutput();
        qInfo() << "[ANT+-PROC] Bridge finished exitCode=" << exitCode << "status=" << exitStatus;
        if (m_antPlusProcess) m_antPlusProcess->deleteLater();
        m_antPlusProcess = nullptr;
        m_antPlusSessions.clear();
        m_activeAntPlusAdapterTarget.clear();
        clearAntPlusTelemetry();
        emit sensorStateChanged();
        if (exitCode != 0) {
            refreshProtocolSupport();
        }
    });
    m_antPlusProcess->start(program);
    if (!m_antPlusProcess->waitForStarted(3000)) {
        qCritical() << "[ANT+-PROC] Failed to start bridge:" << m_antPlusProcess->errorString();
        setStatus("Could not start ANT+ USB bridge: " + m_antPlusProcess->errorString());
        m_antPlusProcess->deleteLater();
        m_antPlusProcess = nullptr;
        return;
    }
    qInfo() << "[ANT+-PROC] Started ANT+ bridge:" << program;
    setStatus("Starting ANT+ USB scan…");
}

bool SensorManager::connectAntPlusDevice(int index)
{
    if (index < 0 || index >= m_antPlusDevices.size()) return false;
    const QString key = antPlusKeyForId(m_antPlusDevices.at(index).value("id").toObject());
    return sendAntPlusConnect(key);
}

bool SensorManager::sendAntPlusConnect(const QString &antKey, const QString &preferredRole)
{
    if (!isAntPlusRunning() || antKey.isEmpty()) {
        return false;
    }

    int deviceNumber = 0;
    int deviceType = 0;
    int transmissionType = 0;
    QString displayName = antKey;
    bool foundDevice = false;
    for (const auto &device : m_antPlusDevices) {
        const auto id = device.value("id").toObject();
        if (antPlusKeyForId(id) != antKey) continue;
        deviceNumber = id.value("deviceNumber").toInt();
        deviceType = id.value("deviceType").toInt();
        transmissionType = id.value("transmissionType").toInt();
        displayName = device.value("name").toString();
        foundDevice = true;
        break;
    }
    if (!foundDevice && !parseAntPlusKey(antKey, &deviceNumber, &deviceType, &transmissionType)) {
        return false;
    }

    cancelReconnect(QStringLiteral("ANT+"), antKey);
    AntPlusSession &session = m_antPlusSessions[antKey];
    session.key = antKey;
    if (!preferredRole.isEmpty()) {
        session.preferredRole = preferredRole;
    }
    session.connected = false;
    qInfo() << "[ANT+-CONNECT] Sending connect for" << displayName << antKey;
#ifdef Q_OS_ANDROID
    if (m_androidAnt) {
        m_androidAnt->connectDevice(static_cast<uint16_t>(deviceNumber),
                                    static_cast<uint8_t>(deviceType),
                                    static_cast<uint8_t>(transmissionType));
    }
#else
    const QJsonObject command{
        {"command", "connect"},
        {"deviceNumber", deviceNumber},
        {"deviceType", deviceType},
        {"transmissionType", transmissionType}
    };
    m_antPlusProcess->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + "\n");
#endif
    emit sensorStateChanged();
    return true;
}

void SensorManager::stopAntPlus()
{
    auto *process = m_antPlusProcess;
    for (auto it = m_reconnects.begin(); it != m_reconnects.end();) {
        if (it->protocol == QStringLiteral("ANT+")) {
            if (it->timer) {
                it->timer->stop();
                it->timer->deleteLater();
            }
            it = m_reconnects.erase(it);
        } else {
            ++it;
        }
    }
    m_antPlusSessions.clear();
    m_activeAntPlusAdapterTarget.clear();
#ifdef Q_OS_ANDROID
    Q_UNUSED(process);
    if (m_androidAnt) m_androidAnt->stop();
    clearAntPlusTelemetry();
    emit sensorStateChanged();
    return;
#endif
    if (!process) return;
    m_antPlusProcess = nullptr;
    QObject::disconnect(process, nullptr, this, nullptr);
    if (process->state() != QProcess::NotRunning) {
        process->write("{\"command\":\"stop\"}\n");
        process->waitForBytesWritten(250);
        if (!process->waitForFinished(1500)) {
            process->terminate();
            if (!process->waitForFinished(500)) process->kill();
        }
    }
    process->deleteLater();
    clearAntPlusTelemetry();
    emit sensorStateChanged();
}

void SensorManager::handleAntPlusOutput()
{
    if (!m_antPlusProcess) return;
    m_antPlusBuffer += m_antPlusProcess->readAllStandardOutput();
    while (true) {
        const qsizetype newline = m_antPlusBuffer.indexOf('\n');
        if (newline < 0) break;
        const QByteArray line = m_antPlusBuffer.left(newline).trimmed();
        m_antPlusBuffer.remove(0, newline + 1);
        const auto document = QJsonDocument::fromJson(line);
        if (document.isObject()) handleAntPlusMessage(document.object());
    }
}

void SensorManager::handleAntPlusErrorOutput()
{
    if (!m_antPlusProcess) return;
    m_antPlusErrBuffer += m_antPlusProcess->readAllStandardError();
    while (true) {
        const qsizetype newline = m_antPlusErrBuffer.indexOf('\n');
        if (newline < 0) break;
        const QString line = QString::fromUtf8(m_antPlusErrBuffer.left(newline)).trimmed();
        m_antPlusErrBuffer.remove(0, newline + 1);
        if (line.isEmpty()) continue;
        if (line.startsWith(QStringLiteral("[ERROR]"))) {
            qCritical() << "[ANT+]" << line;
        } else if (line.startsWith(QStringLiteral("[WARN]"))) {
            qWarning() << "[ANT+]" << line;
        } else if (line.startsWith(QStringLiteral("[DEBUG]"))) {
            qDebug() << "[ANT+]" << line;
        } else {
            qInfo() << "[ANT+]" << line;
        }
    }
}

void SensorManager::handleAntPlusMessage(const QJsonObject &message)
{
    const QString type = message.value("type").toString();
    if (type == "adapter") {
        m_activeAntPlusAdapterTarget = message.value("target").toString();
        emit sensorStateChanged();
    } else if (type == "device") {
        const auto id = message.value("id").toObject();
        const auto key = antPlusKeyForId(id);
        auto it = std::find_if(m_antPlusDevices.begin(), m_antPlusDevices.end(), [&key](const QJsonObject &item) {
            return antPlusKeyForId(item.value("id").toObject()) == key;
        });
        if (it == m_antPlusDevices.end()) {
            m_antPlusDevices.append(message);
            qInfo() << "[ANT+-DISCOVERED]" << message.value("name").toString()
                    << message.value("profile").toString() << key;
        } else {
            *it = message;
        }
        emit antPlusDevicesChanged(antPlusDeviceNames());
        setStatus("ANT+ found: " + message.value("name").toString());
        tryAutoConnectRemembered(false);
    } else if (type == "telemetry") {
        QString antKey;
        if (message.contains("id")) {
            antKey = antPlusKeyForId(message.value("id").toObject());
        } else if (m_antPlusSessions.size() == 1) {
            antKey = m_antPlusSessions.cbegin().key();
        }
        if (antKey.isEmpty()) return;

        AntPlusSession &session = m_antPlusSessions[antKey];
        session.key = antKey;
        if (!session.connected) {
            session.connected = true;
            cancelReconnect(QStringLiteral("ANT+"), antKey);
            saveRememberedAntPlusRoles(antKey);
            if (!session.preferredRole.isEmpty()) m_roleHints.remove(session.preferredRole);
            qInfo() << "[ANT+-CONNECTED]" << antKey;
            emit sensorStateChanged();
        }
        const auto data = message.value("data").toObject();
        if (!data.value("power").isNull()) {
            session.powerWatts = data.value("power").toDouble();
            session.powerAvailable = true;
        }
        if (!data.value("speed").isNull()) {
            const double speed = data.value("speed").toDouble();
            if (std::isfinite(speed) && speed >= 0.0 && speed <= 100.0) {
                session.speedKmh = speed;
                session.speedAvailable = true;
            }
        }
        if (!data.value("cadence").isNull()) {
            session.cadenceRpm = data.value("cadence").toInt();
            session.cadenceAvailable = true;
        }
        if (!data.value("heartRate").isNull()) {
            session.heartRateBpm = data.value("heartRate").toInt();
            session.heartRateAvailable = true;
        }
        const QJsonArray rrIntervals = data.value("rrIntervalsMs").toArray();
        if (!rrIntervals.isEmpty()) {
            QList<double> validIntervals;
            validIntervals.reserve(rrIntervals.size());
            for (const QJsonValue &value : rrIntervals) {
                const double rrMs = value.toDouble();
                if (rrMs >= 250.0 && rrMs <= 2500.0) validIntervals.append(rrMs);
            }
            if (!validIntervals.isEmpty()) emit rrIntervalsReceived(validIntervals);
        }
        reconcileAntPlusTelemetry();
    } else if (type == "disconnected") {
        const QString antKey = antPlusKeyForId(message.value("id").toObject());
        const QString reason = message.value("reason").toString();
        const AntPlusSession prev = m_antPlusSessions.take(antKey);
        qWarning() << "[ANT+-DISCONNECTED]" << antKey << "reason=" << reason;

        const QString displayName = antPlusDisplayNameForKey(antKey);
        reconcileAntPlusTelemetry();
        setStatus(displayName + " disconnected: " + reason);

        const QString mapKey = reconnectMapKey(QStringLiteral("ANT+"), antKey);
        if (prev.connected && !m_userDisconnectedIds.contains(mapKey) && m_antPlusSupported && m_antPlusEnabled) {
            scheduleReconnect(QStringLiteral("ANT+"), antKey, displayName, prev.preferredRole);
        }
        emit sensorStateChanged();
    } else if (type == "status" || type == "error") {
        const QString text = message.value("text").toString();
        if (type == "error") qCritical() << "[ANT+-ERROR]" << text;
        else qInfo() << "[ANT+-STATUS]" << text;

        if (type == "error" && text.contains("USB dongle", Qt::CaseInsensitive)) {
            if (m_antPlusSupported) {
                m_antPlusSupported = false;
                emit sensorStateChanged();
            }
        }
        if (type == "error" && message.contains("id")) {
            const QString antKey = antPlusKeyForId(message.value("id").toObject());
            m_antPlusSessions.remove(antKey);
            reconcileAntPlusTelemetry();
            emit sensorStateChanged();
        }
        setStatus(text);
    }
}
