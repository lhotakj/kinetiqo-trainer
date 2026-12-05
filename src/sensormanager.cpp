#include "sensormanager.h"

#include <QBluetoothLocalDevice>
#include <QDebug>
#include <QMetaType>
#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>
#include <QtEndian>
#include <algorithm>

namespace {
const QBluetoothUuid ftmsService(QStringLiteral("00001826-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid indoorBikeData(QStringLiteral("00002ad2-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cyclingPowerService(QStringLiteral("00001818-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cyclingPowerMeasurement(QStringLiteral("00002a63-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cscService(QStringLiteral("00001816-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cscMeasurement(QStringLiteral("00002a5b-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid heartRateService(QStringLiteral("0000180d-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid heartRateMeasurement(QStringLiteral("00002a37-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cccdUuid(QStringLiteral("00002902-0000-1000-8000-00805f9b34fb"));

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

QString antPlusBridgePath()
{
    QString program = QCoreApplication::applicationDirPath() + "/antplus-bridge";
#ifdef Q_OS_WIN
    program += ".bin";
#endif
    return program;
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
    static const QRegularExpression hrRe(QStringLiteral("\\bhr\\b|\\bhrm\\b|heart|belt|strap|tickr|polar|oh1|verity"), QRegularExpression::CaseInsensitiveOption);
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
}

SensorManager::SensorManager(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<WorkoutTelemetry>();
    m_bluetoothEnabled = QSettings().value("protocols/bluetoothEnabled", true).toBool();
    m_antPlusEnabled = QSettings().value("protocols/antPlusEnabled", true).toBool();

    m_discovery = new QBluetoothDeviceDiscoveryAgent(this);
    m_discovery->setLowEnergyDiscoveryTimeout(10000);
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this,
            [this](const QBluetoothDeviceInfo &info) {
        if (!m_bluetoothEnabled) return;
        if (info.coreConfigurations() & QBluetoothDeviceInfo::LowEnergyCoreConfiguration) {
            // Keep the picker focused on devices that are likely to provide
            // cycling telemetry. Service UUIDs are best when advertised; many
            // watches (including some Garmin models) only expose their name.
            const QString deviceName = info.name().toLower();
            const QStringList relevantNames = {
                "garmin", "fenix", "hr", "heart", "polar", "wahoo",
                "tacx", "thinkrider", "kickr", "elite", "saris",
                "cadence", "power", "trainer", "cycling"
            };
            const bool nameLooksRelevant = std::any_of(
                relevantNames.cbegin(), relevantNames.cend(),
                [&deviceName](const QString &token) { return deviceName.contains(token); });
            const bool advertisesRelevantService =
                info.serviceUuids().contains(ftmsService) ||
                info.serviceUuids().contains(cyclingPowerService) ||
                info.serviceUuids().contains(cscService) ||
                info.serviceUuids().contains(heartRateService);
            if (!nameLooksRelevant && !advertisesRelevantService) return;
            qInfo() << "[BLE-DISCOVERED]" << info.name() << info.address().toString()
                    << "rssi=" << info.rssi() << "uuids=" << info.serviceUuids();
            auto it = std::find_if(m_devices.begin(), m_devices.end(), [&info](const auto &item) {
                return item.address() == info.address();
            });
            if (it == m_devices.end()) m_devices.append(info);
            else *it = info;
            emit devicesChanged(discoveredDeviceNames());
        }
    });
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::finished, this, [this] {
        setStatus(QString("Discovery finished — %1 BLE device(s) found").arg(m_devices.size()));
    });
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::canceled, this, [this] {
        setStatus("Discovery stopped");
    });
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this,
            [this](QBluetoothDeviceDiscoveryAgent::Error error) {
        if (error == QBluetoothDeviceDiscoveryAgent::PoweredOffError ||
            error == QBluetoothDeviceDiscoveryAgent::InvalidBluetoothAdapterError ||
            error == QBluetoothDeviceDiscoveryAgent::UnsupportedDiscoveryMethod) {
            m_bluetoothSupported = false;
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

QStringList SensorManager::discoveredDeviceNames() const
{
    QStringList names;
    for (const auto &device : m_devices) {
        const QString label = device.name().isEmpty() ? QStringLiteral("Unknown device") : device.name();
        names.append(QString("%1 (%2)").arg(label, device.address().toString()));
    }
    return names;
}

QList<DiscoveredSensor> SensorManager::discoveredSensors(const QString &roleKey) const
{
    QList<DiscoveredSensor> sensors;
    for (int i = 0; i < m_devices.size(); ++i) {
        const auto &device = m_devices.at(i);
        const Peer *matchedPeer = nullptr;
        for (const auto *peer : m_peers) {
            if (peer->info.address() == device.address()) {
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
        DiscoveredSensor entry;
        entry.displayName = label;
        entry.identifier = QString("%1 (%2)").arg(label, device.address().toString());
        entry.protocol = QStringLiteral("BLE");
        entry.index = i;
        entry.signalBars = signalBarsFromRssi(device.rssi());
        if (matchedPeer && matchedPeer->controller) {
            const auto state = matchedPeer->controller->state();
            entry.connected = (state == QLowEnergyController::ConnectedState ||
                               state == QLowEnergyController::DiscoveredState);
            entry.connecting = !entry.connected &&
                               (matchedPeer->connectingRequested ||
                                state == QLowEnergyController::ConnectingState ||
                                state == QLowEnergyController::DiscoveringState);
        }
        sensors.append(entry);
    }
    for (int i = 0; i < m_antPlusDevices.size(); ++i) {
        const auto &device = m_antPlusDevices.at(i);
        if (!matchesAntPlusRole(device, roleKey)) {
            continue;
        }
        const QString name = device.value("name").toString();
        const QString profile = device.value("profile").toString();
        const QString key = antPlusKeyForId(device.value("id").toObject());
        DiscoveredSensor entry;
        entry.displayName = name;
        entry.identifier = QString("%1  ·  %2  ·  ANT+").arg(name, profile);
        entry.protocol = QStringLiteral("ANT+");
        entry.index = i;
        entry.signalBars = 4;
        if (!m_activeAntPlusKey.isEmpty() && key == m_activeAntPlusKey) {
            entry.connected = m_antPlusConnected;
            entry.connecting = !m_antPlusConnected;
        }
        sensors.append(entry);
    }
    return sensors;
}

void SensorManager::disconnectSensor(const QString &protocol, int index)
{
    if (protocol == QStringLiteral("ANT+")) {
        stopAntPlus();
        emit sensorStateChanged();
        return;
    }
    if (index < 0 || index >= m_devices.size()) return;
    const QBluetoothAddress address = m_devices.at(index).address();
    for (auto *peer : m_peers) {
        if (peer->info.address() == address && peer->controller) {
            peer->controller->disconnectFromDevice();
            return;
        }
    }
}

bool SensorManager::hasConnectedRole(const QString &roleKey) const
{
    for (const auto *peer : m_peers) {
        if (!peer || !peer->controller) continue;
        const auto state = peer->controller->state();
        if (state != QLowEnergyController::ConnectedState &&
            state != QLowEnergyController::DiscoveredState) {
            continue;
        }
        if (roleKey == QStringLiteral("heartRate") && peer->heartRateSensor) return true;
        if (roleKey == QStringLiteral("cadence") && peer->cadenceSensor) return true;
        if (roleKey == QStringLiteral("power") && peer->powerSensor) return true;
        if (roleKey == QStringLiteral("trainer") && peer->trainer) return true;
    }
    if (m_antPlusConnected && !m_activeAntPlusKey.isEmpty()) {
        for (const auto &device : m_antPlusDevices) {
            if (antPlusKeyForId(device.value("id").toObject()) == m_activeAntPlusKey) {
                return matchesAntPlusRole(device, roleKey);
            }
        }
    }
    return false;
}

bool SensorManager::hasPendingConnection() const
{
    for (const auto *peer : m_peers) {
        if (!peer || !peer->controller) continue;
        const auto state = peer->controller->state();
        if (peer->connectingRequested ||
            state == QLowEnergyController::ConnectingState ||
            state == QLowEnergyController::DiscoveringState) {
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
        stopDiscovery();
        disconnectAllBluetooth();
        m_devices.clear();
        emit devicesChanged({});
        setStatus("Bluetooth disabled");
    } else if (m_bluetoothSupported) {
        startDiscovery();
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
    } else if (m_antPlusSupported && antPlusNetworkKeyConfigured()) {
        startAntPlusDiscovery();
    }
    emit sensorStateChanged();
}

void SensorManager::refreshProtocolSupport()
{
    const auto adapters = QBluetoothLocalDevice::allDevices();
    bool btOk = !adapters.isEmpty();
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
        const bool supported = (exitStatus == QProcess::NormalExit && exitCode == 0);
        if (m_antPlusProbe) {
            m_antPlusProbe->deleteLater();
            m_antPlusProbe = nullptr;
        }
        if (m_antPlusSupported != supported) {
            m_antPlusSupported = supported;
            emit sensorStateChanged();
        }
    });
    connect(m_antPlusProbe, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (m_antPlusProbe) {
            m_antPlusProbe->deleteLater();
            m_antPlusProbe = nullptr;
        }
        if (m_antPlusSupported) {
            m_antPlusSupported = false;
            emit sensorStateChanged();
        }
    });
    m_antPlusProbe->start(program, {QStringLiteral("--check-usb")});
}

void SensorManager::startDiscovery()
{
    if (!m_bluetoothSupported || !m_bluetoothEnabled) return;
    if (hasPendingConnection()) {
        qInfo() << "[BLE-SCAN] Skipping startDiscovery while a BLE connection is in progress";
        return;
    }
    if (m_discovery->isActive()) m_discovery->stop();
    m_devices.clear();
    emit devicesChanged({});
    setStatus("Scanning for Bluetooth Low Energy devices…");
    m_discovery->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
}

void SensorManager::stopDiscovery()
{
    if (m_discovery->isActive()) m_discovery->stop();
}

bool SensorManager::connectDevice(int index)
{
    if (index < 0 || index >= m_devices.size()) return false;
    connectPeer(m_devices.at(index));
    return true;
}

void SensorManager::connectPeer(const QBluetoothDeviceInfo &info)
{
    for (const auto *peer : m_peers)
        if (peer->info.address() == info.address()) {
            qInfo() << "[BLE-CONNECT] Already connecting/connected:" << info.name() << info.address().toString();
            setStatus("Already connecting/connected: " + info.name());
            return;
        }

    qInfo() << "[BLE-CONNECT] Creating central controller for" << info.name()
            << info.address().toString() << "rssi=" << info.rssi()
            << "uuids=" << info.serviceUuids();

    auto *peer = new Peer;
    peer->info = info;
    peer->connectingRequested = true;
    m_peers.append(peer);
    auto *controller = QLowEnergyController::createCentral(info, this);
    peer->controller = controller;
    qInfo() << "[BLE-CONNECT] remoteAddressType=" << controller->remoteAddressType();

    connect(controller, &QLowEnergyController::stateChanged, this,
            [this, peer, controller](QLowEnergyController::ControllerState state) {
        qInfo() << "[BLE-STATE]" << peer->info.name() << peer->info.address().toString() << "state=" << state;
        if (state == QLowEnergyController::ConnectedState || state == QLowEnergyController::DiscoveredState) {
            peer->connectingRequested = false;
        }
        emit sensorStateChanged();
    });
    connect(controller, &QLowEnergyController::connected, this, [this, peer, controller] {
        qInfo() << "[BLE-CONNECTED]" << peer->info.name() << peer->info.address().toString() << "-> calling discoverServices()";
        peer->connectingRequested = false;
        setStatus("Connected to " + peer->info.name() + " — discovering sensor services…");
        emit sensorStateChanged();
        controller->discoverServices();
    });
    connect(controller, &QLowEnergyController::disconnected, this, [this, peer, controller] {
        const QString deviceName = peer->info.name();
        qInfo() << "[BLE-DISCONNECTED]" << deviceName << peer->info.address().toString();

        // A disconnected peer must be removed so the same sensor can be
        // connected again. Disconnect service callbacks before freeing Peer:
        // each callback captures the Peer pointer.
        m_peers.removeOne(peer);
        for (const auto &servicePointer : peer->services) {
            if (servicePointer) {
                auto *service = servicePointer.data();
                QObject::disconnect(service, nullptr, this, nullptr);
                service->deleteLater();
            }
        }
        peer->services.clear();

        // Prevent any queued controller callbacks from dereferencing Peer
        // after it is released.
        QObject::disconnect(controller, nullptr, this, nullptr);
        controller->deleteLater();
        delete peer;

        setStatus(deviceName + " disconnected");
        reconcileDisconnectedTelemetry();
        publishTelemetry();
        emit sensorStateChanged();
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
        qInfo() << "[BLE-SVC-DISCOVERY-DONE]" << peer->info.name()
                << "allServices=" << controller->services()
                << "matching=" << peer->pendingServices;
        if (peer->pendingServices.isEmpty()) {
            setStatus(peer->info.name() + ": no supported cycling services found");
        } else {
            for (const auto &uuid : std::as_const(peer->pendingServices)) {
                subscribeService(peer, uuid);
            }
        }
        emit sensorStateChanged();
    });
    connect(controller, &QLowEnergyController::errorOccurred, this,
            [this, peer, controller](QLowEnergyController::Error error) {
        qWarning() << "[BLE-ERROR]" << peer->info.name() << peer->info.address().toString()
                   << "error=" << error << controller->errorString()
                   << "state=" << controller->state();
        setStatus("Connection error for " + peer->info.name() + ": " + controller->errorString());
        if (controller->state() == QLowEnergyController::UnconnectedState) {
            peer->connectingRequested = false;
            m_peers.removeOne(peer);
            QObject::disconnect(controller, nullptr, this, nullptr);
            controller->deleteLater();
            delete peer;
            reconcileDisconnectedTelemetry();
            publishTelemetry();
        }
        emit sensorStateChanged();
    });

    setStatus("Connecting to " + info.name() + "…");
    // Stopping active BLE scanning before connectToDevice() avoids WinRT GATT stalls.
    const bool wasScanning = isDiscovering();
    if (wasScanning) {
        qInfo() << "[BLE-CONNECT] Stopping active BLE discovery before connectToDevice()";
        stopDiscovery();
    }
    emit sensorStateChanged();
    if (wasScanning) {
        QTimer::singleShot(150, controller, [info, controller] {
            qInfo() << "[BLE-CONNECT] Calling connectToDevice() after scan stop for" << info.name();
            controller->connectToDevice();
        });
    } else {
        qInfo() << "[BLE-CONNECT] Calling connectToDevice() immediately for" << info.name();
        controller->connectToDevice();
    }

    QTimer::singleShot(20000, controller, [this, peer, controller] {
        const auto st = controller->state();
        if (st == QLowEnergyController::ConnectingState ||
            st == QLowEnergyController::DiscoveringState ||
            peer->connectingRequested) {
            qWarning() << "[BLE-TIMEOUT]" << peer->info.name() << peer->info.address().toString()
                       << "stuck in state=" << st << "- disconnecting timed-out controller";
            peer->connectingRequested = false;
            setStatus("Connection timed out for " + peer->info.name());
            m_peers.removeOne(peer);
            QObject::disconnect(controller, nullptr, this, nullptr);
            controller->disconnectFromDevice();
            controller->deleteLater();
            delete peer;
            reconcileDisconnectedTelemetry();
            publishTelemetry();
            emit sensorStateChanged();
        }
    });
}

void SensorManager::subscribeService(Peer *peer, const QBluetoothUuid &uuid)
{
    if (uuid != ftmsService && uuid != cyclingPowerService && uuid != cscService && uuid != heartRateService) return;
    if (peer->services.contains(uuid)) return;
    auto *service = peer->controller->createServiceObject(uuid, this);
    if (!service) {
        qWarning() << "[BLE-SVC] Failed to create service object for" << peer->info.name() << uuid.toString();
        return;
    }
    qInfo() << "[BLE-SVC] Discovering details (SkipValueDiscovery) for" << peer->info.name() << uuid.toString();
    peer->services.insert(uuid, service);
    connect(service, &QLowEnergyService::stateChanged, this, [this, peer, uuid, service](QLowEnergyService::ServiceState state) {
        qInfo() << "[BLE-SVC-STATE]" << peer->info.name() << uuid.toString() << "state=" << state;
        if (state != QLowEnergyService::ServiceDiscovered) return;
        QBluetoothUuid characteristicUuid;
        if (uuid == ftmsService) {
            peer->trainer = true;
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
            return;
        }
        connect(service, &QLowEnergyService::characteristicChanged, this,
                [this, peer](const QLowEnergyCharacteristic &changed, const QByteArray &value) {
            if (!peer->telemetryLogged) {
                peer->telemetryLogged = true;
                qInfo() << "[BLE-DATA]" << peer->info.name() << changed.uuid().toString() << "hex=" << value.toHex();
            }
            if (changed.uuid() == indoorBikeData) parseIndoorBikeData(peer, value);
            else if (changed.uuid() == cyclingPowerMeasurement) parseCyclingPowerMeasurement(peer, value);
            else if (changed.uuid() == cscMeasurement) parseCscMeasurement(peer, value);
            else if (changed.uuid() == heartRateMeasurement) parseHeartRate(peer, value);
        });
        const auto descriptor = characteristic.descriptor(cccdUuid);
        if (descriptor.isValid()) {
            const bool supportsNotify = characteristic.properties().testFlag(QLowEnergyCharacteristic::Notify);
            const QByteArray cccdValue = supportsNotify ? QByteArray::fromHex("0100") : QByteArray::fromHex("0200");
            qInfo() << "[BLE-CCCD] Writing" << cccdValue.toHex() << "to" << peer->info.name() << characteristicUuid.toString();
            service->writeDescriptor(descriptor, cccdValue);
        } else {
            qWarning() << "[BLE-CCCD-MISSING]" << peer->info.name() << characteristicUuid.toString();
        }
        if (uuid == cscService && !m_telemetry.cadenceAvailable) {
            m_telemetry.cadenceAvailable = true;
            m_telemetry.cadenceRpm = 0;
            publishTelemetry();
        } else if (uuid == cyclingPowerService && !m_telemetry.powerAvailable) {
            m_telemetry.powerAvailable = true;
            m_telemetry.powerWatts = 0.0;
            publishTelemetry();
        }
        setStatus("Subscribed to " + peer->info.name() + " sensor data");
        emit sensorStateChanged();
    });
    connect(service, &QLowEnergyService::descriptorWritten, this,
            [peer](const QLowEnergyDescriptor &desc, const QByteArray &val) {
        qInfo() << "[BLE-CCCD-WRITTEN]" << peer->info.name() << desc.uuid().toString() << "val=" << val.toHex();
    });
    connect(service, &QLowEnergyService::errorOccurred, this,
            [this, peer, uuid](QLowEnergyService::ServiceError err) {
        qWarning() << "[BLE-SVC-ERROR]" << peer->info.name() << uuid.toString() << "err=" << err;
        setStatus("Sensor service error on " + peer->info.name());
    });
    service->discoverDetails(QLowEnergyService::SkipValueDiscovery);
}

void SensorManager::parseIndoorBikeData(Peer *peer, const QByteArray &data)
{
    if (data.size() < 2) return;
    const quint16 flags = readU16(data, 0);
    qsizetype offset = 2;
    if (!(flags & 0x0001)) offset += 2; // Instantaneous speed is present unless More Data is set.
    if (flags & 0x0002) offset += 2;    // Average speed.
    if (flags & 0x0004) {
        if (offset + 2 > data.size()) return;
        if (peer) peer->cadenceSensor = true;
        m_telemetry.cadenceRpm = qRound(readU16(data, offset) / 2.0);
        m_telemetry.cadenceAvailable = true;
        offset += 2;
    }
    if (flags & 0x0008) offset += 2;    // Average cadence.
    if (flags & 0x0010) offset += 3;    // Total distance.
    if (flags & 0x0020) offset += 2;    // Resistance level.
    if (flags & 0x0040) {
        if (offset + 2 > data.size()) return;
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
    }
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
    for (const auto *peer : m_peers) {
        if (!peer || !peer->controller) continue;
        const auto st = peer->controller->state();
        if (st != QLowEnergyController::ConnectedState &&
            st != QLowEnergyController::DiscoveredState) {
            continue;
        }
        if (peer->heartRateSensor) anyHr = true;
        if (peer->powerSensor || peer->trainer) anyPower = true;
        if (peer->cadenceSensor || peer->trainer) anyCadence = true;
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
    m_telemetry.heartRateBpm = (flags & 0x01) && data.size() >= 3
        ? static_cast<int>(readU16(data, 1)) : static_cast<quint8>(data.at(1));
    m_telemetry.heartRateAvailable = true;
    publishTelemetry();
}

void SensorManager::disconnectAllBluetooth()
{
    if (m_discovery && m_discovery->isActive()) m_discovery->stop();

    // Detach the list first, then disconnect every callback before releasing
    // Peer objects. Controller/service lambdas capture raw Peer pointers.
    const auto peers = m_peers;
    m_peers.clear();
    for (auto *peer : peers) {
        for (const auto &servicePointer : peer->services) {
            if (servicePointer) {
                auto *service = servicePointer.data();
                QObject::disconnect(service, nullptr, this, nullptr);
                service->deleteLater();
            }
        }
        peer->services.clear();

        if (peer->controller) {
            auto *controller = peer->controller.data();
            QObject::disconnect(controller, nullptr, this, nullptr);
            controller->disconnectFromDevice();
            controller->deleteLater();
        }
        delete peer;
    }

    m_telemetry = {};
    publishTelemetry();
}

void SensorManager::disconnectAll()
{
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

void SensorManager::clearAntPlusTelemetry()
{
    m_antPlusTelemetry = {};
    publishTelemetry();
}

void SensorManager::setStatus(const QString &status)
{
    m_status = status;
    emit statusChanged(m_status);
}

QString SensorManager::statusText() const { return m_status; }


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
    return !QSettings().value("antplus/networkKey").toString().isEmpty();
}

bool SensorManager::isAntPlusRunning() const
{
    return m_antPlusProcess && m_antPlusProcess->state() != QProcess::NotRunning;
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

void SensorManager::startAntPlusDiscovery()
{
    if (!m_antPlusEnabled) return;
    if (m_antPlusProcess && m_antPlusProcess->state() != QProcess::NotRunning)
        stopAntPlus();

    const QString key = QSettings().value("antplus/networkKey").toString();
    if (key.isEmpty()) {
        setStatus("Configure your ANT+ network key first");
        return;
    }

    const QString program = antPlusBridgePath();
    if (!QFileInfo::exists(program)) {
        m_antPlusSupported = false;
        emit sensorStateChanged();
        setStatus("ANT+ bridge is missing from this installation");
        return;
    }

    m_antPlusDevices.clear();
    m_antPlusBuffer.clear();
    emit antPlusDevicesChanged({});
    m_antPlusProcess = new QProcess(this);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("KINETIQO_ANTPLUS_NETWORK_KEY", key);
    m_antPlusProcess->setProcessEnvironment(environment);
    connect(m_antPlusProcess, &QProcess::readyReadStandardOutput,
            this, &SensorManager::handleAntPlusOutput);
    connect(m_antPlusProcess, &QProcess::readyReadStandardError, this, [this] {
        if (m_antPlusProcess) m_antPlusProcess->readAllStandardError();
    });
    connect(m_antPlusProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        setStatus("ANT+ bridge error: " + m_antPlusProcess->errorString());
    });
    connect(m_antPlusProcess, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this](int, QProcess::ExitStatus) {
        handleAntPlusOutput();
        if (m_antPlusProcess) m_antPlusProcess->deleteLater();
        m_antPlusProcess = nullptr;
        m_activeAntPlusKey.clear();
        m_antPlusConnected = false;
        clearAntPlusTelemetry();
        emit sensorStateChanged();
    });
    m_antPlusProcess->start(program);
    if (!m_antPlusProcess->waitForStarted(3000)) {
        setStatus("Could not start ANT+ USB bridge: " + m_antPlusProcess->errorString());
        m_antPlusProcess->deleteLater();
        m_antPlusProcess = nullptr;
        return;
    }
    setStatus("Starting ANT+ USB scan…");
}

bool SensorManager::connectAntPlusDevice(int index)
{
    if (!m_antPlusProcess || m_antPlusProcess->state() == QProcess::NotRunning ||
        index < 0 || index >= m_antPlusDevices.size()) return false;
    const auto id = m_antPlusDevices.at(index).value("id").toObject();
    m_activeAntPlusKey = antPlusKeyForId(id);
    m_antPlusConnected = false;
    const QJsonObject command{
        {"command", "connect"},
        {"deviceNumber", id.value("deviceNumber")},
        {"deviceType", id.value("deviceType")},
        {"transmissionType", id.value("transmissionType")}
    };
    m_antPlusProcess->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + "\n");
    emit sensorStateChanged();
    return true;
}

void SensorManager::stopAntPlus()
{
    auto *process = m_antPlusProcess;
    m_activeAntPlusKey.clear();
    m_antPlusConnected = false;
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

void SensorManager::handleAntPlusMessage(const QJsonObject &message)
{
    const QString type = message.value("type").toString();
    if (type == "device") {
        const auto id = message.value("id").toObject();
        const auto key = antPlusKeyForId(id);
        auto it = std::find_if(m_antPlusDevices.begin(), m_antPlusDevices.end(), [&key](const QJsonObject &item) {
            return antPlusKeyForId(item.value("id").toObject()) == key;
        });
        if (it == m_antPlusDevices.end()) m_antPlusDevices.append(message);
        else *it = message;
        emit antPlusDevicesChanged(antPlusDeviceNames());
        setStatus("ANT+ found: " + message.value("name").toString());
    } else if (type == "telemetry") {
        if (!m_activeAntPlusKey.isEmpty() && !m_antPlusConnected) {
            m_antPlusConnected = true;
            emit sensorStateChanged();
        }
        const auto data = message.value("data").toObject();
        if (!data.value("power").isNull()) {
            m_antPlusTelemetry.powerWatts = data.value("power").toDouble();
            m_antPlusTelemetry.powerAvailable = true;
        }
        if (!data.value("cadence").isNull()) {
            m_antPlusTelemetry.cadenceRpm = data.value("cadence").toInt();
            m_antPlusTelemetry.cadenceAvailable = true;
        }
        if (!data.value("heartRate").isNull()) {
            m_antPlusTelemetry.heartRateBpm = data.value("heartRate").toInt();
            m_antPlusTelemetry.heartRateAvailable = true;
        }
        publishTelemetry();
    } else if (type == "status" || type == "error") {
        const QString text = message.value("text").toString();
        if (type == "error" && text.contains("USB dongle", Qt::CaseInsensitive)) {
            if (m_antPlusSupported) {
                m_antPlusSupported = false;
                emit sensorStateChanged();
            }
        }
        if (!m_activeAntPlusKey.isEmpty() && text.contains("connected", Qt::CaseInsensitive)) {
            m_antPlusConnected = true;
            emit sensorStateChanged();
        }
        setStatus(text);
    }
}
