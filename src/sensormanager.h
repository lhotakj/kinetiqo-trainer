#pragma once

#include "workoutengine.h"

#include <QBluetoothAddress>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothDeviceInfo>
#include <QBluetoothLocalDevice>
#include <QBluetoothUuid>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QLowEnergyController>
#include <QLowEnergyService>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QTimer>

class AndroidAntUsb;

struct DiscoveredSensor {
    QString displayName;
    QString identifier;
    QString protocol;
    QString id;
    int index = -1;
    int signalBars = 4;
    bool connected = false;
    bool connecting = false;
    bool liveAdvertisement = true;
    bool pairedInOs = false;
};

struct HardwareAdapter {
    QString protocol;
    QString name;
    QString identifier;
    QString statusText;
    QString target;
    bool available = false;
    bool active = false;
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
    void startDiscovery(bool rescan = false);
    void stopDiscovery();
    void setSensorPickerOpen(bool open);
    bool connectDevice(int index);
    bool connectSensor(const QString &protocol, const QString &id, const QString &preferredRole = QString());
    void disconnectSensor(const QString &protocol, int index);
    void disconnectSensorById(const QString &protocol, const QString &id);
    bool hasConnectedRole(const QString &roleKey) const;
    bool hasDedicatedPowerMeterAndTrainer() const {
        return hasConnectedRole(QStringLiteral("power")) && hasConnectedRole(QStringLiteral("trainer"));
    }
    // One human-readable line per BLE peer / ANT+ session (debug console).
    QStringList connectedDeviceDetails() const;
    bool isConnectingRole(const QString &roleKey) const;
    QString roleStateHint(const QString &roleKey) const;
    void clearRememberedRole(const QString &roleKey);
    void resetAutoConnectHistory(bool preserveUserDisconnects = false);
    void startBackgroundAutoConnect();
    bool hasPendingBleReconnect() const;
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
    QString antPlusUnsupportedReason() const;
    QList<HardwareAdapter> hardwareAdapters() const;
    QStringList antPlusDeviceNames() const;
    bool antPlusNetworkKeyConfigured() const;
    bool isAntPlusRunning() const;
    void configureAntPlusNetworkKey(const QString &key);
    void startAntPlusDiscovery(bool restartIfRunning = false);
    bool connectAntPlusDevice(int index);
    void stopAntPlus();
    // Set an ERG target in watts for connected Bluetooth FTMS / ANT+ FE-C trainers. Negative stops control.
    void setTrainerTargetPower(int watts);
    // Set a manual resistance level (0-100%) for connected trainers when ERG is disabled or in FreeRide.
    void setTrainerResistanceLevel(int percent);
    // Set signed road gradient (-20..+25%) using FTMS simulation or ANT+ FE-C page 51.
    void setTrainerSimulationGrade(double gradePercent);

signals:
    void devicesChanged(const QStringList &devices);
    void statusChanged(const QString &status);
    void telemetryChanged(const WorkoutTelemetry &telemetry);
    void rrIntervalsReceived(const QList<double> &intervals);
    void antPlusDevicesChanged(const QStringList &devices);
    void sensorStateChanged();

private:
    friend class RrRecordingTest;

    struct BleDeviceEntry {
        QBluetoothDeviceInfo info;
        qint64 lastSeenMs = 0;
        bool liveAdvertisement = false;
        QBluetoothLocalDevice::Pairing pairingStatus = QBluetoothLocalDevice::Unpaired;
    };

    struct Peer {
        enum class Phase {
            WaitingForScanStop,
            Connecting,
            DiscoveringServices,
            Subscribing,
            Connected,
            Closing
        };

        QBluetoothDeviceInfo info;
        QPointer<QLowEnergyController> controller;
        QHash<QBluetoothUuid, QPointer<QLowEnergyService>> services;
        Phase phase = Phase::WaitingForScanStop;
        QBluetoothLocalDevice::Pairing pairingStatus = QBluetoothLocalDevice::Unpaired;
        bool liveAdvertisement = false;
        bool hadConnected = false;
        bool userInitiatedDisconnect = false;
        bool trainer = false;
        bool powerSensor = false;
        bool cadenceSensor = false;
        bool heartRateSensor = false;
        bool telemetryLogged = false;
        QLowEnergyCharacteristic ftmsControlPoint;
        bool ftmsControlGranted = false;
        bool ftmsControlRequestSent = false;
        int ftmsTargetPowerWatts = -1;
        int ftmsLastWrittenTargetPowerWatts = -2;
        bool ftmsResistanceMode = false;
        bool ftmsSimulationMode = false;
        int ftmsTargetResistancePercent = 30;
        double ftmsTargetGradePercent = 0.0;
        bool ftmsLastWrittenResistanceMode = false;
        bool ftmsLastWrittenSimulationMode = false;
        int ftmsLastWrittenResistancePercent = -2;
        double ftmsLastWrittenGradePercent = 999.0;
        qint64 ftmsLastCommandAtMs = 0;
        QString preferredRole;
        QList<QBluetoothUuid> pendingServices;
        QPointer<QTimer> handshakeTimer;
        quint16 lastCrankRevolutions = 0;
        quint16 lastCrankEventTime = 0;
        bool haveCrankSample = false;
        qint64 lastCrankMotionMs = 0;
        qint64 lastLivePowerLogMs = 0;
    };

    struct ReconnectState {
        QString protocol;
        QString id;
        QString displayName;
        QString preferredRole;
        QBluetoothDeviceInfo bleInfo;
        int attempts = 0;
        qint64 waitingSinceMs = 0;
        qint64 nextAttemptEarliestMs = 0;
        bool sawFreshAdvertisement = false;
        QPointer<QTimer> timer;
    };

    struct AntPlusSession {
        QString key;
        QString preferredRole;
        bool connected = false;
        bool powerAvailable = false;
        double powerWatts = 0.0;
        bool speedAvailable = false;
        double speedKmh = 0.0;
        bool cadenceAvailable = false;
        int cadenceRpm = 0;
        bool heartRateAvailable = false;
        int heartRateBpm = 0;
    };

    void upsertBleDevice(const QBluetoothDeviceInfo &info, bool isUpdate);
    void connectPeer(const QBluetoothDeviceInfo &info, const QString &preferredRole = QString(), bool isRetry = false);
    void beginConnectToDevice(Peer *peer);
    void subscribeNextService(Peer *peer);
    void cleanupPeer(Peer *peer, const QString &reason, bool allowRetry);
    void scheduleDiscoveryResume(int delayMs);
    void resumeDiscoveryIfWanted();
    bool hasImminentReconnect(int windowMs) const;
    bool hasMissingRememberedBleRole() const;
    bool shouldContinueBleDiscovery() const;
    void launchBleReconnect(const QString &key);
    void tryAutoConnectRemembered(bool allowCachedPaired = false);
    void scheduleReconnect(const QString &protocol, const QString &id, const QString &displayName,
                           const QString &preferredRole, const QBluetoothDeviceInfo &bleInfo = QBluetoothDeviceInfo());
    void cancelReconnect(const QString &protocol, const QString &id);
    void cancelAllReconnects();
    void saveRememberedRoles(const Peer *peer);
    void saveRememberedAntPlusRoles(const QString &antKey);
    bool peerMatchesRole(const Peer *peer, const QString &roleKey) const;
    void updateCrankCadence(Peer *peer, quint16 revolutions, quint16 eventTime);
    void reconcileDisconnectedTelemetry();
    bool hasPendingConnection() const;
    void parseIndoorBikeData(Peer *peer, const QByteArray &data);
    void writeFtmsTargetPower(Peer *peer);
    void handleFtmsControlPointResponse(Peer *peer, const QByteArray &data);
    void parseCyclingPowerMeasurement(Peer *peer, const QByteArray &data);
    void parseCscMeasurement(Peer *peer, const QByteArray &data);
    void parseHeartRate(Peer *peer, const QByteArray &data);
    void publishTelemetry();
    void reconcileAntPlusTelemetry();
    void clearAntPlusTelemetry();
    bool hasAnyConnectedAntPlus() const;
    bool antPlusKeyMatchesRole(const QString &antKey, const QString &roleKey) const;
    QString antPlusDisplayNameForKey(const QString &antKey) const;
    void setStatus(const QString &status);
    void handleAntPlusOutput();
    void handleAntPlusErrorOutput();
    void handleAntPlusMessage(const QJsonObject &message);
    bool sendAntPlusConnect(const QString &antKey, const QString &preferredRole = QString());

    QBluetoothDeviceDiscoveryAgent *m_discovery = nullptr;
    QTimer *m_discoveryRestartTimer = nullptr;
    QTimer *m_cachedAutoConnectTimer = nullptr;
    QTimer *m_bleKeepaliveTimer = nullptr;
    QList<BleDeviceEntry> m_bleDevices;
    QList<Peer *> m_peers;
    QHash<QString, ReconnectState> m_reconnects;
    QHash<QString, QString> m_roleHints;
    QSet<QString> m_autoConnectTriedIds;
    QSet<QString> m_userDisconnectedIds;
    WorkoutTelemetry m_telemetry;
    WorkoutTelemetry m_antPlusTelemetry;
    QString m_status = QStringLiteral("No sensors connected");
    QProcess *m_antPlusProcess = nullptr;
    QProcess *m_antPlusProbe = nullptr;
    QList<QJsonObject> m_antPlusDevices;
    QList<HardwareAdapter> m_antPlusAdapters;
    QByteArray m_antPlusBuffer;
    QByteArray m_antPlusErrBuffer;
    QHash<QString, AntPlusSession> m_antPlusSessions;
    QString m_activeAntPlusAdapterTarget;
    QString m_antPlusUnsupportedReason;
    bool m_discoveryWanted = false;
#ifdef Q_OS_ANDROID
    bool m_blePermissionRequestPending = false;
    bool m_antUsbPermissionPending = false;
    AndroidAntUsb *m_androidAnt = nullptr;
#endif
    bool m_pickerOpen = false;
    bool m_idleSetupScanPending = false;
    bool m_bluetoothSupported = true;
    bool m_antPlusSupported = false;
    bool m_bluetoothEnabled = true;
    bool m_antPlusEnabled = true;
    bool m_backgroundAntAutoConnectPending = false;
    int m_lastAntPlusTargetPowerWatts = -2;
    int m_lastAntPlusResistancePercent = -2;
    int m_lastAntPlusSimulationGradeHundredths = 99999;
    qint64 m_lastAntPlusTargetPowerAtMs = 0;
};
