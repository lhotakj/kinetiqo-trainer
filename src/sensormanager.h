#pragma once

#include "workoutengine.h"

#include <QObject>
#include <QBluetoothDeviceInfo>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothAddress>
#include <QBluetoothUuid>
#include <QLowEnergyController>
#include <QLowEnergyService>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QProcess>
#include <QJsonObject>

struct DiscoveredSensor {
    QString displayName;
    QString identifier;
    QString protocol;
    int index = -1;
    int signalBars = 4;
    bool connected = false;
    bool connecting = false;
};

enum class ProtocolState {
    Unsupported,
    Disabled,
    Active
};

class SensorManager : public QObject {
    Q_OBJECT
public:
    explicit SensorManager(QObject *parent = nullptr);
    ~SensorManager() override;

    QStringList discoveredDeviceNames() const;
    QList<DiscoveredSensor> discoveredSensors(const QString &roleKey = QString()) const;
    bool isDiscovering() const;
    void startDiscovery();
    void stopDiscovery();
    bool connectDevice(int index);
    void disconnectSensor(const QString &protocol, int index);
    bool hasConnectedRole(const QString &roleKey) const;
    void disconnectAllBluetooth();
    void disconnectAll();

    ProtocolState bluetoothState() const;
    ProtocolState antPlusState() const;
    bool isBluetoothSupported() const;
    bool isAntPlusSupported() const;
    bool isBluetoothEnabled() const;
    bool isAntPlusEnabled() const;
    void setBluetoothEnabled(bool enabled);
    void setAntPlusEnabled(bool enabled);
    void refreshProtocolSupport();

    QString statusText() const;
    QStringList antPlusDeviceNames() const;
    bool antPlusNetworkKeyConfigured() const;
    bool isAntPlusRunning() const;
    void configureAntPlusNetworkKey(const QString &key);
    void startAntPlusDiscovery();
    bool connectAntPlusDevice(int index);
    void stopAntPlus();

signals:
    void devicesChanged(const QStringList &devices);
    void statusChanged(const QString &status);
    void telemetryChanged(const WorkoutTelemetry &telemetry);
    void antPlusDevicesChanged(const QStringList &devices);
    void sensorStateChanged();

private:
    struct Peer {
        QBluetoothDeviceInfo info;
        QPointer<QLowEnergyController> controller;
        QHash<QBluetoothUuid, QPointer<QLowEnergyService>> services;
        bool trainer = false;
        bool powerSensor = false;
        bool cadenceSensor = false;
        bool heartRateSensor = false;
        bool connectingRequested = false;
        bool telemetryLogged = false;
        QList<QBluetoothUuid> pendingServices;
        quint16 lastCrankRevolutions = 0;
        quint16 lastCrankEventTime = 0;
        bool haveCrankSample = false;
        qint64 lastCrankMotionMs = 0;
        qint64 lastLivePowerLogMs = 0;
    };

    void connectPeer(const QBluetoothDeviceInfo &info);
    void discoverServices(Peer *peer);
    void subscribeService(Peer *peer, const QBluetoothUuid &uuid);
    void updateCrankCadence(Peer *peer, quint16 revolutions, quint16 eventTime);
    void reconcileDisconnectedTelemetry();
    bool hasPendingConnection() const;
    void parseIndoorBikeData(Peer *peer, const QByteArray &data);
    void parseCyclingPowerMeasurement(Peer *peer, const QByteArray &data);
    void parseCscMeasurement(Peer *peer, const QByteArray &data);
    void parseHeartRate(Peer *peer, const QByteArray &data);
    void publishTelemetry();
    void clearAntPlusTelemetry();
    void setStatus(const QString &status);
    void handleAntPlusOutput();
    void handleAntPlusMessage(const QJsonObject &message);

    QBluetoothDeviceDiscoveryAgent *m_discovery = nullptr;
    QList<QBluetoothDeviceInfo> m_devices;
    QList<Peer *> m_peers;
    WorkoutTelemetry m_telemetry;
    WorkoutTelemetry m_antPlusTelemetry;
    QString m_status = QStringLiteral("No sensors connected");
    QProcess *m_antPlusProcess = nullptr;
    QProcess *m_antPlusProbe = nullptr;
    QList<QJsonObject> m_antPlusDevices;
    QByteArray m_antPlusBuffer;
    QString m_activeAntPlusKey;
    bool m_antPlusConnected = false;
    bool m_bluetoothSupported = true;
    bool m_antPlusSupported = false;
    bool m_bluetoothEnabled = true;
    bool m_antPlusEnabled = true;
};
