#include <QApplication>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QTextToSpeech>
#include <QWidget>

class ProbeWidget : public QWidget {
    Q_OBJECT
public:
    explicit ProbeWidget(QWidget *parent = nullptr) : QWidget(parent) {}
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    ProbeWidget w;
    QBluetoothDeviceDiscoveryAgent bt;
    QTextToSpeech tts;
    Q_UNUSED(w);
    Q_UNUSED(bt);
    Q_UNUSED(tts);
    return 0;
}

#include "qt_probe.moc"
