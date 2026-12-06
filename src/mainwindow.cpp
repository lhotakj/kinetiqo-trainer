#include "mainwindow.h"
#include "zwoimporter.h"
#include <QAbstractItemView>
#include <QComboBox>
#include <QColor>
#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <QPaintEvent>
#include <QRadialGradient>
#include <QShowEvent>
#include <QHideEvent>
#include <QtMath>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <QIcon>
#include <QPixmap>
#include <QStackedWidget>
#include <QTimer>
#include <QVariant>
#include <QFrame>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QListWidget>
#include <QSettings>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionSpinBox>
#include <QFont>
#include <QApplication>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QScrollArea>
#include <QGroupBox>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <QSet>

static QString clockText(int seconds)
{
    seconds=qMax(0,seconds);
    return QString("%1:%2").arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0'));
}

static QPixmap kinetiqoLogo(int size)
{
    QPixmap logo(":/branding/kinetiqo-logo.png");
    if (logo.isNull()) return {};
    return logo.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

static QPixmap tintedIconPixmap(const QString &resourcePath, const QSize &size, const QColor &tint = QColor())
{
    QPixmap source(resourcePath);
    if (source.isNull()) return {};
    QPixmap scaled = source.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!tint.isValid()) return scaled;

    QPixmap colored(scaled.size());
    colored.fill(Qt::transparent);
    QPainter painter(&colored);
    painter.drawPixmap(0, 0, scaled);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(colored.rect(), tint);
    return colored;
}

class SignalBarsWidget final : public QWidget {
public:
    explicit SignalBarsWidget(int bars = 4, int targetHeight = 18, QWidget *parent = nullptr)
        : QWidget(parent), m_bars(qBound(0, bars, 4))
    {
        const int h = qMax(16, targetHeight);
        const int w = qMax(24, qRound(h * 1.45));
        setFixedSize(w, h);
        setAttribute(Qt::WA_TranslucentBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal ratios[4] = {0.35, 0.55, 0.78, 1.0};
        const qreal step = width() / 4.0;
        const qreal barWidth = qMax(3.0, step * 0.55);
        const qreal radius = barWidth / 2.0;
        for (int i = 0; i < 4; ++i) {
            const qreal h = qMax(4.0, height() * ratios[i]);
            const qreal x = i * step + (step - barWidth) / 2.0;
            const QRectF bar(x, height() - h, barWidth, h);
            painter.setPen(Qt::NoPen);
            painter.setBrush(i < m_bars ? QColor("#eab308") : QColor("#333333"));
            painter.drawRoundedRect(bar, radius, radius);
        }
    }

private:
    int m_bars = 4;
};

class AmbientDialog : public QDialog {
public:
    explicit AmbientDialog(QWidget *parent = nullptr)
        : QDialog(parent), m_buffer(kOutW, kOutH, QImage::Format_RGB32)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        for (int x = 0; x < kOutW; ++x) {
            const float u = (static_cast<float>(x) / static_cast<float>(kOutW - 1)) * (kGridW - 1);
            const int i = qMin(static_cast<int>(u), kGridW - 2);
            m_x0[x] = i;
            m_fx[x] = u - static_cast<float>(i);
        }
        for (int y = 0; y < kOutH; ++y) {
            const float v = (static_cast<float>(y) / static_cast<float>(kOutH - 1)) * (kGridH - 1);
            const int j = qMin(static_cast<int>(v), kGridH - 2);
            m_y0[y] = j;
            m_fy[y] = v - static_cast<float>(j);
        }
        m_timer.setInterval(75); // ~13 FPS calm drift with negligible CPU load
        connect(&m_timer, &QTimer::timeout, this, [this] {
            m_phase += 0.009;
            m_colorPhase += 0.0012;
            if (m_colorPhase >= 1000.0) m_colorPhase -= 1000.0;
            renderFrame();
            update();
        });
        renderFrame();
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QDialog::showEvent(event);
        renderFrame();
        m_timer.start();
    }

    void hideEvent(QHideEvent *event) override
    {
        m_timer.stop();
        QDialog::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(rect(), m_buffer);
    }

private:
    static constexpr int kGridW = 96;
    static constexpr int kGridH = 54;
    static constexpr int kOutW = 960;
    static constexpr int kOutH = 540;

    void renderFrame()
    {
        struct BlobSpec {
            float cxBase, cyBase, ax, ay, fx, fy, phaseOffset, invRx2, invRy2;
            float baseHue, hueSpeed, saturation, lightness, intensity;
        };
        const BlobSpec blobs[5] = {
            {0.25f, 0.30f, 0.24f, 0.20f, 0.65f, 0.45f, 0.0f, 1.45f, 1.70f, 0.60f, 0.90f, 0.80f, 0.36f, 15.0f},
            {0.76f, 0.34f, 0.22f, 0.24f, 0.50f, 0.75f, 1.7f, 1.55f, 1.55f, 0.74f, 1.15f, 0.76f, 0.34f, 13.5f},
            {0.52f, 0.72f, 0.26f, 0.18f, 0.42f, 0.62f, 3.1f, 1.35f, 1.75f, 0.50f, 0.80f, 0.78f, 0.32f, 14.0f},
            {0.22f, 0.76f, 0.20f, 0.18f, 0.58f, 0.48f, 4.5f, 1.60f, 1.65f, 0.88f, 1.05f, 0.72f, 0.32f, 11.0f},
            {0.72f, 0.76f, 0.22f, 0.20f, 0.48f, 0.55f, 5.4f, 1.50f, 1.60f, 0.40f, 0.95f, 0.74f, 0.30f, 12.0f}
        };

        struct ActiveBlob {
            float cx, cy, invRx2, invRy2, r, g, b;
        } active[5];
        for (int k = 0; k < 5; ++k) {
            const auto &b = blobs[k];
            const float hue = std::fmod(b.baseHue + static_cast<float>(m_colorPhase) * b.hueSpeed, 1.0f);
            const QColor c = QColor::fromHslF(hue, b.saturation, b.lightness);
            active[k].cx = b.cxBase + b.ax * std::sin(static_cast<float>(m_phase) * b.fx + b.phaseOffset);
            active[k].cy = b.cyBase + b.ay * std::cos(static_cast<float>(m_phase) * b.fy + b.phaseOffset);
            active[k].invRx2 = b.invRx2;
            active[k].invRy2 = b.invRy2;
            active[k].r = static_cast<float>(c.redF()) * b.intensity;
            active[k].g = static_cast<float>(c.greenF()) * b.intensity;
            active[k].b = static_cast<float>(c.blueF()) * b.intensity;
        }

        for (int gy = 0; gy < kGridH; ++gy) {
            const float ny = static_cast<float>(gy) / static_cast<float>(kGridH - 1);
            for (int gx = 0; gx < kGridW; ++gx) {
                const float nx = static_cast<float>(gx) / static_cast<float>(kGridW - 1);
                float rSum = 0.0f;
                float gSum = 0.0f;
                float bSum = 0.0f;
                for (const auto &ab : active) {
                    const float dx = nx - ab.cx;
                    const float dy = ny - ab.cy;
                    const float d2 = dx * dx * ab.invRx2 + dy * dy * ab.invRy2;
                    if (d2 < 1.0f) {
                        const float t = 1.0f - d2;
                        const float w = t * t * t; // C2-smooth cubic falloff
                        rSum += ab.r * w;
                        gSum += ab.g * w;
                        bSum += ab.b * w;
                    }
                }
                const int idx = gy * kGridW + gx;
                m_gridR[idx] = rSum;
                m_gridG[idx] = gSum;
                m_gridB[idx] = bSum;
            }
        }

        static constexpr float kBayer4[4][4] = {
            { 0.5f / 16.0f,  8.5f / 16.0f,  2.5f / 16.0f, 10.5f / 16.0f},
            {12.5f / 16.0f,  4.5f / 16.0f, 14.5f / 16.0f,  6.5f / 16.0f},
            { 3.5f / 16.0f, 11.5f / 16.0f,  1.5f / 16.0f,  9.5f / 16.0f},
            {15.5f / 16.0f,  7.5f / 16.0f, 13.5f / 16.0f,  5.5f / 16.0f}
        };

        for (int y = 0; y < kOutH; ++y) {
            const int y0 = m_y0[y];
            const float fy = m_fy[y];
            const float invFy = 1.0f - fy;
            const int row0 = y0 * kGridW;
            const int row1 = (y0 + 1) * kGridW;
            const float *bayerRow = kBayer4[y & 3];
            auto *dst = reinterpret_cast<QRgb *>(m_buffer.scanLine(y));

            for (int x = 0; x < kOutW; ++x) {
                const int x0 = m_x0[x];
                const float fx = m_fx[x];
                const float invFx = 1.0f - fx;
                const float w00 = invFx * invFy;
                const float w10 = fx * invFy;
                const float w01 = invFx * fy;
                const float w11 = fx * fy;

                const int i00 = row0 + x0;
                const int i10 = i00 + 1;
                const int i01 = row1 + x0;
                const int i11 = i01 + 1;

                const float dither = bayerRow[x & 3];
                const int r = qBound(0, static_cast<int>(m_gridR[i00] * w00 + m_gridR[i10] * w10 + m_gridR[i01] * w01 + m_gridR[i11] * w11 + dither), 255);
                const int g = qBound(0, static_cast<int>(m_gridG[i00] * w00 + m_gridG[i10] * w10 + m_gridG[i01] * w01 + m_gridG[i11] * w11 + dither), 255);
                const int b = qBound(0, static_cast<int>(m_gridB[i00] * w00 + m_gridB[i10] * w10 + m_gridB[i01] * w01 + m_gridB[i11] * w11 + dither), 255);
                dst[x] = qRgb(r, g, b);
            }
        }
    }

    QImage m_buffer;
    QTimer m_timer;
    qreal m_phase = 0.0;
    qreal m_colorPhase = 0.0;
    std::array<float, kGridW * kGridH> m_gridR{};
    std::array<float, kGridW * kGridH> m_gridG{};
    std::array<float, kGridW * kGridH> m_gridB{};
    std::array<int, kOutW> m_x0{};
    std::array<float, kOutW> m_fx{};
    std::array<int, kOutH> m_y0{};
    std::array<float, kOutH> m_fy{};
};

class ShimmerLabel final : public QWidget {
public:
    explicit ShimmerLabel(const QString &text, int pixelSize, QWidget *parent = nullptr)
        : QWidget(parent), m_text(text)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        // Keep an explicit QFont so MainWindow's global QSS ("font-size: 13pt") cannot shrink it.
        m_font.setFamily(QStringLiteral("Arial"));
        m_font.setPixelSize(pixelSize);
        m_font.setWeight(QFont::Bold);

        m_timer.setParent(this);
        m_timer.setInterval(85);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (m_text.isEmpty()) return;
            for (int step = 0; step < m_text.size(); ++step) {
                m_activeIndex = (m_activeIndex + 1) % m_text.size();
                if (!m_text.at(m_activeIndex).isSpace()) break;
            }
            update();
        });
        m_timer.start();
    }

    QSize sizeHint() const override
    {
        const QFontMetricsF fm(m_font);
        return QSize(qCeil(fm.horizontalAdvance(m_text)) + 24, qCeil(fm.height()) + 24);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        painter.setFont(m_font);

        const QFontMetricsF fm(m_font);
        const qreal totalW = fm.horizontalAdvance(m_text);
        const qreal startX = (width() - totalW) * 0.5;
        const qreal baselineY = (height() + fm.ascent() - fm.descent()) * 0.5;

        for (int i = 0; i < m_text.size(); ++i) {
            const QChar ch = m_text.at(i);
            if (ch.isSpace()) continue;
            const qreal charX = startX + fm.horizontalAdvance(m_text.left(i));
            const int dist = qAbs(i - m_activeIndex);
            if (dist == 0) {
                painter.setPen(QColor("#ffffff"));
            } else if (dist == 1) {
                painter.setPen(QColor("#d0dae8"));
            } else {
                painter.setPen(QColor("#8f9bb0"));
            }
            painter.drawText(QPointF(charX, baselineY), QString(ch));
        }
    }

private:
    QString m_text;
    QFont m_font;
    QTimer m_timer;
    int m_activeIndex = 0;
};

class WorkoutProfileWidget final : public QWidget {
public:
    explicit WorkoutProfileWidget(QWidget *parent=nullptr):QWidget(parent){setMinimumHeight(230);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    void setWorkout(const Workout &workout,int ftp){m_workout=workout;m_ftp=ftp;update();}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#191e26"));
        const QRectF area=QRectF(rect()).adjusted(28,18,-18,-28);
        p.setPen(QPen(QColor("#303a49"),1));
        for(int i=0;i<4;++i){qreal y=area.bottom()-i*area.height()/3.0;p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));}
        p.setPen(QColor("#9aa6b5"));p.setFont(QFont("Sans Serif",9));
        p.drawText(QRectF(0,area.top()-12,26,18),Qt::AlignRight|Qt::AlignVCenter,"500");
        p.drawText(QRectF(0,area.bottom()-10,26,18),Qt::AlignRight|Qt::AlignVCenter,"0");
        if(m_workout.intervals.isEmpty())return;
        int total=0;for(const auto &v:m_workout.intervals)total+=qMax(1,v.durationSeconds);
        qreal x=area.left();const qreal gap=3;
        const QColor colors[] = {QColor("#344155"),QColor("#24495a"),QColor("#24483d"),QColor("#5a4827"),QColor("#59392f"),QColor("#343d60")};
        for(int i=0;i<m_workout.intervals.size();++i){
            const auto &v=m_workout.intervals.at(i);
            qreal w=area.width()*qMax(1,v.durationSeconds)/qMax(1,total);
            qreal fraction=qMax(v.startPowerFraction,v.endPowerFraction);
            qreal h=area.height()*qBound(0.06,fraction,1.0);
            QRectF bar(x,area.bottom()-h,qMax(2.0,w-gap),h);
            p.setPen(Qt::NoPen);p.setBrush(colors[i%6]);p.drawRoundedRect(bar,5,5);
            if(w>35){p.setPen(QColor("#d2dbe8"));p.setFont(QFont("Sans Serif",8,QFont::DemiBold));p.drawText(QRectF(x,area.bottom()+5,w,16),Qt::AlignHCenter,QString::number(qRound(v.endPowerFraction*m_ftp))+" W");}
            x+=w;
        }
    }
private:
    Workout m_workout;
    int m_ftp=200;
};

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    connect(&m_engine,&WorkoutEngine::updated,this,&MainWindow::updateExecution);
    connect(&m_sensors,&SensorManager::telemetryChanged,&m_engine,&WorkoutEngine::setTelemetry);
    connect(&m_sensors,&SensorManager::telemetryChanged,this,&MainWindow::updateSensorReadouts);
    connect(&m_sensors,&SensorManager::devicesChanged,this,[this](const QStringList &devices){m_sensorDevices->clear();m_sensorDevices->addItems(devices);});
    connect(&m_sensors,&SensorManager::statusChanged,this,[this](const QString &status){m_sensorStatus->setText(status);});
    connect(&m_sensors, &SensorManager::antPlusDevicesChanged, this, [this](const QStringList &devices) {
        const int selected = m_antPlusDevices->currentIndex();
        m_antPlusDevices->clear();
        m_antPlusDevices->addItems(devices);
        if (selected >= 0 && selected < devices.size()) m_antPlusDevices->setCurrentIndex(selected);
    });
    connect(&m_engine,&WorkoutEngine::finished,this,[this]{
        m_startPauseButton->setText("Workout complete");m_startPauseButton->setEnabled(false);
        QMessageBox::information(this,"Workout complete","Workout finished.");
    });
    buildUi();refreshWorkouts();
}
void MainWindow::buildUi()
{
    setWindowTitle("Kinetiqo Trainer");
    setMinimumSize(1024, 720);
    if (const auto logo = kinetiqoLogo(128); !logo.isNull()) setWindowIcon(QIcon(logo));

    setStyleSheet(R"(
        QMainWindow, QWidget {
            background: #101318;
            color: #e6eaf0;
            font-family: Arial, "Segoe UI", sans-serif;
            font-size: 13pt;
        }
        QFrame#surfaceCard, QFrame#metricCard {
            background: #191e26;
            border: 1px solid #2b3340;
            border-radius: 16px;
        }
        QLabel { color: #e6eaf0; }
        QLabel#mutedLabel { color: #9aa6b5; }
        QLabel#eyebrow { color: #a6b1c0; font-size: 9pt; font-weight: 700; }
        QPushButton {
            background: #252c37; color: #e6eaf0;
            border: 1px solid #394454; border-radius: 10px;
            padding: 9px 14px; font-weight: 600;
        }
        QPushButton:hover { background: #303a49; border-color: #53647a; }
        QPushButton:pressed { background: #202733; }
        QPushButton:disabled { color: #687485; background: #1b2028; }
        QPushButton#primaryButton {
            background: #4169e1; color: #ffffff; border: 1px solid #5278ed;
            padding: 11px 18px;
        }
        QPushButton#primaryButton:hover { background: #5278ed; }
        QPushButton#flatButton { background: transparent; border: 0; color: #c4cedb; text-align: left; }
        QPushButton#flatButton:hover { background: #252c37; }
        QComboBox {
            background: #202733; color: #f1f5f9;
            border: 1px solid #465366; border-radius: 9px;
            padding: 8px 10px; min-height: 20px;
        }
        QComboBox:hover { border-color: #71839b; }
        QComboBox QAbstractItemView {
            background: #202733; color: #f1f5f9;
            border: 1px solid #465366; selection-background-color: #3456a8;
            selection-color: #ffffff; outline: 0;
        }
        QComboBox QAbstractItemView::item { min-height: 28px; padding: 5px 8px; }
        QTableWidget {
            background: #171c24; alternate-background-color: #1d2430;
            color: #e6eaf0; border: 1px solid #2b3340; border-radius: 14px;
            gridline-color: transparent; selection-background-color: #304777;
            selection-color: #ffffff; outline: 0;
        }
        QTableWidget::item { padding: 10px 12px; border: 0; border-bottom: 1px solid #29313d; }
        QHeaderView::section {
            background: #202733; color: #aeb9c8; border: 0;
            border-bottom: 1px solid #303a49; padding: 12px;
            font-size: 9pt; font-weight: 700;
        }
        QStatusBar { background: #151a21; color: #9aa6b5; border-top: 1px solid #2b3340; }
        QToolTip { background: #252c37; color: #f1f5f9; border: 1px solid #465366; }
    )");;

    m_pages = new QStackedWidget(this);
    // The library is the application landing page: reuse the same animated ambient
    // surface as Device setup rather than introducing a second visual system.
    auto *library = new AmbientDialog(m_pages);
    library->setWindowFlags(Qt::Widget);
    library->setStyleSheet(R"(
        QWidget { background: transparent; }
        QFrame#metricCard { background: rgba(16,16,16,195); border: 1px solid rgba(255,255,255,38); border-radius: 22px; }
        QTableWidget { background: rgba(12,14,18,185); alternate-background-color: rgba(255,255,255,12); color:#f3f6fc; border:1px solid rgba(255,255,255,38); border-radius:22px; gridline-color:transparent; selection-background-color:rgba(80,130,220,110); }
        QHeaderView::section { background:rgba(255,255,255,14); color:#d5deeb; border:0; padding:16px; font-size:15px; font-weight:700; }
        QTableWidget::item { padding:14px 16px; border:0; border-bottom:1px solid rgba(255,255,255,22); }
    )");
    auto *layout = new QVBoxLayout(library);
    layout->setContentsMargins(42, 24, 42, 24);
    layout->setSpacing(16);

    // Brand header
    auto *header = new QHBoxLayout();
    header->setSpacing(12);
    auto *logoLabel = new QLabel(library);
    logoLabel->setFixedSize(72, 72);
    const auto logo = kinetiqoLogo(72);
    if (!logo.isNull()) logoLabel->setPixmap(logo);
    header->addWidget(logoLabel);

    auto *brand = new QVBoxLayout();
    brand->setSpacing(1);
    auto *brandTitle = new QLabel("Kinetiqo Trainer", library);
    brandTitle->setStyleSheet("font-size:54px;font-weight:800;color:#ffffff;background:transparent;");
    auto *brandSubtitle = new QLabel("YOUR INDOOR CYCLING WORKSPACE", library);
    brandSubtitle->setStyleSheet("font-size:18px;font-weight:700;letter-spacing:3px;color:rgba(235,242,255,190);background:transparent;");
    brandSubtitle->setObjectName("mutedLabel");
    brand->addWidget(brandTitle);
    brand->addWidget(brandSubtitle);
    header->addLayout(brand);
    header->addStretch();

    auto makeHeaderAction = [this, library, header](const QString &glyph, const QString &tip, const std::function<void()> &action) {
        auto *button = new QPushButton(library);
        if (glyph.startsWith(QStringLiteral(":/"))) {
            button->setIcon(QIcon(glyph));
            button->setIconSize(QSize(54, 54));
        } else {
            button->setText(glyph);
        }
        button->setToolTip(tip);
        button->setFixedSize(82, 82);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::NoFocus);
        button->setStyleSheet("QPushButton{font-family:Arial;font-size:30px;font-weight:600;background:rgba(16,16,16,150);color:#ffffff;border:1px solid rgba(255,255,255,48);border-radius:24px;padding:2px;} QPushButton:hover{background:rgba(255,255,255,24);border:1px solid rgba(255,255,255,150);}");
        connect(button, &QPushButton::clicked, this, action);
        header->addWidget(button);
    };
    makeHeaderAction(":/icons/user.png", "User profile", [this] { openProfile(); });
    makeHeaderAction(":/icons/settings.png", "Device setup", [this] { openDeviceSetup(); });
    layout->addLayout(header);

    // Hidden compatibility models are retained for SensorManager's existing discovery signals.
    m_sensorStatus = new QLabel(m_sensors.statusText(), library);
    m_sensorDevices = new QComboBox(library);
    m_antPlusDevices = new QComboBox(library);
    m_sensorStatus->hide();
    m_sensorDevices->hide();
    m_antPlusDevices->hide();

    auto *deviceHint = new QLabel("Sensors are managed from Device setup  ·  automatic reconnect is enabled for remembered devices", library);
    deviceHint->setObjectName("mutedLabel");
    deviceHint->setStyleSheet("font-size:13pt;color:#8f9caf;padding:5px 2px;");
    layout->addWidget(deviceHint);

    // Live sensor values remain visible in the library, not only during workouts.
    auto *readouts = new QHBoxLayout();
    readouts->setSpacing(10);
    auto addReadout = [&](const QString &caption, const QString &symbol, const QString &accent, QLabel **value) {
        auto *card = new QFrame(library);
        card->setObjectName("metricCard");
        auto *row = new QHBoxLayout(card);
        row->setContentsMargins(14, 9, 14, 9);
        row->setSpacing(10);
        auto *glyph = new QLabel(symbol, card);
        glyph->setStyleSheet(QString("font-size:30px;font-weight:800;color:%1;background:transparent;").arg(accent));
        auto *column = new QVBoxLayout();
        column->setSpacing(1);
        auto *label = new QLabel(caption, card);
        label->setObjectName("eyebrow");
        *value = new QLabel("—", card);
        (*value)->setStyleSheet("font-size:30px;font-weight:800;color:#ffffff;background:transparent;");
        column->addWidget(label);
        column->addWidget(*value);
        row->addWidget(glyph);
        row->addLayout(column, 1);
        readouts->addWidget(card, 1);
    };
    addReadout("HEART RATE", "♥", "#ff647c", &m_libraryHeartRate);
    addReadout("POWER", "⚡", "#f5bd4f", &m_libraryPower);
    addReadout("CADENCE", "↻", "#62c7a5", &m_libraryCadence);
    layout->addLayout(readouts);

    // Library actions
    auto *section = new QHBoxLayout();
    auto *sectionText = new QVBoxLayout();
    sectionText->setSpacing(2);
    auto *sectionTitle = new QLabel("Your workouts", library);
    sectionTitle->setStyleSheet("font-size:38px;font-weight:800;color:#ffffff;background:transparent;");
    auto *sectionSubtitle = new QLabel("Choose a session or import a Zwift workout file.", library);
    sectionSubtitle->setStyleSheet("font-size:18px;color:rgba(235,242,255,190);background:transparent;");
    sectionSubtitle->setObjectName("mutedLabel");
    sectionText->addWidget(sectionTitle);
    sectionText->addWidget(sectionSubtitle);
    section->addLayout(sectionText);
    section->addStretch();

    layout->addLayout(section);

    m_workoutTable = new QTableWidget(0, 3, library);
    m_workoutTable->setHorizontalHeaderLabels({"Workout", "Duration", "Intervals"});
    m_workoutTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_workoutTable->verticalHeader()->hide();
    m_workoutTable->setAlternatingRowColors(true);
    m_workoutTable->setShowGrid(false);
    m_workoutTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_workoutTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_workoutTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_workoutTable->setMinimumHeight(280);
    m_workoutTable->setStyleSheet("QTableWidget{background:rgba(12,14,18,185);alternate-background-color:rgba(255,255,255,12);color:#f3f6fc;border:1px solid rgba(255,255,255,38);border-radius:22px;gridline-color:transparent;selection-background-color:rgba(80,130,220,110);selection-color:#ffffff;} QTableWidget::item{padding:14px 16px;border:0;border-bottom:1px solid rgba(255,255,255,22);} QHeaderView::section{background:rgba(255,255,255,14);color:#d5deeb;border:0;padding:16px;font-size:15px;font-weight:700;}");
    connect(m_workoutTable, &QTableWidget::cellDoubleClicked, this, [this](int, int) {
        openSelectedWorkout();
    });
    layout->addWidget(m_workoutTable, 1);

    auto *footer = new QHBoxLayout();
    m_statusLabel = new QLabel(library);
    m_statusLabel->setObjectName("mutedLabel");
    footer->addWidget(m_statusLabel);
    footer->addStretch();
    auto makeLibraryAction = [library, footer](const QString &iconPath, const QString &tip, const std::function<void()> &action, bool primary = false) {
        auto *button = new QPushButton(library);
        button->setIcon(QIcon(iconPath));
        button->setIconSize(QSize(52, 52));
        button->setFixedSize(82, 82);
        button->setToolTip(tip);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::NoFocus);
        button->setStyleSheet(primary
            ? "QPushButton{background:rgba(65,105,225,205);border:1px solid rgba(170,195,255,180);border-radius:24px;} QPushButton:hover{background:rgba(82,120,237,235);}"
            : "QPushButton{background:rgba(16,16,16,150);border:1px solid rgba(255,255,255,48);border-radius:24px;} QPushButton:hover{background:rgba(255,255,255,24);border:1px solid rgba(255,255,255,150);}");
        QObject::connect(button, &QPushButton::clicked, button, action);
        footer->addWidget(button);
    };
    makeLibraryAction(":/icons/reload.png", "Refresh workout library", [this] { refreshWorkouts(); });
    makeLibraryAction(":/icons/add.png", "Import a ZWO workout", [this] { importZwo(); });
    makeLibraryAction(":/icons/ok.png", "Open selected workout", [this] { openSelectedWorkout(); }, true);
    layout->addLayout(footer);
    m_pages->addWidget(library);

    // Workout execution
    auto *execution = new QWidget(m_pages);
    execution->setStyleSheet("background:#101318;");
    auto *root = new QHBoxLayout(execution);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(18);

    auto *sidebar = new QFrame(execution);
    sidebar->setObjectName("surfaceCard");
    sidebar->setFixedWidth(286);
    auto *side = new QVBoxLayout(sidebar);
    side->setContentsMargins(18, 18, 18, 18);
    side->setSpacing(12);
    auto *back = new QPushButton("←  Workout library", sidebar);
    back->setObjectName("flatButton");
    connect(back, &QPushButton::clicked, this, &MainWindow::showLibrary);
    side->addWidget(back);

    auto *sideTitle = new QLabel("WORKOUT PLAN", sidebar);
    sideTitle->setObjectName("eyebrow");
    side->addWidget(sideTitle);
    m_intervalTable = new QTableWidget(0, 2, sidebar);
    m_intervalTable->setHorizontalHeaderLabels({"Interval", "Time"});
    m_intervalTable->horizontalHeader()->hide();
    m_intervalTable->verticalHeader()->hide();
    m_intervalTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_intervalTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_intervalTable->setShowGrid(false);
    m_intervalTable->setFocusPolicy(Qt::NoFocus);
    m_intervalTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_intervalTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_intervalTable->setStyleSheet(
        "QTableWidget{background:transparent;border:0;border-radius:0;}"
        "QTableWidget::item{border:0;padding:8px 6px;font-size:9pt;font-weight:600;}"
    );
    side->addWidget(m_intervalTable, 1);

    m_executionFtpLabel = new QLabel(QString("Your FTP   %1 W").arg(m_repository.ftp()), sidebar);
    m_executionFtpLabel->setStyleSheet("font-size:11pt;font-weight:700;color:#d6deea;padding-top:10px;");
    side->addWidget(m_executionFtpLabel);
    root->addWidget(sidebar);

    auto *main = new QWidget(execution);
    auto *body = new QVBoxLayout(main);
    body->setContentsMargins(8, 8, 8, 8);
    body->setSpacing(14);

    auto *top = new QHBoxLayout();
    auto *titleBox = new QVBoxLayout();
    titleBox->setSpacing(3);
    m_intervalName = new QLabel("Workout", main);
    m_intervalName->setStyleSheet("font-size:25px;font-weight:800;color:#f1f5f9;");
    titleBox->addWidget(m_intervalName);
    m_totalCountdown = new QLabel("IF —     TSS —     Duration —", main);
    m_totalCountdown->setObjectName("mutedLabel");
    titleBox->addWidget(m_totalCountdown);
    top->addLayout(titleBox);
    top->addStretch();
    auto *sensorBadge = new QLabel("WORKOUT SESSION", main);
    sensorBadge->setStyleSheet(
        "background:#25385e;color:#a9c2ff;border-radius:12px;"
        "padding:9px 12px;font-size:9pt;font-weight:800;"
    );
    top->addWidget(sensorBadge);
    auto addExecutionAction = [this, main, top](const QString &glyph, const QString &tip, const std::function<void()> &action) {
        auto *button = new QPushButton(glyph, main);
        button->setToolTip(tip);
        button->setFixedSize(54,54);
        button->setStyleSheet("QPushButton{font-family:Arial;font-size:26px;background:#171c24;color:#e8f0ff;border:1px solid #354153;border-radius:16px;padding:2px;} QPushButton:hover{border:1px solid #65d8ff;color:#65d8ff;}");
        connect(button,&QPushButton::clicked,this,action);
        top->addWidget(button);
    };
    addExecutionAction("●","User profile",[this]{openProfile();});
    addExecutionAction("⌘","Device setup",[this]{openDeviceSetup();});
    addExecutionAction("⏻","Quit Kinetiqo Trainer",[this]{confirmQuit();});
    body->addLayout(top);

    auto *chartCard = new QFrame(main);
    chartCard->setObjectName("surfaceCard");
    auto *chartLayout = new QVBoxLayout(chartCard);
    chartLayout->setContentsMargins(14, 12, 14, 12);
    m_workoutChart = new WorkoutProfileWidget(chartCard);
    chartLayout->addWidget(m_workoutChart);
    body->addWidget(chartCard, 1);

    auto *metrics = new QHBoxLayout();
    metrics->setSpacing(10);
    auto addMetric = [&](const QString &name, QLabel **value) {
        auto *card = new QFrame(main);
        card->setObjectName("metricCard");
        auto *box = new QVBoxLayout(card);
        box->setContentsMargins(14, 12, 14, 12);
        box->setSpacing(6);
        auto *label = new QLabel(name, card);
        label->setObjectName("eyebrow");
        *value = new QLabel("—", card);
        (*value)->setStyleSheet("font-size:30px;font-weight:800;color:#f1f5f9;");
        box->addWidget(label);
        box->addWidget(*value);
        metrics->addWidget(card, 1);
    };
    addMetric("INTERVAL LEFT", &m_intervalCountdown);
    addMetric("TARGET POWER", &m_targetPower);
    addMetric("POWER", &m_currentPower);
    addMetric("CADENCE", &m_cadence);
    addMetric("HEART RATE", &m_heartRate);
    body->addLayout(metrics);

    auto *controls = new QHBoxLayout();
    m_startPauseButton = new QPushButton("▶  Start workout", main);
    m_startPauseButton->setObjectName("primaryButton");
    m_startPauseButton->setStyleSheet(
        "QPushButton#primaryButton{font-size:11pt;padding:12px 22px;border-radius:12px;}"
    );
    connect(m_startPauseButton, &QPushButton::clicked, this, [this] {
        const auto snapshot = m_engine.snapshot();
        if (snapshot.state == WorkoutSnapshot::State::Running) {
            m_engine.pause();
            m_startPauseButton->setText("▶  Resume");
        } else if (snapshot.state == WorkoutSnapshot::State::Paused) {
            m_engine.resume();
            m_startPauseButton->setText("Ⅱ  Pause");
        } else {
            m_engine.start();
            m_startPauseButton->setText("Ⅱ  Pause");
        }
    });
    controls->addWidget(m_startPauseButton);
    auto *stop = new QPushButton("Stop", main);
    connect(stop, &QPushButton::clicked, this, [this] {
        m_engine.stop();
        m_startPauseButton->setText("▶  Start workout");
        m_startPauseButton->setEnabled(true);
    });
    controls->addWidget(stop);
    controls->addStretch();
    auto *status = new QLabel("Power targets are calculated from your configured FTP.", main);
    status->setObjectName("mutedLabel");
    controls->addWidget(status);
    body->addLayout(controls);

    root->addWidget(main, 1);
    m_pages->addWidget(execution);
    setCentralWidget(m_pages);
    statusBar()->showMessage("Workout data is stored locally on this device.");
}

static QColor heartRateZoneColor(int bpm)
{
    QSettings settings;
    const int maximum = qBound(100, settings.value("profile/maxHeartRate", 188).toInt(), 240);
    const QList<int> defaults{57, 60, 70, 80, 90, 100};
    const QVariantList stored = settings.value("profile/hrZonePercentages").toList();
    QList<int> bounds;
    for (int i = 0; i < 6; ++i)
        bounds.append(i < stored.size() ? stored.at(i).toInt() : defaults.at(i));
    const double percent = maximum > 0 ? 100.0 * bpm / maximum : 0.0;
    if (percent < bounds.at(1)) return QColor("#38a8ff"); // Zone 1 — blue
    if (percent < bounds.at(2)) return QColor("#35d07f"); // Zone 2 — green
    if (percent < bounds.at(3)) return QColor("#f2d34f"); // Zone 3 — yellow
    if (percent < bounds.at(4)) return QColor("#ff963b"); // Zone 4 — orange
    return QColor("#ff4f5e");                            // Zone 5 — red
}

void MainWindow::confirmQuit()
{
    // Exit confirmation follows the same immersive surface and safe zones as
    // Device setup; it is deliberately not a small desktop modal dialog.
    AmbientDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Exit Kinetiqo Trainer"));
    dialog.setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    dialog.setModal(true);
    const QScreen *screen = this->screen() ? this->screen() : QGuiApplication::primaryScreen();
    dialog.setGeometry(screen ? screen->geometry() : geometry());
    dialog.setStyleSheet("QLabel{color:#ffffff;background:transparent;}");
    auto *root = new QVBoxLayout(&dialog);
    root->setContentsMargins(42,24,42,24);
    root->addStretch(1);
    auto *panel = new QFrame(&dialog);
    panel->setObjectName(QStringLiteral("quitPanel"));
    panel->setStyleSheet("QFrame#quitPanel{background:rgba(16,16,16,205);border:1px solid rgba(255,255,255,55);border-radius:32px;}");
    panel->setMaximumWidth(900);
    auto *box = new QVBoxLayout(panel);
    box->setContentsMargins(64,56,64,56);
    box->setSpacing(32);
    auto *title = new QLabel(QStringLiteral("Ready to call it a day?"), panel);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet("font-size:48px;font-weight:800;color:#ffffff;background:transparent;");
    auto *subtitle = new QLabel(QStringLiteral("Your workout data is saved locally."), panel);
    subtitle->setAlignment(Qt::AlignCenter);
    subtitle->setStyleSheet("font-size:22px;color:rgba(235,242,255,190);background:transparent;");
    box->addWidget(title);
    box->addWidget(subtitle);
    auto *actions = new QHBoxLayout();
    actions->setSpacing(24);
    auto *yes = new QPushButton(QStringLiteral("⏻  Quit"), panel);
    auto *no = new QPushButton(QStringLiteral("←  Keep training"), panel);
    for (auto *button : {yes,no}) {
        button->setMinimumSize(260,100);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet("QPushButton{font-size:25px;font-weight:800;background:rgba(16,16,16,170);color:#ffffff;border:1px solid rgba(255,255,255,65);border-radius:24px;padding:18px;} QPushButton:hover{background:rgba(255,255,255,24);border:1px solid rgba(255,255,255,170);}");
    }
    yes->setStyleSheet(yes->styleSheet()+"QPushButton{color:#ff8794;}");
    no->setStyleSheet(no->styleSheet()+"QPushButton{color:#8ce5b5;}");
    actions->addWidget(yes);
    actions->addWidget(no);
    box->addLayout(actions);
    root->addWidget(panel,0,Qt::AlignHCenter);
    root->addStretch(1);
    connect(yes,&QPushButton::clicked,&dialog,&QDialog::accept);
    connect(no,&QPushButton::clicked,&dialog,&QDialog::reject);
    dialog.showFullScreen();
    dialog.exec();
    if (dialog.result()==QDialog::Accepted) QApplication::quit();
}

struct FullscreenMetrics {
    QRect screenGeom;
    int screenH = 1080;
    int screenW = 1920;
    int headerFontPx = 76;     // 7% of screen height
    int buttonIconSize = 76;   // 7% of screen height
    int regularTextPx = 54;    // 5% of screen height
    int topSafeHeight = 216;   // 20% of screen height
    int bottomSafeHeight = 216;// 20% of screen height
    int maxMiddleHeight = 648; // 60% of screen height
    int contentWidth = 1382;
};

static FullscreenMetrics computeFullscreenMetrics(QWidget *reference)
{
    QScreen *activeScreen = (reference && reference->screen()) ? reference->screen() : QGuiApplication::primaryScreen();
    FullscreenMetrics m;
    m.screenGeom = activeScreen ? activeScreen->geometry() : QRect(0, 0, 1920, 1080);
    m.screenH = qMax(480, m.screenGeom.height());
    m.screenW = qMax(800, m.screenGeom.width());
    m.headerFontPx = qMax(24, qRound(m.screenH * 0.07));
    m.buttonIconSize = m.headerFontPx;
    m.regularTextPx = qMax(18, qRound(m.screenH * 0.05));
    m.topSafeHeight = qRound(m.screenH * 0.20);
    m.bottomSafeHeight = qRound(m.screenH * 0.20);
    m.maxMiddleHeight = qMax(180, m.screenH - m.topSafeHeight - m.bottomSafeHeight);
    m.contentWidth = qMin(m.screenW - 84, qMax(640, qRound(m.screenW * 0.72)));
    return m;
}

static QPushButton *makeFullscreenIconButton(const QString &iconPath, int iconSize, const QString &tip, QWidget *parent)
{
    auto *btn = new QPushButton(parent);
    if (!iconPath.isEmpty()) btn->setIcon(QIcon(iconPath));
    btn->setIconSize(QSize(iconSize, iconSize));
    const int box = iconSize + 12;
    btn->setFixedSize(box, box);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFocusPolicy(Qt::NoFocus);
    btn->setAttribute(Qt::WA_AlwaysShowToolTips);
    btn->setToolTip(tip);
    btn->setStyleSheet(QString("QPushButton{background:transparent;border:0;padding:0;border-radius:%1px;} QPushButton:hover{background:rgba(255,255,255,0.12);}").arg(box / 2));
    return btn;
}

static void applyProtocolButtonState(QPushButton *btn, const QString &iconPath, int iconSize,
                                     ProtocolState state, const QString &protocolLabel,
                                     const QString &unsupportedHint)
{
    if (!btn) return;
    if (state == ProtocolState::Unsupported) {
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(iconSize, iconSize), QColor("#5a5a5a"))));
        btn->setGraphicsEffect(nullptr);
        btn->setCursor(Qt::ArrowCursor);
        btn->setToolTip(unsupportedHint);
    } else if (state == ProtocolState::Disabled) {
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(iconSize, iconSize), QColor("#ffffff"))));
        btn->setGraphicsEffect(nullptr);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(QString("%1 is disabled — click to enable and scan").arg(protocolLabel));
    } else {
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(iconSize, iconSize), QColor("#69ff94"))));
        auto *glow = new QGraphicsDropShadowEffect(btn);
        glow->setBlurRadius(28);
        glow->setOffset(0, 0);
        glow->setColor(QColor(105, 255, 148, 235));
        btn->setGraphicsEffect(glow);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(QString("%1 is active — click to disable and disconnect %1 sensors").arg(protocolLabel));
    }
}

class FullscreenAmbientPage final : public AmbientDialog {
public:
    FullscreenAmbientPage(QWidget *parent,
                          const QString &headerIconPath,
                          const QString &titleText,
                          const std::function<void()> &onBack = {})
        : AmbientDialog(parent), m_metrics(computeFullscreenMetrics(parent))
    {
        setWindowTitle(titleText);
        setModal(true);
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setGeometry(m_metrics.screenGeom);
        setStyleSheet(
            "QScrollArea{background:transparent;border:0;}"
            "QScrollArea > QWidget > QWidget{background:transparent;}"
            "QScrollBar:vertical{width:8px;background:rgba(255,255,255,15);border-radius:4px;}"
            "QScrollBar::handle:vertical{background:rgba(255,255,255,75);border-radius:4px;min-height:28px;}"
            "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}");

        auto *pbox = new QVBoxLayout(this);
        pbox->setContentsMargins(0, 0, 0, 0);
        pbox->setSpacing(0);

        // Top 20% safe zone: 7% header on the left, 7% back icon on the right.
        auto *topZone = new QWidget(this);
        topZone->setFixedHeight(m_metrics.topSafeHeight);
        topZone->setAttribute(Qt::WA_TranslucentBackground);
        topZone->setStyleSheet("background:transparent;");
        auto *topZoneLayout = new QVBoxLayout(topZone);
        topZoneLayout->setContentsMargins(42, 24, 42, 0);
        topZoneLayout->setSpacing(0);

        auto *topBar = new QHBoxLayout();
        topBar->setSpacing(18);
        auto *roleIcon = new QLabel(topZone);
        roleIcon->setFixedSize(m_metrics.headerFontPx, m_metrics.headerFontPx);
        roleIcon->setAlignment(Qt::AlignCenter);
        roleIcon->setStyleSheet("background:transparent;");
        roleIcon->setPixmap(tintedIconPixmap(headerIconPath, QSize(m_metrics.headerFontPx, m_metrics.headerFontPx)));
        auto *title = new QLabel(titleText, topZone);
        title->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;").arg(m_metrics.headerFontPx));
        topBar->addWidget(roleIcon);
        topBar->addWidget(title);
        topBar->addStretch(1);

        auto *leaveBtn = makeFullscreenIconButton(QStringLiteral(":/icons/left-arrow.png"), m_metrics.buttonIconSize, QStringLiteral("Back"), topZone);
        if (onBack) {
            QObject::connect(leaveBtn, &QPushButton::clicked, this, onBack);
        } else {
            QObject::connect(leaveBtn, &QPushButton::clicked, this, &QDialog::reject);
        }
        topBar->addWidget(leaveBtn);
        topZoneLayout->addLayout(topBar);
        topZoneLayout->addStretch(1);
        pbox->addWidget(topZone);

        // Middle 60% centered zone.
        m_middleZone = new QWidget(this);
        m_middleZone->setAttribute(Qt::WA_TranslucentBackground);
        m_middleZone->setStyleSheet("background:transparent;");
        m_middleLayout = new QVBoxLayout(m_middleZone);
        m_middleLayout->setContentsMargins(42, 0, 42, 0);
        m_middleLayout->setSpacing(0);
        m_middleLayout->addStretch(1);
        pbox->addWidget(m_middleZone, 1);

        // Bottom 20% safe zone.
        m_bottomZone = new QWidget(this);
        m_bottomZone->setFixedHeight(m_metrics.bottomSafeHeight);
        m_bottomZone->setAttribute(Qt::WA_TranslucentBackground);
        m_bottomZone->setStyleSheet("background:transparent;");
        auto *bottomZoneLayout = new QVBoxLayout(m_bottomZone);
        bottomZoneLayout->setContentsMargins(42, 0, 42, 24);
        bottomZoneLayout->setSpacing(0);
        bottomZoneLayout->addStretch(1);
        m_bottomBar = new QHBoxLayout();
        bottomZoneLayout->addLayout(m_bottomBar);
        pbox->addWidget(m_bottomZone);
    }

    const FullscreenMetrics &metrics() const { return m_metrics; }
    QWidget *middleZone() const { return m_middleZone; }
    QVBoxLayout *middleLayout() const { return m_middleLayout; }
    QWidget *bottomZone() const { return m_bottomZone; }
    QHBoxLayout *bottomBar() const { return m_bottomBar; }

    int execFullscreen()
    {
        showFullScreen();
        return exec();
    }

private:
    FullscreenMetrics m_metrics;
    QWidget *m_middleZone = nullptr;
    QVBoxLayout *m_middleLayout = nullptr;
    QWidget *m_bottomZone = nullptr;
    QHBoxLayout *m_bottomBar = nullptr;
};

class ProfileSpinBox final : public QSpinBox {
public:
    using QSpinBox::QSpinBox;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QSpinBox::paintEvent(event);
        QStyleOptionSpinBox opt;
        initStyleOption(&opt);
        const QRect upRect = style()->subControlRect(QStyle::CC_SpinBox, &opt, QStyle::SC_SpinBoxUp, this);
        const QRect downRect = style()->subControlRect(QStyle::CC_SpinBox, &opt, QStyle::SC_SpinBoxDown, this);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(isEnabled() ? QColor(242, 246, 255, 235) : QColor(140, 150, 165, 140));
        auto drawArrow = [&painter](const QRect &rect, bool pointUp) {
            if (!rect.isValid() || rect.width() < 8 || rect.height() < 6) return;
            const qreal cx = rect.center().x() + 0.5;
            const qreal cy = rect.center().y() + 0.5;
            const qreal halfW = qMin(4.5, rect.width() * 0.22);
            const qreal halfH = qMin(3.0, rect.height() * 0.24);
            QPolygonF triangle;
            if (pointUp) {
                triangle << QPointF(cx, cy - halfH)
                         << QPointF(cx + halfW, cy + halfH)
                         << QPointF(cx - halfW, cy + halfH);
            } else {
                triangle << QPointF(cx - halfW, cy - halfH)
                         << QPointF(cx + halfW, cy - halfH)
                         << QPointF(cx, cy + halfH);
            }
            painter.drawPolygon(triangle);
        };
        drawArrow(upRect, true);
        drawArrow(downRect, false);
    }
};

void MainWindow::openProfile()
{
    QSettings settings;
    FullscreenAmbientPage page(this, QStringLiteral(":/icons/user.png"), QStringLiteral("User profile"));
    const FullscreenMetrics &m = page.metrics();

    const int colGap = qMax(16, qRound(m.screenH * 0.020));
    const int cardHeight = m.maxMiddleHeight;
    const int cardRadius = qBound(24, qRound(cardHeight * 0.075), 44);
    const int cardPadX = qMax(22, qRound(m.screenH * 0.028));
    const int cardPadY = qMax(18, qRound(m.screenH * 0.022));
    const int sectionIconSize = qMax(26, qRound(m.regularTextPx * 0.68));
    const int sectionTitlePx = qMax(22, qRound(m.regularTextPx * 0.65));
    const int fieldLabelPx = qMax(17, qRound(m.screenH * 0.028));
    const int inputFontPx = qMax(17, qRound(m.screenH * 0.027));
    const int inputHeight = qBound(40, qRound((cardHeight - cardPadY * 2 - sectionTitlePx - 48) / 5.3), 66);
    const int inputRadius = qMax(10, qRound(inputHeight * 0.24));
    const int zoneRowH = qBound(40, qRound((cardHeight - cardPadY * 2 - sectionTitlePx - 44) / 6.2), 64);
    const int zoneRowRadius = qMax(10, qRound(zoneRowH * 0.22));
    const int zoneInputH = qMax(32, zoneRowH - 12);
    const int zoneInputRadius = qMax(8, qRound(zoneInputH * 0.24));
    const int statusFontPx = qMax(15, qRound(m.screenH * 0.025));

    auto *columnsHost = new QWidget(page.middleZone());
    columnsHost->setAttribute(Qt::WA_TranslucentBackground);
    columnsHost->setStyleSheet("background:transparent;");
    columnsHost->setFixedWidth(m.contentWidth);
    auto *columnsLayout = new QHBoxLayout(columnsHost);
    columnsLayout->setContentsMargins(0, 0, 0, 0);
    columnsLayout->setSpacing(colGap);

    const QString cardBoxStyle = QString(
        "QFrame#profileCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
        .arg(cardRadius);

    auto makeLineEditStyle = [inputRadius, inputFontPx](const QString &accentColor) {
        return QString(
            "QLineEdit{background:rgba(255,255,255,14);color:#ffffff;"
            "border:1px solid rgba(255,255,255,45);border-radius:%1px;"
            "padding:0 14px;font-size:%2px;font-weight:700;}"
            "QLineEdit:hover{background:rgba(255,255,255,22);border:2px solid %3;}"
            "QLineEdit:focus{background:rgba(255,255,255,26);border:2px solid %3;}")
            .arg(inputRadius).arg(inputFontPx).arg(accentColor);
    };
    auto makeSpinBoxStyle = [inputFontPx](const QString &accentColor, int heightPx, int radiusPx,
                                         int btnWidthPx, int leftPadPx, const QString &bgCss,
                                         const QString &borderCss, const QString &hoverBgCss) {
        const int halfBtnH = qMax(12, (heightPx - 2) / 2);
        return QString(
            "QSpinBox{background:%1;color:#ffffff;border:1px solid %2;border-radius:%3px;"
            "padding:0 %4px 0 %5px;font-size:%6px;font-weight:700;}"
            "QSpinBox:hover,QSpinBox:focus{background:%7;border:2px solid %8;}"
            "QSpinBox::up-button{subcontrol-origin:border;subcontrol-position:top right;"
            "top:1px;right:1px;width:%9px;height:%10px;background:rgba(255,255,255,12);"
            "border-left:1px solid rgba(255,255,255,26);border-top-right-radius:%3px;}"
            "QSpinBox::down-button{subcontrol-origin:border;subcontrol-position:bottom right;"
            "bottom:1px;right:1px;width:%9px;height:%10px;background:rgba(255,255,255,12);"
            "border-left:1px solid rgba(255,255,255,26);border-top:1px solid rgba(255,255,255,18);"
            "border-bottom-right-radius:%3px;}"
            "QSpinBox::up-button:hover,QSpinBox::down-button:hover{background:rgba(255,255,255,34);}"
            "QSpinBox::up-arrow,QSpinBox::down-arrow{image:none;width:0;height:0;}")
            .arg(bgCss, borderCss)
            .arg(radiusPx)
            .arg(btnWidthPx + 6)
            .arg(leftPadPx)
            .arg(inputFontPx)
            .arg(hoverBgCss, accentColor)
            .arg(btnWidthPx)
            .arg(halfBtnH);
    };

    // Left column: Athlete text and numeric fields.
    auto *athleteCard = new QFrame(columnsHost);
    athleteCard->setObjectName(QStringLiteral("profileCard"));
    athleteCard->setFixedHeight(cardHeight);
    athleteCard->setStyleSheet(cardBoxStyle);
    auto *athleteLayout = new QVBoxLayout(athleteCard);
    athleteLayout->setContentsMargins(cardPadX, cardPadY, cardPadX, cardPadY);
    athleteLayout->setSpacing(qMax(10, qRound(m.screenH * 0.014)));

    auto *athleteHeader = new QHBoxLayout();
    athleteHeader->setSpacing(12);
    auto *athleteIcon = new QLabel(athleteCard);
    athleteIcon->setFixedSize(sectionIconSize, sectionIconSize);
    athleteIcon->setAlignment(Qt::AlignCenter);
    athleteIcon->setStyleSheet("background:transparent;border:0;");
    athleteIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/user.png"), QSize(sectionIconSize, sectionIconSize)));
    auto *athleteTitle = new QLabel(QStringLiteral("Rider"), athleteCard);
    athleteTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    athleteHeader->addWidget(athleteIcon);
    athleteHeader->addWidget(athleteTitle, 1);
    athleteLayout->addLayout(athleteHeader);

    auto *name = new QLineEdit(settings.value("profile/name").toString(), athleteCard);
    name->setPlaceholderText(QStringLiteral("Your name"));
    auto *ftp = new ProfileSpinBox(athleteCard);
    ftp->setRange(50, 1000);
    ftp->setValue(m_repository.ftp());
    ftp->setSuffix(QStringLiteral(" W"));
    auto *height = new ProfileSpinBox(athleteCard);
    height->setRange(100, 230);
    height->setValue(settings.value("profile/heightCm", 182).toInt());
    height->setSuffix(QStringLiteral(" cm"));
    auto *weight = new ProfileSpinBox(athleteCard);
    weight->setRange(30, 250);
    weight->setValue(settings.value("profile/weightKg", 82).toInt());
    weight->setSuffix(QStringLiteral(" kg"));
    auto *maxHr = new ProfileSpinBox(athleteCard);
    maxHr->setRange(100, 240);
    maxHr->setValue(settings.value("profile/maxHeartRate", 188).toInt());
    maxHr->setSuffix(QStringLiteral(" bpm"));

    struct FieldRowSpec {
        QString label;
        QString icon;
        QString accent;
        QWidget *editor;
    };
    const QList<FieldRowSpec> fieldRows = {
        {QStringLiteral("Name"),       QStringLiteral(":/icons/name.png"),   QStringLiteral("#65d8ff"), name},
        {QStringLiteral("FTP"),        QStringLiteral(":/icons/power.png"),  QStringLiteral("#f5c451"), ftp},
        {QStringLiteral("Height"),     QStringLiteral(":/icons/height.png"), QStringLiteral("#65d8ff"), height},
        {QStringLiteral("Weight"),     QStringLiteral(":/icons/weight.png"), QStringLiteral("#7ee0aa"), weight},
        {QStringLiteral("Maximum HR"), QStringLiteral(":/icons/hr.png"),     QStringLiteral("#ff647c"), maxHr}
    };

    const int fieldIconSize = qMax(18, qRound(fieldLabelPx * 0.90));
    athleteLayout->addStretch(1);
    for (const auto &spec : fieldRows) {
        auto *rowLayout = new QHBoxLayout();
        rowLayout->setContentsMargins(4, 2, 0, 2);
        rowLayout->setSpacing(14);

        auto *iconLbl = new QLabel(athleteCard);
        iconLbl->setFixedSize(fieldIconSize, fieldIconSize);
        iconLbl->setAlignment(Qt::AlignCenter);
        iconLbl->setStyleSheet("background:transparent;border:0;");
        iconLbl->setPixmap(tintedIconPixmap(spec.icon, QSize(fieldIconSize, fieldIconSize)));

        auto *lbl = new QLabel(spec.label, athleteCard);
        lbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#dce5f2;background:transparent;border:0;").arg(fieldLabelPx));

        spec.editor->setFixedHeight(inputHeight);
        spec.editor->setMinimumWidth(qMax(170, qRound(m.contentWidth * 0.175)));
        spec.editor->setStyleSheet(spec.editor == name
            ? makeLineEditStyle(spec.accent)
            : makeSpinBoxStyle(spec.accent, inputHeight, inputRadius, 28, 14,
                               QStringLiteral("rgba(255,255,255,14)"),
                               QStringLiteral("rgba(255,255,255,45)"),
                               QStringLiteral("rgba(255,255,255,24)")));

        rowLayout->addWidget(iconLbl);
        rowLayout->addWidget(lbl, 1);
        rowLayout->addWidget(spec.editor);
        athleteLayout->addLayout(rowLayout);
    }
    athleteLayout->addStretch(1);

    // Right column: Color-coded Heart Rate Zones.
    auto *zonesCard = new QFrame(columnsHost);
    zonesCard->setObjectName(QStringLiteral("profileCard"));
    zonesCard->setFixedHeight(cardHeight);
    zonesCard->setStyleSheet(cardBoxStyle);
    auto *zonesLayout = new QVBoxLayout(zonesCard);
    zonesLayout->setContentsMargins(cardPadX, cardPadY, cardPadX, cardPadY);
    zonesLayout->setSpacing(qMax(8, qRound(m.screenH * 0.011)));

    auto *zonesHeader = new QHBoxLayout();
    zonesHeader->setSpacing(12);
    auto *zonesIcon = new QLabel(zonesCard);
    zonesIcon->setFixedSize(sectionIconSize, sectionIconSize);
    zonesIcon->setAlignment(Qt::AlignCenter);
    zonesIcon->setStyleSheet("background:transparent;border:0;");
    zonesIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/hr.png"), QSize(sectionIconSize, sectionIconSize), QColor("#ff647c")));
    auto *zonesTitle = new QLabel(QStringLiteral("Heart rate zones"), zonesCard);
    zonesTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    auto *maxHrBadge = new QLabel(zonesCard);
    maxHrBadge->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#ff8fa3;background:transparent;border:0;").arg(fieldLabelPx));
    zonesHeader->addWidget(zonesIcon);
    zonesHeader->addWidget(zonesTitle, 1);
    zonesHeader->addWidget(maxHrBadge);
    zonesLayout->addLayout(zonesHeader);

    struct ZoneRowMeta {
        QString label;
        QString tag;
        QColor color;
        int defaultPct;
    };
    const QList<ZoneRowMeta> zoneMetas = {
        {QStringLiteral("Zone 1 start"), QStringLiteral("Recovery"),  QColor("#38a8ff"), 57},
        {QStringLiteral("Zone 2 start"), QStringLiteral("Endurance"), QColor("#35d07f"), 60},
        {QStringLiteral("Zone 3 start"), QStringLiteral("Tempo"),     QColor("#f2d34f"), 70},
        {QStringLiteral("Zone 4 start"), QStringLiteral("Threshold"), QColor("#ff963b"), 80},
        {QStringLiteral("Zone 5 start"), QStringLiteral("VO2 Max"),   QColor("#ff4f5e"), 90},
        {QStringLiteral("Maximum HR"),   QStringLiteral("Ceiling"),   QColor("#e879f9"), 100}
    };

    const QVariantList saved = settings.value("profile/hrZonePercentages").toList();
    QList<QSpinBox *> percentages;
    QList<QLabel *> bpmLabels;
    const int tagFontPx = qMax(14, qRound(fieldLabelPx * 0.80));

    zonesLayout->addStretch(1);
    for (int row = 0; row < 6; ++row) {
        const auto &zm = zoneMetas.at(row);
        auto *zoneRow = new QFrame(zonesCard);
        zoneRow->setFixedHeight(zoneRowH);
        zoneRow->setStyleSheet(QString(
            "QFrame{background:rgba(%1,%2,%3,24);border:1px solid rgba(%1,%2,%3,88);border-radius:%4px;}"
            "QFrame:hover{background:rgba(%1,%2,%3,40);border:1px solid rgba(%1,%2,%3,195);}")
            .arg(zm.color.red()).arg(zm.color.green()).arg(zm.color.blue()).arg(zoneRowRadius));

        auto *zl = new QHBoxLayout(zoneRow);
        zl->setContentsMargins(12, 4, 14, 4);
        zl->setSpacing(12);

        auto *stripe = new QFrame(zoneRow);
        stripe->setFixedSize(6, qMax(18, zoneRowH - 16));
        stripe->setStyleSheet(QString("background:%1;border-radius:3px;border:0;").arg(zm.color.name()));

        auto *nameLbl = new QLabel(zm.label, zoneRow);
        nameLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#f3f6fc;background:transparent;border:0;").arg(fieldLabelPx));

        auto *tagLbl = new QLabel(zm.tag, zoneRow);
        tagLbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:%2;background:transparent;border:0;").arg(tagFontPx).arg(zm.color.name()));

        auto *percent = new ProfileSpinBox(zoneRow);
        percent->setRange(1, 100);
        percent->setSuffix(QStringLiteral(" %"));
        percent->setValue(row < saved.size() ? saved.at(row).toInt() : zm.defaultPct);
        percent->setFixedSize(qMax(112, qRound(m.contentWidth * 0.098)), zoneInputH);
        percent->setStyleSheet(makeSpinBoxStyle(
            zm.color.name(), zoneInputH, zoneInputRadius, 24, 10,
            QStringLiteral("rgba(12,15,20,190)"),
            QString("rgba(%1,%2,%3,115)").arg(zm.color.red()).arg(zm.color.green()).arg(zm.color.blue()),
            QStringLiteral("rgba(18,22,30,220)")));

        auto *bpmLbl = new QLabel(zoneRow);
        bpmLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        bpmLbl->setMinimumWidth(qMax(96, qRound(m.contentWidth * 0.088)));
        bpmLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;")
                                  .arg(fieldLabelPx).arg(zm.color.name()));

        zl->addWidget(stripe);
        zl->addWidget(nameLbl);
        zl->addWidget(tagLbl, 1);
        zl->addWidget(percent);
        zl->addWidget(bpmLbl);
        zonesLayout->addWidget(zoneRow);

        percentages.append(percent);
        bpmLabels.append(bpmLbl);
    }
    zonesLayout->addStretch(1);

    columnsLayout->addWidget(athleteCard, 9);
    columnsLayout->addWidget(zonesCard, 11);
    page.middleLayout()->addWidget(columnsHost, 0, Qt::AlignHCenter);
    page.middleLayout()->addStretch(1);

    auto *statusLabel = new QLabel(
        QStringLiteral("BPM values update live when maximum HR or a zone percentage changes."),
        page.bottomZone());
    statusLabel->setWordWrap(true);
    statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(statusFontPx));

    auto *cancelBtn = makeFullscreenIconButton(QStringLiteral(":/icons/cancel.png"), m.buttonIconSize, QStringLiteral("Cancel"), page.bottomZone());
    auto *saveBtn = makeFullscreenIconButton(QStringLiteral(":/icons/ok.png"), m.buttonIconSize, QStringLiteral("Save"), page.bottomZone());

    page.bottomBar()->setSpacing(18);
    page.bottomBar()->addWidget(statusLabel, 1);
    page.bottomBar()->addWidget(cancelBtn);
    page.bottomBar()->addWidget(saveBtn);

    auto isZonesValid = [&] {
        bool valid = percentages.last()->value() == 100;
        for (int i = 1; i < 6; ++i) {
            valid = valid && percentages.at(i)->value() > percentages.at(i - 1)->value();
        }
        return valid;
    };

    auto recalculate = [&] {
        maxHrBadge->setText(QString("Max %1 bpm").arg(maxHr->value()));
        for (int row = 0; row < 6; ++row) {
            const int pct = percentages.at(row)->value();
            const int bpm = qRound(maxHr->value() * pct / 100.0);
            bpmLabels.at(row)->setText(QString("%1 bpm").arg(bpm));
        }
        if (isZonesValid()) {
            statusLabel->setText(QStringLiteral("BPM values update live when maximum HR or a zone percentage changes."));
            statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(statusFontPx));
        } else {
            statusLabel->setText(QStringLiteral("Percentages must increase strictly from Zone 1 up to 100% Maximum HR."));
            statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#ff647c;background:transparent;").arg(statusFontPx));
        }
    };

    for (auto *percent : percentages) {
        connect(percent, qOverload<int>(&QSpinBox::valueChanged), &page, [&] { recalculate(); });
    }
    connect(maxHr, qOverload<int>(&QSpinBox::valueChanged), &page, [&] { recalculate(); });
    recalculate();

    connect(cancelBtn, &QPushButton::clicked, &page, &QDialog::reject);
    connect(saveBtn, &QPushButton::clicked, &page, [&] {
        if (!isZonesValid()) {
            QMessageBox::warning(&page, QStringLiteral("Invalid HR zones"),
                                 QStringLiteral("Percentages must increase from Zone 1 to 100% maximum HR."));
            return;
        }
        QString error;
        if (!m_repository.setFtp(ftp->value(), &error)) {
            QMessageBox::critical(&page, QStringLiteral("Could not save FTP"), error);
            return;
        }
        settings.setValue("profile/name", name->text().trimmed());
        settings.setValue("profile/heightCm", height->value());
        settings.setValue("profile/weightKg", weight->value());
        settings.setValue("profile/maxHeartRate", maxHr->value());
        QVariantList values;
        for (auto *percent : percentages) values.append(percent->value());
        settings.setValue("profile/hrZonePercentages", values);
        if (m_executionFtpLabel) m_executionFtpLabel->setText(QString("Your FTP   %1 W").arg(m_repository.ftp()));
        page.accept();
    });

    page.execFullscreen();
}

void MainWindow::openDeviceSetup()
{
    FullscreenAmbientPage dialog(this, QStringLiteral(":/icons/settings.png"), QStringLiteral("Device setup"),
                                 [&dialog] { dialog.accept(); });
    const FullscreenMetrics &m = dialog.metrics();

    const QString roles[] = {"Heart rate", "Cadence", "Power meter", "Trainer"};
    const QString roleIcons[] = {":/icons/hr.png", ":/icons/cadence.png", ":/icons/power.png", ":/icons/trainer.png"};
    const QString keys[] = {"heartRate", "cadence", "power", "trainer"};
    const QString accents[] = {"#ff647c", "#65d8ff", "#f5c451", "#7ee0aa"};

    const int gridSpacing = qMax(14, qRound(m.screenH * 0.018));
    const int cardHeight = qBound(144, (m.maxMiddleHeight - gridSpacing) / 2, qRound(m.screenH * 0.295));
    const int cardRadius = qRound(cardHeight * 0.20);
    const int cardPadX = qMax(36, qRound(m.screenH * 0.042));
    const int cardPadY = qMax(24, qRound(m.screenH * 0.026));
    const int cardIconSize = qMax(26, qRound(m.regularTextPx * 0.95));
    const int liveValuePx = qMax(36, qRound(m.screenH * 0.13));
    const int liveUnitPx = qMax(16, qRound(m.screenH * 0.042));
    const int disconnectedValuePx = qMax(18, qRound(m.screenH * 0.032));
    const int stateFontPx = qMax(18, qRound(m.screenH * 0.032));
    const int statusFontPx = qMax(18, qRound(m.screenH * 0.028));

    auto *gridHost = new QWidget(dialog.middleZone());
    gridHost->setAttribute(Qt::WA_TranslucentBackground);
    gridHost->setStyleSheet("background:transparent;");
    gridHost->setFixedWidth(m.contentWidth);
    auto *grid = new QGridLayout(gridHost);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(gridSpacing);

    QLabel *cardIconLabels[4]{};
    QLabel *valueLabels[4]{};
    QLabel *stateLabels[4]{};
    QPushButton *cards[4]{};

    auto cardStyle = [cardRadius](const QString &borderCss, const QString &hoverColor) {
        return QString(
            "QPushButton{background:rgba(16,16,16,195);border:%1;border-radius:%2px;padding:0;}"
            "QPushButton:hover{background:rgba(24,24,24,215);border:2px solid %3;}")
            .arg(borderCss).arg(cardRadius).arg(hoverColor);
    };

    for (int i = 0; i < 4; ++i) {
        auto *card = new QPushButton(gridHost);
        card->setFixedHeight(cardHeight);
        card->setCursor(Qt::PointingHandCursor);
        card->setFocusPolicy(Qt::NoFocus);
        card->setStyleSheet(cardStyle(QStringLiteral("1px solid rgba(255,255,255,38)"), accents[i]));

        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(cardPadX, cardPadY, cardPadX, cardPadY);
        cardLayout->setSpacing(10);

        auto *cardHeader = new QHBoxLayout();
        cardHeader->setContentsMargins(0, 0, 0, 0);
        cardHeader->setSpacing(16);
        auto *iconLabel = new QLabel(card);
        iconLabel->setFixedSize(cardIconSize, cardIconSize);
        iconLabel->setAlignment(Qt::AlignCenter);
        iconLabel->setStyleSheet("background:transparent;border:0;");
        iconLabel->setPixmap(tintedIconPixmap(roleIcons[i], QSize(cardIconSize, cardIconSize)));
        cardIconLabels[i] = iconLabel;
        auto *nameLabel = new QLabel(roles[i], card);
        nameLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        nameLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#f5f5f5;background:transparent;border:0;").arg(m.regularTextPx));
        cardHeader->addWidget(iconLabel, 0, Qt::AlignVCenter);
        cardHeader->addWidget(nameLabel, 1, Qt::AlignVCenter);

        auto *cardFooter = new QHBoxLayout();
        cardFooter->setContentsMargins(0, 0, 0, 0);
        cardFooter->setSpacing(16);

        auto *leftInfo = new QVBoxLayout();
        leftInfo->setContentsMargins(0, 0, 0, 0);
        leftInfo->setSpacing(4);
        leftInfo->addStretch(1);
        stateLabels[i] = new QLabel("Not connected\nTap to choose a device", card);
        stateLabels[i]->setAlignment(Qt::AlignLeft | Qt::AlignBottom);
        stateLabels[i]->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;border:0;").arg(stateFontPx));
        leftInfo->addWidget(stateLabels[i]);

        valueLabels[i] = new QLabel(card);
        valueLabels[i]->setTextFormat(Qt::RichText);
        valueLabels[i]->setAlignment(Qt::AlignRight | Qt::AlignBottom);
        valueLabels[i]->setStyleSheet("background:transparent;border:0;");
        valueLabels[i]->setText(QString("<span style='font-size:%1px;font-weight:700;color:#5f6b7d;'>—</span>").arg(disconnectedValuePx));

        cardFooter->addLayout(leftInfo, 1);
        cardFooter->addWidget(valueLabels[i], 0, Qt::AlignRight | Qt::AlignBottom);

        cardLayout->addLayout(cardHeader);
        cardLayout->addStretch(1);
        cardLayout->addLayout(cardFooter);

        grid->addWidget(card, i / 2, i % 2);
        cards[i] = card;
    }
    dialog.middleLayout()->addWidget(gridHost, 0, Qt::AlignHCenter);
    dialog.middleLayout()->addStretch(1);

    auto *status = new QLabel("Remembered sensors will be reconnected automatically when found.", dialog.bottomZone());
    status->setWordWrap(true);
    status->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(statusFontPx));
    auto *cancel = new QPushButton("Cancel connection", dialog.bottomZone());
    cancel->setStyleSheet("QPushButton{background:rgba(28,28,28,210);color:#f3f6fc;border:1px solid rgba(255,255,255,50);border-radius:14px;padding:10px 18px;font-weight:700;} QPushButton:hover{border-color:#ff647c;}");
    cancel->hide();

    auto *btBtn = makeFullscreenIconButton(QStringLiteral(":/icons/bluetooth.png"), m.buttonIconSize, QString(), dialog.bottomZone());
    auto *antBtn = makeFullscreenIconButton(QStringLiteral(":/icons/ant.png"), m.buttonIconSize, QString(), dialog.bottomZone());
    auto *adaptersBtn = makeFullscreenIconButton(QStringLiteral(":/icons/settings.png"), m.buttonIconSize, QStringLiteral("Show Bluetooth & ANT+ adapters"), dialog.bottomZone());
    auto *helpBtn = new QPushButton(QStringLiteral("?"), dialog.bottomZone());
    {
        const int box = m.buttonIconSize + 12;
        const int glyphPx = qMax(20, qRound(m.buttonIconSize * 0.58));
        helpBtn->setFixedSize(box, box);
        helpBtn->setCursor(Qt::PointingHandCursor);
        helpBtn->setFocusPolicy(Qt::NoFocus);
        helpBtn->setAttribute(Qt::WA_AlwaysShowToolTips);
        helpBtn->setToolTip(QStringLiteral("Connectivity help & troubleshooting"));
        helpBtn->setStyleSheet(QString(
            "QPushButton{background:transparent;color:#ffffff;border:2px solid rgba(255,255,255,140);"
            "border-radius:%1px;font-size:%2px;font-weight:800;padding:0;}"
            "QPushButton:hover{background:rgba(255,255,255,0.14);border-color:#ffffff;}")
            .arg(box / 2).arg(glyphPx));
    }

    auto refreshProtocolButtons = [&] {
        applyProtocolButtonState(
            btBtn, QStringLiteral(":/icons/bluetooth.png"), m.buttonIconSize,
            m_sensors.bluetoothState(), QStringLiteral("Bluetooth"),
            QStringLiteral("Bluetooth is not supported or turned off on this system"));
        const QString antUnavailableReason = m_sensors.antPlusUnsupportedReason().isEmpty()
            ? QStringLiteral("ANT+ is not supported (no ANT+ USB receiver detected)")
            : m_sensors.antPlusUnsupportedReason();
        applyProtocolButtonState(
            antBtn, QStringLiteral(":/icons/ant.png"), m.buttonIconSize,
            m_sensors.antPlusState(), QStringLiteral("ANT+"),
            antUnavailableReason);
        adaptersBtn->setIcon(QIcon(tintedIconPixmap(
            QStringLiteral(":/icons/settings.png"), QSize(m.buttonIconSize, m.buttonIconSize), QColor("#ffffff"))));
    };

    dialog.bottomBar()->setSpacing(18);
    dialog.bottomBar()->addWidget(status, 1);
    dialog.bottomBar()->addWidget(cancel);
    dialog.bottomBar()->addWidget(btBtn);
    dialog.bottomBar()->addWidget(antBtn);
    dialog.bottomBar()->addWidget(adaptersBtn);
    dialog.bottomBar()->addWidget(helpBtn);

    // Heartbeat pulse animation on the HR card icon synchronized to live BPM.
    int currentHrBpm = 0;
    auto *hrBeatTimer = new QTimer(&dialog);
    auto *hrPulseOffTimer = new QTimer(&dialog);
    hrPulseOffTimer->setSingleShot(true);
    auto setHeartBeatVisual = [&, cardIconSize](bool beat) {
        if (!cardIconLabels[0]) return;
        if (beat) {
            cardIconLabels[0]->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/hr.png"), QSize(cardIconSize, cardIconSize), QColor("#ff4f6d")));
            auto *glow = new QGraphicsDropShadowEffect(cardIconLabels[0]);
            glow->setBlurRadius(24);
            glow->setOffset(0, 0);
            glow->setColor(QColor(255, 79, 109, 230));
            cardIconLabels[0]->setGraphicsEffect(glow);
        } else {
            const QColor restColor = (currentHrBpm > 0) ? QColor("#8f4452") : QColor("#ffffff");
            cardIconLabels[0]->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/hr.png"), QSize(cardIconSize, cardIconSize), restColor));
            cardIconLabels[0]->setGraphicsEffect(nullptr);
        }
    };
    connect(hrPulseOffTimer, &QTimer::timeout, &dialog, [&] {
        setHeartBeatVisual(false);
    });
    connect(hrBeatTimer, &QTimer::timeout, &dialog, [&] {
        if (currentHrBpm <= 0) {
            hrBeatTimer->stop();
            setHeartBeatVisual(false);
            return;
        }
        setHeartBeatVisual(true);
        hrPulseOffTimer->start(qMin(180, qMax(80, hrBeatTimer->interval() / 3)));
    });

    auto refreshValues = [&](const WorkoutTelemetry &t) {
        const bool connected[] = {
            m_sensors.hasConnectedRole(keys[0]) || t.heartRateAvailable,
            m_sensors.hasConnectedRole(keys[1]) || t.cadenceAvailable,
            m_sensors.hasConnectedRole(keys[2]) || t.powerAvailable,
            m_sensors.hasConnectedRole(keys[3])
        };
        const QString numbers[] = {
            t.heartRateAvailable ? QString::number(t.heartRateBpm) : (connected[0] ? QStringLiteral("0") : QString()),
            t.cadenceAvailable ? QString::number(t.cadenceRpm) : (connected[1] ? QStringLiteral("0") : QString()),
            t.powerAvailable ? QString::number(qRound(t.powerWatts)) : (connected[2] ? QStringLiteral("0") : QString()),
            t.powerAvailable ? QString::number(qRound(t.powerWatts)) : (connected[3] ? QStringLiteral("0") : QString())
        };
        const QString units[] = {"bpm", "rpm", "W", "W"};
        bool anyConnecting = false;
        for (int i = 0; i < 4; ++i) {
            if (m_sensors.isConnectingRole(keys[i])) anyConnecting = true;
            if (connected[i]) {
                valueLabels[i]->setText(
                    QString("<span style='font-size:%1px;font-weight:800;color:%2;'>%3</span>"
                            "<span style='font-size:%4px;font-weight:700;color:#b0bac9;'> %5</span>")
                        .arg(liveValuePx).arg(accents[i], numbers[i]).arg(liveUnitPx).arg(units[i]));
                stateLabels[i]->setText("CONNECTED\nlive data");
                stateLabels[i]->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#b8c5d6;background:transparent;border:0;").arg(stateFontPx));
            } else {
                valueLabels[i]->setText(
                    QString("<span style='font-size:%1px;font-weight:700;color:#5f6b7d;'>—</span>").arg(disconnectedValuePx));
                const QString hint = m_sensors.roleStateHint(keys[i]);
                stateLabels[i]->setText(hint.isEmpty() ? QStringLiteral("Not connected\nTap to choose a device") : hint);
                stateLabels[i]->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;border:0;").arg(stateFontPx));
            }
            cards[i]->setStyleSheet(cardStyle(
                connected[i] ? QString("2px solid %1").arg(accents[i]) : QStringLiteral("1px solid rgba(255,255,255,38)"),
                accents[i]));
        }
        cancel->setVisible(anyConnecting);

        if (t.heartRateAvailable && t.heartRateBpm > 0) {
            currentHrBpm = qBound(30, t.heartRateBpm, 220);
            const int intervalMs = qRound(60000.0 / currentHrBpm);
            const bool wasActive = hrBeatTimer->isActive();
            hrBeatTimer->setInterval(intervalMs);
            if (!wasActive) {
                setHeartBeatVisual(true);
                hrPulseOffTimer->start(qMin(180, qMax(80, intervalMs / 3)));
                hrBeatTimer->start();
            }
        } else {
            currentHrBpm = 0;
            hrBeatTimer->stop();
            hrPulseOffTimer->stop();
            setHeartBeatVisual(false);
        }
    };
    connect(&m_sensors, &SensorManager::telemetryChanged, &dialog, refreshValues);
    connect(&m_sensors, &SensorManager::sensorStateChanged, &dialog, [&] {
        refreshProtocolButtons();
        refreshValues(m_engine.snapshot().telemetry);
    });
    connect(&m_sensors, &SensorManager::statusChanged, &dialog, [&](const QString &s) {
        status->setText(s);
    });
    connect(cancel, &QPushButton::clicked, &dialog, [&] {
        m_sensors.disconnectAll();
        status->setText("Connection cancelled");
    });
    connect(btBtn, &QPushButton::clicked, &dialog, [&] {
        const ProtocolState state = m_sensors.bluetoothState();
        if (state == ProtocolState::Unsupported) {
            m_sensors.refreshProtocolSupport();
            status->setText("Bluetooth is not supported or turned off on this system");
            return;
        }
        if (state == ProtocolState::Disabled) {
            m_sensors.setBluetoothEnabled(true);
        } else {
            m_sensors.setBluetoothEnabled(false);
        }
    });

    connect(antBtn, &QPushButton::clicked, &dialog, [&] {
        const ProtocolState state = m_sensors.antPlusState();
        if (state == ProtocolState::Unsupported) {
            m_sensors.refreshProtocolSupport();
            status->setText(m_sensors.antPlusUnsupportedReason().isEmpty()
                ? QStringLiteral("ANT+ is not supported (no ANT+ USB receiver detected)")
                : m_sensors.antPlusUnsupportedReason());
            return;
        }
        if (state == ProtocolState::Disabled) {
            if (!m_sensors.antPlusNetworkKeyConfigured()) {
                bool ok = false;
                const QString value = QInputDialog::getText(&dialog, "ANT+ network key", "8-byte key (16 hexadecimal characters):", QLineEdit::Password, {}, &ok);
                if (!ok || value.trimmed().isEmpty()) return;
                m_sensors.configureAntPlusNetworkKey(value);
                if (!m_sensors.antPlusNetworkKeyConfigured()) return;
            }
            m_sensors.setAntPlusEnabled(true);
        } else {
            m_sensors.setAntPlusEnabled(false);
        }
    });

    connect(adaptersBtn, &QPushButton::clicked, &dialog, [&] {
        FullscreenAmbientPage adaptersDlg(&dialog, QStringLiteral(":/icons/settings.png"), QStringLiteral("Adapters"),
                                          [&adaptersDlg] { adaptersDlg.accept(); });
        const FullscreenMetrics &am = adaptersDlg.metrics();
        constexpr qreal kBoxCornerRatio = 0.20;
        constexpr int kScrollbarThreshold = 10;
        const int rowHeight = qMax(64, qRound(am.regularTextPx * 1.85));
        const int rowSpacing = qMax(10, qRound(am.screenH * 0.012));
        const int rowRadius = qRound(rowHeight * kBoxCornerRatio);
        const int protoIconSize = qMax(24, qRound(am.regularTextPx * 0.90));
        const int detailTextPx = qMax(14, qRound(am.regularTextPx * 0.56));

        auto *scroll = new QScrollArea(adaptersDlg.middleZone());
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setAttribute(Qt::WA_TranslucentBackground);
        scroll->viewport()->setAutoFillBackground(false);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setFixedWidth(am.contentWidth);
        scroll->setMaximumHeight(am.maxMiddleHeight);

        auto *rowsHost = new QWidget(scroll);
        rowsHost->setAttribute(Qt::WA_TranslucentBackground);
        rowsHost->setStyleSheet("background:transparent;");
        auto *rowsLayout = new QVBoxLayout(rowsHost);
        rowsLayout->setContentsMargins(0, 0, 0, 0);
        rowsLayout->setSpacing(rowSpacing);
        scroll->setWidget(rowsHost);
        adaptersDlg.middleLayout()->addWidget(scroll, 0, Qt::AlignHCenter);
        adaptersDlg.middleLayout()->addStretch(1);

        auto *refreshBtn = makeFullscreenIconButton(QStringLiteral(":/icons/reload.png"), am.buttonIconSize, QStringLiteral("Refresh adapters"), adaptersDlg.bottomZone());
        adaptersDlg.bottomBar()->addStretch(1);
        adaptersDlg.bottomBar()->addWidget(refreshBtn);

        auto rebuildAdapterRows = [&] {
            while (QLayoutItem *item = rowsLayout->takeAt(0)) {
                if (QWidget *w = item->widget()) {
                    w->hide();
                    w->setParent(nullptr);
                    w->deleteLater();
                }
                delete item;
            }
            const auto adapters = m_sensors.hardwareAdapters();
            if (adapters.isEmpty()) {
                scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                const int emptyHeight = qMin(am.maxMiddleHeight, qMax(rowHeight + 24, qRound(am.headerFontPx * 1.7)));
                auto *empty = new ShimmerLabel(QStringLiteral("No Bluetooth or ANT+ adapters detected"), am.headerFontPx, rowsHost);
                empty->setFixedHeight(emptyHeight);
                rowsLayout->addWidget(empty);
                scroll->setFixedHeight(emptyHeight);
                return;
            }
            for (const auto &adapter : adapters) {
                auto *row = new QFrame(rowsHost);
                row->setFixedHeight(rowHeight);
                row->setStyleSheet(QString("QFrame{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}").arg(rowRadius));

                auto *rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(24, 10, 24, 10);
                rowLayout->setSpacing(18);

                auto *protoIcon = new QLabel(row);
                protoIcon->setFixedSize(protoIconSize + 4, protoIconSize + 4);
                protoIcon->setAlignment(Qt::AlignCenter);
                protoIcon->setStyleSheet("background:transparent;border:0;");
                const QString iconPath = adapter.protocol == QStringLiteral("ANT+") ? QStringLiteral(":/icons/ant.png") : QStringLiteral(":/icons/bluetooth.png");
                protoIcon->setPixmap(tintedIconPixmap(iconPath, QSize(protoIconSize, protoIconSize)));
                rowLayout->addWidget(protoIcon);

                auto *textCol = new QVBoxLayout();
                textCol->setContentsMargins(0, 0, 0, 0);
                textCol->setSpacing(2);
                auto *nameLabel = new QLabel(QString("%1  ·  %2").arg(adapter.protocol, adapter.name), row);
                nameLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#f5f5f5;background:transparent;border:0;").arg(am.regularTextPx));
                auto *idLabel = new QLabel(adapter.identifier, row);
                idLabel->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#9ea9ba;background:transparent;border:0;").arg(detailTextPx));
                textCol->addWidget(nameLabel);
                textCol->addWidget(idLabel);
                rowLayout->addLayout(textCol, 1);

                const QString statusColor = adapter.active ? QStringLiteral("#69ff94")
                    : (adapter.available ? QStringLiteral("#f5c451") : QStringLiteral("#ff647c"));
                auto *statusLabel = new QLabel(adapter.statusText, row);
                statusLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
                statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:%2;background:transparent;border:0;").arg(detailTextPx).arg(statusColor));
                rowLayout->addWidget(statusLabel);

                rowsLayout->addWidget(row);
            }
            const bool forceScrollbar = adapters.size() >= kScrollbarThreshold;
            scroll->setVerticalScrollBarPolicy(forceScrollbar ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAsNeeded);
            const int contentHeight = static_cast<int>(adapters.size()) * (rowHeight + rowSpacing) - rowSpacing;
            scroll->setFixedHeight(qBound(rowHeight, contentHeight, am.maxMiddleHeight));
        };

        connect(refreshBtn, &QPushButton::clicked, &adaptersDlg, [&] {
            m_sensors.refreshProtocolSupport();
            rebuildAdapterRows();
        });
        connect(&m_sensors, &SensorManager::sensorStateChanged, &adaptersDlg, rebuildAdapterRows);

        m_sensors.refreshProtocolSupport();
        rebuildAdapterRows();
        adaptersDlg.execFullscreen();
    });

    connect(helpBtn, &QPushButton::clicked, &dialog, [&] {
        FullscreenAmbientPage helpDlg(&dialog, QStringLiteral(":/icons/settings.png"), QStringLiteral("Connectivity help"),
                                      [&helpDlg] { helpDlg.accept(); });
        const FullscreenMetrics &hm = helpDlg.metrics();
        const int cardSpacing = qMax(12, qRound(hm.screenH * 0.015));
        const int titlePx = qMax(18, qRound(hm.regularTextPx * 0.62));
        const int bodyPx = qMax(14, qRound(hm.regularTextPx * 0.44));
        const int cardRadius = qMax(16, qRound(titlePx * 0.70));

        auto *scroll = new QScrollArea(helpDlg.middleZone());
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setAttribute(Qt::WA_TranslucentBackground);
        scroll->viewport()->setAutoFillBackground(false);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->setFixedWidth(hm.contentWidth);
        scroll->setFixedHeight(hm.maxMiddleHeight);

        auto *host = new QWidget(scroll);
        host->setAttribute(Qt::WA_TranslucentBackground);
        host->setStyleSheet("background:transparent;");
        auto *layout = new QVBoxLayout(host);
        layout->setContentsMargins(0, 0, 10, 0);
        layout->setSpacing(cardSpacing);

        struct HelpEntry {
            QString accent;
            QString title;
            QString body;
        };
        const QList<HelpEntry> entries = {
            {
                QStringLiteral("#65d8ff"),
                QStringLiteral("Do not pair BLE fitness sensors in Windows Settings"),
                QStringLiteral("Heart-rate straps, Garmin watches in HR Broadcast mode, power meters, and smart trainers should NOT be paired in Windows Settings -> Bluetooth & devices. Windows-paired BLE devices stay cached when asleep or busy and frequently fail with connection timeouts. Remove them from Windows Bluetooth settings and connect directly inside Kinetiqo Trainer.")
            },
            {
                QStringLiteral("#ff647c"),
                QStringLiteral("Sensor already connected elsewhere or asleep"),
                QStringLiteral("Most BLE heart-rate straps and power meters allow only 1 or 2 concurrent BLE connections. Disconnect the sensor from your phone, bike computer, or watch before connecting here. Spin cranks to wake power/cadence meters, and moisten strap electrodes.")
            },
            {
                QStringLiteral("#f5c451"),
                QStringLiteral("Weak BLE signal or Garmin watch HR drops"),
                QStringLiteral("Keep your watch on the Broadcast Heart Rate screen and close to the PC's Bluetooth antenna. Plug a USB Bluetooth dongle into a USB 2.0 extension cable away from USB 3.0 ports, and disable USB/Bluetooth power-saving in Windows Device Manager if connections drop unexpectedly.")
            },
            {
                QStringLiteral("#7ee0aa"),
                QStringLiteral("ANT+ USB stick shows \"Blocked by driver\" / \"Access denied\" on Windows"),
                QStringLiteral("This happens either because another app is holding the stick or because Windows is using the older Garmin/Dynastream (libusb0) driver instead of WinUSB.\n\n1. First, close Garmin Express (check the system tray), Zwift, TrainerRoad, or Rouvy and refresh Adapters.\n2. If it is still blocked, switch the stick driver to WinUSB once using Zadig (zadig.akeo.ie):\n   • Plug in the ANT+ stick and open Zadig.\n   • Click Options -> List All Devices.\n   • Choose \"ANT USB Stick 2\" (USB ID 0FCF : 1008).\n   • Set the target driver (right of the arrow) to WinUSB and click \"Replace Driver\".\n   • Unplug and replug the stick, then click Refresh.\n\nNote: Older apps that require the Garmin libusb0 driver (like Garmin Express) will not see a stick while it uses WinUSB; you can revert it anytime in Windows Device Manager.")
            },
            {
                QStringLiteral("#b8c5d6"),
                QStringLiteral("ANT+ on Linux & network key"),
                QStringLiteral("On Linux, ensure a udev rule grants user read/write access to USB 0FCF:1008. Enter your 16-character ANT+ network key by clicking the ANT+ icon in Device setup. A single ANT+ USB Stick 2 supports up to 8 simultaneous ANT+ sensors.")
            },
            {
                QStringLiteral("#9ea9ba"),
                QStringLiteral("Diagnostics & log file"),
                QStringLiteral("Run 'kinetiqo-trainer --info' from a terminal to print the exact SQLite database and log file paths, or '--log-level INFO' / 'WARN' to adjust log verbosity (default is DEBUG).")
            }
        };

        for (const auto &entry : entries) {
            auto *card = new QFrame(host);
            card->setStyleSheet(QString(
                "QFrame{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
                .arg(cardRadius));
            auto *cardLayout = new QVBoxLayout(card);
            cardLayout->setContentsMargins(24, 16, 24, 16);
            cardLayout->setSpacing(6);

            auto *titleLbl = new QLabel(entry.title, card);
            titleLbl->setWordWrap(true);
            titleLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:%2;background:transparent;border:0;")
                .arg(titlePx).arg(entry.accent));
            auto *bodyLbl = new QLabel(entry.body, card);
            bodyLbl->setWordWrap(true);
            bodyLbl->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#d6deeb;background:transparent;border:0;")
                .arg(bodyPx));
            cardLayout->addWidget(titleLbl);
            cardLayout->addWidget(bodyLbl);
            layout->addWidget(card);
        }
        layout->addStretch(1);

        scroll->setWidget(host);
        helpDlg.middleLayout()->addWidget(scroll, 0, Qt::AlignHCenter);
        helpDlg.middleLayout()->addStretch(1);

        helpDlg.execFullscreen();
    });

    for (int i = 0; i < 4; ++i) connect(cards[i], &QPushButton::clicked, &dialog, [&, i] {
        FullscreenAmbientPage picker(&dialog, roleIcons[i], roles[i], [&picker] { picker.accept(); });
        const FullscreenMetrics &pm = picker.metrics();
        constexpr qreal kBoxCornerRatio = 0.20;
        constexpr int kScrollbarThreshold = 10;
        const int rowHeight = qMax(48, qRound(pm.regularTextPx * 1.55));
        const int rowSpacing = qMax(10, qRound(pm.screenH * 0.012));
        const int rowRadius = qRound(rowHeight * kBoxCornerRatio);
        const int protoIconSize = qMax(24, qRound(pm.regularTextPx * 0.90));
        const int actionIconSize = qMax(28, qRound(pm.regularTextPx * 1.00));
        const int signalBarHeight = qMax(18, qRound(pm.regularTextPx * 0.65));
        const int liveTextPx = qMax(14, qRound(pm.regularTextPx * 0.65));

        auto *scroll = new QScrollArea(picker.middleZone());
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setAttribute(Qt::WA_TranslucentBackground);
        scroll->viewport()->setAutoFillBackground(false);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setFixedWidth(pm.contentWidth);
        scroll->setMaximumHeight(pm.maxMiddleHeight);

        auto *rowsHost = new QWidget(scroll);
        rowsHost->setAttribute(Qt::WA_TranslucentBackground);
        rowsHost->setStyleSheet("background:transparent;");
        auto *rowsLayout = new QVBoxLayout(rowsHost);
        rowsLayout->setContentsMargins(0, 0, 0, 0);
        rowsLayout->setSpacing(rowSpacing);
        scroll->setWidget(rowsHost);
        picker.middleLayout()->addWidget(scroll, 0, Qt::AlignHCenter);
        picker.middleLayout()->addStretch(1);

        auto *rescanBtn = makeFullscreenIconButton(QStringLiteral(":/icons/reload.png"), pm.buttonIconSize, QStringLiteral("Rescan"), picker.bottomZone());
        picker.bottomBar()->addStretch(1);
        picker.bottomBar()->addWidget(rescanBtn);

        QList<QLabel*> liveValueLabels;
        QList<QPointer<QPushButton>> connectingButtons;
        bool blinkBright=true;
        auto *blinkTimer=new QTimer(&picker);
        blinkTimer->setInterval(350);

        auto applyConnectingIcon=[actionIconSize](QPushButton *btn,bool bright){
            if(!btn) return;
            const QString iconPath=bright?QStringLiteral(":/icons/plug_on.png"):QStringLiteral(":/icons/plug_off.png");
            const QColor tint=bright?QColor("#ffffff"):QColor("#4a4a4a");
            btn->setIcon(QIcon(tintedIconPixmap(iconPath,QSize(actionIconSize,actionIconSize),tint)));
        };

        connect(blinkTimer,&QTimer::timeout,&picker,[&]{
            blinkBright=!blinkBright;
            for(const auto &btn:connectingButtons) {
                if(btn) applyConnectingIcon(btn.data(),blinkBright);
            }
        });

        auto formatLiveValue=[i](const WorkoutTelemetry &t)->QString {
            if(i==0) return t.heartRateAvailable?QString::number(t.heartRateBpm)+" BPM":QStringLiteral("0 BPM");
            if(i==1) return t.cadenceAvailable?QString::number(t.cadenceRpm)+" RPM":QStringLiteral("0 RPM");
            return t.powerAvailable?QString::number(qRound(t.powerWatts))+" WATT":QStringLiteral("0 WATT");
        };

        auto updateLiveReadouts=[&](const WorkoutTelemetry &t){
            const QString text=formatLiveValue(t);
            for(auto *lbl:liveValueLabels) {
                if(lbl) lbl->setText(text);
            }
        };

        auto rebuildRows=[&]{
            liveValueLabels.clear();
            connectingButtons.clear();
            blinkTimer->stop();
            while(QLayoutItem *item=rowsLayout->takeAt(0)) {
                if(QWidget *w=item->widget()) {
                    w->hide();
                    w->setParent(nullptr);
                    w->deleteLater();
                }
                delete item;
            }
            const auto sensors=m_sensors.discoveredSensors(keys[i]);
            if(sensors.isEmpty()) {
                scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                const int emptyHeight = qMin(pm.maxMiddleHeight, qMax(rowHeight + 24, qRound(pm.headerFontPx * 1.7)));
                const bool anyProtocolActive = (m_sensors.bluetoothState() == ProtocolState::Active) ||
                                               (m_sensors.antPlusState() == ProtocolState::Active);
                const QString emptyText = anyProtocolActive
                    ? QStringLiteral("Scanning for devices…")
                    : QStringLiteral("No active scan protocol");
                auto *empty=new ShimmerLabel(emptyText, pm.headerFontPx, rowsHost);
                empty->setFixedHeight(emptyHeight);
                rowsLayout->addWidget(empty);
                scroll->setFixedHeight(emptyHeight);
                return;
            }

            const WorkoutTelemetry currentTelemetry=m_engine.snapshot().telemetry;
            const QString liveText=formatLiveValue(currentTelemetry);
            for(const auto &sensor:sensors) {
                auto *row=new QFrame(rowsHost);
                row->setFixedHeight(rowHeight);
                row->setStyleSheet(QString("QFrame{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}").arg(rowRadius));

                auto *rowLayout=new QHBoxLayout(row);
                rowLayout->setContentsMargins(24,8,18,8);
                rowLayout->setSpacing(18);

                auto *protoIconLabel=new QLabel(row);
                protoIconLabel->setFixedSize(protoIconSize+4,protoIconSize+4);
                protoIconLabel->setAlignment(Qt::AlignCenter);
                protoIconLabel->setStyleSheet("background:transparent;border:0;");
                const QString protoIcon=sensor.protocol=="ANT+"?":/icons/ant.png":":/icons/bluetooth.png";
                protoIconLabel->setPixmap(tintedIconPixmap(protoIcon,QSize(protoIconSize,protoIconSize)));
                rowLayout->addWidget(protoIconLabel);

                auto *nameLabel=new QLabel(sensor.displayName,row);
                nameLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:%2;background:transparent;border:0;")
                                         .arg(pm.regularTextPx)
                                         .arg(sensor.connected||!sensor.connecting?"#f5f5f5":"#8d8d8d"));
                rowLayout->addWidget(nameLabel,1);

                auto *bars=new SignalBarsWidget(sensor.signalBars,signalBarHeight,row);
                rowLayout->addWidget(bars);

                if(sensor.connected) {
                    const int dotSize=qMax(10,qRound(liveTextPx*0.35));
                    auto *dot=new QFrame(row);
                    dot->setFixedSize(dotSize,dotSize);
                    dot->setStyleSheet(QString("background:#69ff94;border-radius:%1px;border:0;").arg(dotSize/2));
                    rowLayout->addWidget(dot);

                    auto *valLabel=new QLabel(liveText,row);
                    valLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#9cf2b2;background:transparent;border:0;").arg(liveTextPx));
                    rowLayout->addWidget(valLabel);
                    liveValueLabels.append(valLabel);
                }

                auto *pairBtn = makeFullscreenIconButton(QString(), actionIconSize, QString(), row);
                if(sensor.connected) {
                    pairBtn->setIcon(QIcon(tintedIconPixmap(":/icons/plug_connected.png",QSize(actionIconSize,actionIconSize),QColor("#69ff94"))));
                    auto *glow=new QGraphicsDropShadowEffect(pairBtn);
                    glow->setBlurRadius(28);
                    glow->setOffset(0,0);
                    glow->setColor(QColor(105,255,148,235));
                    pairBtn->setGraphicsEffect(glow);
                    pairBtn->setToolTip("Connected — click to unpair");
                } else if(sensor.connecting) {
                    applyConnectingIcon(pairBtn,blinkBright);
                    pairBtn->setEnabled(false);
                    pairBtn->setToolTip("Connecting…");
                    connectingButtons.append(pairBtn);
                } else {
                    pairBtn->setIcon(QIcon(":/icons/add.png"));
                    pairBtn->setToolTip("Connect device");
                }

                connect(pairBtn,&QPushButton::clicked,&picker,[&,sensor,i]{
                    if(sensor.connected) {
                        m_sensors.disconnectSensorById(sensor.protocol,sensor.id);
                        m_sensors.clearRememberedRole(keys[i]);
                        stateLabels[i]->setText("Not connected\nTap to choose a device");
                        return;
                    }
                    const bool started=m_sensors.connectSensor(sensor.protocol,sensor.id,keys[i]);
                    if(!started) {
                        stateLabels[i]->setText("Could not start connection");
                        return;
                    }
                    stateLabels[i]->setText("Connecting to "+sensor.displayName+"…");
                });

                rowLayout->addWidget(pairBtn);
                rowsLayout->addWidget(row);
            }
            if(!connectingButtons.isEmpty()) blinkTimer->start();
            const bool forceScrollbar=sensors.size()>=kScrollbarThreshold;
            scroll->setVerticalScrollBarPolicy(forceScrollbar?Qt::ScrollBarAlwaysOn:Qt::ScrollBarAsNeeded);
            const int contentHeight=static_cast<int>(sensors.size())*(rowHeight+rowSpacing)-rowSpacing;
            scroll->setFixedHeight(qBound(rowHeight,contentHeight,pm.maxMiddleHeight));
        };

        connect(rescanBtn,&QPushButton::clicked,&picker,[&]{
            m_sensors.startDiscovery(true);
            if(m_sensors.antPlusNetworkKeyConfigured()) {
                m_sensors.startAntPlusDiscovery();
            }
            rebuildRows();
        });

        connect(&m_sensors,&SensorManager::devicesChanged,&picker,[&](const QStringList &){rebuildRows();});
        connect(&m_sensors,&SensorManager::antPlusDevicesChanged,&picker,[&](const QStringList &){rebuildRows();});
        connect(&m_sensors,&SensorManager::sensorStateChanged,&picker,[&]{rebuildRows();});
        connect(&m_sensors,&SensorManager::telemetryChanged,&picker,updateLiveReadouts);

        rebuildRows();
        m_sensors.setSensorPickerOpen(true);
        if(m_sensors.antPlusNetworkKeyConfigured() && !m_sensors.isAntPlusRunning()) {
            m_sensors.startAntPlusDiscovery();
        }
        picker.execFullscreen();
        m_sensors.setSensorPickerOpen(false);
    });
    m_sensors.refreshProtocolSupport();
    m_sensors.resetAutoConnectHistory();
    refreshProtocolButtons();
    refreshValues(m_engine.snapshot().telemetry);
    m_sensors.startDiscovery(false);
    if(m_sensors.antPlusNetworkKeyConfigured()) m_sensors.startAntPlusDiscovery();
    dialog.execFullscreen();
    m_sensors.stopDiscovery();
}

void MainWindow::refreshWorkouts()
{
    m_workoutTable->setRowCount(0);QString error;const auto items=m_repository.workouts(&error);
    if(!error.isEmpty()){QMessageBox::critical(this,"Database error",error);return;}
    for(const auto &w:items){const int row=m_workoutTable->rowCount();m_workoutTable->insertRow(row);auto *name=new QTableWidgetItem(w.name);name->setData(Qt::UserRole,w.id);m_workoutTable->setItem(row,0,name);m_workoutTable->setItem(row,1,new QTableWidgetItem(clockText(w.durationSeconds)));m_workoutTable->setItem(row,2,new QTableWidgetItem(QString::number(w.intervals.size())));m_workoutTable->setRowHeight(row,68);}
    if (items.isEmpty())
        m_statusLabel->setText("No workouts yet — import a .zwo file to get started.");
    else
        m_statusLabel->setText(QString("%1 workout%2 in your library")
            .arg(items.size()).arg(items.size() == 1 ? "" : "s"));
}
void MainWindow::importZwo()
{
    const QString path=QFileDialog::getOpenFileName(this,"Import workout",{},"Zwift workouts (*.zwo)");if(path.isEmpty())return;
    Workout workout;QString error;if(!ZwoImporter::readFile(path,&workout,&error)){QMessageBox::warning(this,"Import failed",error);return;}
    if(!m_repository.addWorkout(workout,&error)){QMessageBox::critical(this,"Database error",error);return;}refreshWorkouts();
}
void MainWindow::editFtp()
{
    bool accepted=false;const int value=QInputDialog::getInt(this,"Functional Threshold Power","FTP in watts:",m_repository.ftp(),50,1000,1,&accepted);if(!accepted)return;
    QString error;
    if(!m_repository.setFtp(value,&error)) {
        QMessageBox::critical(this,"Could not save FTP",error);
        return;
    }
    if (m_executionFtpLabel)
        m_executionFtpLabel->setText(QString("Your FTP   %1 W").arg(m_repository.ftp()));
}
void MainWindow::openSelectedWorkout()
{
    const int row=m_workoutTable->currentRow();if(row<0){QMessageBox::information(this,"Select workout","Select a workout first.");return;}
    const qint64 id=m_workoutTable->item(row,0)->data(Qt::UserRole).toLongLong();Workout workout;QString error;
    if(!m_repository.workoutById(id,&workout,&error)){QMessageBox::critical(this,"Workout error",error);return;}
    if(workout.intervals.isEmpty()){QMessageBox::warning(this,"No intervals","This workout has no executable interval data.");return;}
    m_displayWorkout=workout;m_engine.loadWorkout(workout,m_repository.ftp());
    static_cast<WorkoutProfileWidget*>(m_workoutChart)->setWorkout(workout,m_repository.ftp());
    m_intervalTable->setRowCount(0);const QColor colors[]={QColor("#dfe6f0"),QColor("#cfeaf2"),QColor("#d8f0e5"),QColor("#fff0cc"),QColor("#fbe1d8"),QColor("#e2e8fb")};
    for(int i=0;i<workout.intervals.size();++i){const auto &v=workout.intervals.at(i);m_intervalTable->insertRow(i);
        auto *name=new QTableWidgetItem(v.name.isEmpty()?QString("%1 W").arg(qRound(v.endPowerFraction*m_repository.ftp())):v.name);
        auto *duration=new QTableWidgetItem(clockText(v.durationSeconds));name->setBackground(colors[i%6]);duration->setBackground(colors[i%6]);name->setForeground(QColor("#e1e8f0"));duration->setForeground(QColor("#1f2c42"));m_intervalTable->setItem(i,0,name);m_intervalTable->setItem(i,1,duration);m_intervalTable->setRowHeight(i,36);
    }
    m_startPauseButton->setText("▶  Start workout");m_startPauseButton->setEnabled(true);m_pages->setCurrentIndex(1);updateExecution(m_engine.snapshot());
}
void MainWindow::showLibrary(){m_engine.stop();m_pages->setCurrentIndex(0);}
void MainWindow::updateSensorReadouts(const WorkoutTelemetry &telemetry)
{
    if (m_libraryHeartRate) {
        m_libraryHeartRate->setText(telemetry.heartRateAvailable
            ? QString("%1 bpm").arg(telemetry.heartRateBpm) : QStringLiteral("—"));
        const QColor zone = telemetry.heartRateAvailable ? heartRateZoneColor(telemetry.heartRateBpm) : QColor("#788496");
        m_libraryHeartRate->setStyleSheet(QString("font-size:24px;font-weight:800;color:%1;").arg(zone.name()));
    }
    if (m_libraryPower)
        m_libraryPower->setText(telemetry.powerAvailable
            ? QString("%1 W").arg(qRound(telemetry.powerWatts)) : QStringLiteral("—"));
    if (m_libraryCadence)
        m_libraryCadence->setText(telemetry.cadenceAvailable
            ? QString("%1 rpm").arg(telemetry.cadenceRpm) : QStringLiteral("—"));
}

void MainWindow::updateExecution(const WorkoutSnapshot &s)
{
    if(s.intervalIndex>=0){m_intervalName->setText(m_displayWorkout.name);m_intervalCountdown->setText(clockText(s.intervalRemainingSeconds));
        m_totalCountdown->setText(QString("IF —     TSS —     %1 / %2").arg(clockText(s.elapsedSeconds),clockText(m_displayWorkout.durationSeconds)));
        m_targetPower->setText(QString::number(qRound(s.targetPowerWatts))+" W");
        for(int r=0;r<m_intervalTable->rowCount();++r){const QColor base=QColor(r%6==0?"#dfe6f0":r%6==1?"#cfeaf2":r%6==2?"#d8f0e5":r%6==3?"#fff0cc":r%6==4?"#fbe1d8":"#e2e8fb");m_intervalTable->item(r,0)->setBackground(r==s.intervalIndex?base.darker(112):base);m_intervalTable->item(r,1)->setBackground(r==s.intervalIndex?base.darker(112):base);}
    }
    m_currentPower->setText(s.telemetry.powerAvailable?QString::number(qRound(s.telemetry.powerWatts))+" W":"—");
    m_cadence->setText(s.telemetry.cadenceAvailable?QString::number(s.telemetry.cadenceRpm)+" rpm":"—");
    m_heartRate->setText(s.telemetry.heartRateAvailable?QString::number(s.telemetry.heartRateBpm)+" bpm":"—");
    if (s.telemetry.heartRateAvailable) {
        const QColor zone = heartRateZoneColor(s.telemetry.heartRateBpm);
        m_heartRate->setStyleSheet(QString("font-size:30px;font-weight:800;color:%1;").arg(zone.name()));
    } else {
        m_heartRate->setStyleSheet("font-size:30px;font-weight:800;color:#788496;");
    }
}
