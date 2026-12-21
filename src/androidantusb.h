#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QString>
#include <cstdint>
#include <memory>

class QThread;

class AndroidAntUsb final : public QObject {
    Q_OBJECT
public:
    explicit AndroidAntUsb(QObject *parent = nullptr);
    ~AndroidAntUsb() override;

    static QJsonArray listAdapters();
    static bool hasPermission(const QString &target);
    static void requestPermission(const QString &target);

    bool isRunning() const;
    void start(const QString &adapterTarget, const QByteArray &networkKey);
    void stop();

    void connectDevice(uint16_t deviceNumber, uint8_t deviceType, uint8_t transmissionType);
    void disconnectDevice(uint16_t deviceNumber, uint8_t deviceType, uint8_t transmissionType);
    void disconnectAll();
    void setTargetPower(int watts);

signals:
    void messageReceived(const QJsonObject &message);
    void finished(int exitCode);
    void usbPermissionResult(bool granted, const QString &deviceName);

private:
    class Worker;
    QThread *m_thread = nullptr;
    Worker *m_worker = nullptr;
};
