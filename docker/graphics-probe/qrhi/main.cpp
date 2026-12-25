#include <QApplication>
#include <QFile>
#include <QRhiWidget>
#include <rhi/qrhi.h>

class ProbeRhiWidget : public QRhiWidget {
    Q_OBJECT
public:
    explicit ProbeRhiWidget(QWidget *parent = nullptr) : QRhiWidget(parent) {}
protected:
    void initialize(QRhiCommandBuffer *) override {}
    void render(QRhiCommandBuffer *) override {}
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    ProbeRhiWidget w;
    Q_UNUSED(w);
    const bool ok = QFile::exists(QStringLiteral(":/shaders/probe.vert.qsb")) &&
                    QFile::exists(QStringLiteral(":/shaders/probe.frag.qsb"));
    return ok ? 0 : 1;
}

#include "main.moc"
