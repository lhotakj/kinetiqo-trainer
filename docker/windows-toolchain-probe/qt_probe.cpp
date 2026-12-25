#include <QApplication>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QFile>
#include <QRhiWidget>
#include <QTextToSpeech>
#include <rhi/qrhi.h>

class ProbeWidget : public QRhiWidget {
    Q_OBJECT
public:
    explicit ProbeWidget(QWidget *parent = nullptr) : QRhiWidget(parent) {}
protected:
    void initialize(QRhiCommandBuffer *) override {}
    void render(QRhiCommandBuffer *) override {}
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    ProbeWidget w;
    QBluetoothDeviceDiscoveryAgent bt;
    QTextToSpeech tts;
    const bool hasShaders = QFile::exists(QStringLiteral(":/shaders/probe.vert.qsb")) &&
                            QFile::exists(QStringLiteral(":/shaders/probe.frag.qsb"));
    Q_UNUSED(w);
    Q_UNUSED(bt);
    Q_UNUSED(tts);
    return hasShaders ? 0 : 1;
}

#include "qt_probe.moc"
