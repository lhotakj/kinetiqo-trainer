#include "sensormanager.h"

#include <QBluetoothLocalDevice>
#include <QDebug>
#include <QMetaType>
#include <QtEndian>
#include <algorithm>

namespace {
const QBluetoothUuid ftmsService(QStringLiteral("00001826-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid indoorBikeData(QStringLiteral("00002ad2-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cscService(QStringLiteral("00001816-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cscMeasurement(QStringLiteral("00002a5b-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid heartRateService(QStringLiteral("0000180d-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid heartRateMeasurement(QStringLiteral("00002a37-0000-1000-8000-00805f9b34fb"));
const QBluetoothUuid cccdUuid(QStringLiteral("00002902-0000-1000-8000-00805f9b34fb"));

quint16 readU16(const QByteArray &data, qsizetype offset)
{
    return qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(data.constData() + offset));
}
}

SensorManager::SensorManager(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<WorkoutTelemetry>();
    m_discovery = new QBluetoothDeviceDiscoveryAgent(this);
    m_discovery->setLowEnergyDiscoveryTimeout(10000);
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this,
            [this](const QBluetoothDeviceInfo &info) {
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
                info.serviceUuids().contains(cscService) ||
                info.serviceUuids().contains(heartRateService);
            if (!nameLooksRelevant && !advertisesRelevantService) return;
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
            [this](QBluetoothDeviceDiscoveryAgent::Error) {
        setStatus("Bluetooth discovery error: " + m_discovery->errorString());
    });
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

void SensorManager::startDiscovery()
{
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
            setStatus("Already connecting/connected: " + info.name());
            return;
        }

    auto *peer = new Peer;
    peer->info = info;
    m_peers.append(peer);
    auto *controller = QLowEnergyController::createCentral(info, this);
    peer->controller = controller;
    connect(controller, &QLowEnergyController::connected, this, [this, peer, controller] {
        setStatus("Connected to " + peer->info.name() + " — discovering sensor services…");
        controller->discoverServices();
    });
    connect(controller, &QLowEnergyController::disconnected, this, [this, peer, controller] {
        const QString deviceName = peer->info.name();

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
        publishTelemetry();
    });
    connect(controller, &QLowEnergyController::serviceDiscovered, this,
            [this, peer](const QBluetoothUuid &uuid) { subscribeService(peer, uuid); });
    connect(controller, &QLowEnergyController::discoveryFinished, this, [this, peer] {
        QStringList roles;
        if (peer->trainer) roles << "trainer/power";
        if (peer->cadenceSensor) roles << "cadence";
        if (peer->heartRateSensor) roles << "heart rate";
        setStatus(peer->info.name() + ": " +
                  (roles.isEmpty() ? QStringLiteral("no supported cycling services found") : roles.join(", ")));
    });
    connect(controller, &QLowEnergyController::errorOccurred, this,
            [this, peer](QLowEnergyController::Error) {
        setStatus("Connection error for " + peer->info.name() + ": " + peer->controller->errorString());
    });
    setStatus("Connecting to " + info.name() + "…");
    controller->connectToDevice();
}

void SensorManager::subscribeService(Peer *peer, const QBluetoothUuid &uuid)
{
    if (uuid != ftmsService && uuid != cscService && uuid != heartRateService) return;
    auto *service = peer->controller->createServiceObject(uuid, this);
    if (!service) return;
    peer->services.insert(uuid, service);
    connect(service, &QLowEnergyService::stateChanged, this, [this, peer, uuid, service](QLowEnergyService::ServiceState state) {
        if (state != QLowEnergyService::ServiceDiscovered) return;
        QBluetoothUuid characteristicUuid;
        if (uuid == ftmsService) {
            peer->trainer = true;
            characteristicUuid = indoorBikeData;
        } else if (uuid == cscService) {
            peer->cadenceSensor = true;
            characteristicUuid = cscMeasurement;
        } else {
            peer->heartRateSensor = true;
            characteristicUuid = heartRateMeasurement;
        }
        const auto characteristic = service->characteristic(characteristicUuid);
        if (!characteristic.isValid()) return;
        connect(service, &QLowEnergyService::characteristicChanged, this,
                [this, peer, characteristicUuid](const QLowEnergyCharacteristic &changed, const QByteArray &value) {
            if (changed.uuid() == indoorBikeData) parseIndoorBikeData(peer, value);
            else if (changed.uuid() == cscMeasurement) parseCscMeasurement(peer, value);
            else if (changed.uuid() == heartRateMeasurement) parseHeartRate(peer, value);
        });
        const auto descriptor = characteristic.descriptor(cccdUuid);
        if (descriptor.isValid()) service->writeDescriptor(descriptor, QByteArray::fromHex("0100"));
        setStatus("Subscribed to " + peer->info.name() + " sensor data");
    });
    connect(service, &QLowEnergyService::errorOccurred, this,
            [this, peer](QLowEnergyService::ServiceError) {
        setStatus("Sensor service error on " + peer->info.name());
    });
    service->discoverDetails();
}

void SensorManager::parseIndoorBikeData(Peer *, const QByteArray &data)
{
    if (data.size() < 2) return;
    const quint16 flags = readU16(data, 0);
    qsizetype offset = 2;
    if (!(flags & 0x0001)) offset += 2; // Instantaneous speed is present unless More Data is set.
    if (flags & 0x0002) offset += 2;    // Average speed.
    if (flags & 0x0004) {
        if (offset + 2 > data.size()) return;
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
        if (peer->haveCrankSample) {
            const quint16 revDelta = static_cast<quint16>(revolutions - peer->lastCrankRevolutions);
            const quint16 timeDelta = static_cast<quint16>(eventTime - peer->lastCrankEventTime);
            if (timeDelta > 0) {
                m_telemetry.cadenceRpm = qRound((static_cast<double>(revDelta) * 60.0 * 1024.0) / timeDelta);
                m_telemetry.cadenceAvailable = true;
            }
        }
        peer->lastCrankRevolutions = revolutions;
        peer->lastCrankEventTime = eventTime;
        peer->haveCrankSample = true;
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

void SensorManager::disconnectAll()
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
    setStatus("No sensors connected");
}

void SensorManager::publishTelemetry()
{
    emit telemetryChanged(m_telemetry);
}

void SensorManager::setStatus(const QString &status)
{
    m_status = status;
    emit statusChanged(m_status);
}

QString SensorManager::statusText() const { return m_status; }
