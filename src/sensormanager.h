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
    void disconnectAll();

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
        quint16 lastCrankRevolutions = 0;
        quint16 lastCrankEventTime = 0;
        bool haveCrankSample = false;
    };

    void connectPeer(const QBluetoothDeviceInfo &info);
    void discoverServices(Peer *peer);
    void subscribeService(Peer *peer, const QBluetoothUuid &uuid);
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
    QList<QJsonObject> m_antPlusDevices;
    QByteArray m_antPlusBuffer;
    QString m_activeAntPlusKey;
    bool m_antPlusConnected = false;
};
