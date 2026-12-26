#include "mainwindow.h"
#include "homelibrarycard.h"
#include "fitexporter.h"
#include "fitimporter.h"
#include "zwoimporter.h"
#include "workoutcoaching.h"
#include "intervalanalysis.h"
#include "tvnavigation.h"
#include "uimetrics.h"
#include "debugconsole.h"
#include "gpximporter.h"
#include "routeanalyzer.h"
#include "routeprofilewidget.h"
#include "terrain/terrainpreparationservice.h"
#include "terrain/terrain3dviewwidget.h"
#include "terrain/terraincameracontroller.h"
#include <QLocale>
#include <QJsonDocument>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QColor>
#include <QColorDialog>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QSaveFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLabel>
#include <QMouseEvent>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QTextLayout>
#include <QToolTip>
#include <QElapsedTimer>
#include <QPaintEvent>
#include <QRadialGradient>
#include <QShowEvent>
#include <QHideEvent>
#include <QtMath>
#include <QPushButton>
#include <QProgressBar>
#include <QSlider>
#include <QScrollBar>
#include <QStatusBar>
#include <QSplashScreen>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTabBar>
#include <QVBoxLayout>
#include <QWidget>
#include <QIcon>
#include <QPixmap>
#include <QStackedWidget>
#include <QTimer>
#include <QTransform>
#include <memory>
#include <utility>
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
#include <QGraphicsBlurEffect>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QPointer>
#include <QProcess>
#include <QScreen>
#include <QScrollArea>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTextStream>
#include <QGroupBox>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <QSet>

#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#include <QSaveFile>
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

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

static bool isButtonIconResource(const QString &iconPath)
{
    const int slash = iconPath.lastIndexOf(QLatin1Char('/'));
    const QString fileName = slash >= 0 ? iconPath.mid(slash + 1) : iconPath;
    return fileName.startsWith(QStringLiteral("button_"));
}

static QPixmap tintedIconPixmap(const QString &resourcePath, const QSize &size, const QColor &tint = QColor())
{
    QPixmap source(resourcePath);
    if (source.isNull()) return {};

    // Normalize built-in button_* and toggle_* PNGs so differing transparent margins still produce identical sizes.
    // Trim transparent margins on every icon, not only button_* assets. This
    // makes the visible glyph size consistent across all rounded icon buttons.
    {
        const QImage img = source.toImage().convertToFormat(QImage::Format_ARGB32);
        const int w = img.width();
        const int h = img.height();
        int minX = w, minY = h, maxX = -1, maxY = -1;
        for (int y = 0; y < h; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                if (qAlpha(line[x]) > 10) {
                    if (x < minX) minX = x;
                    if (y < minY) minY = y;
                    if (x > maxX) maxX = x;
                    if (y > maxY) maxY = y;
                }
            }
        }
        if (maxX >= minX && maxY >= minY && (minX > 0 || minY > 0 || maxX < w - 1 || maxY < h - 1)) {
            source = source.copy(minX, minY, maxX - minX + 1, maxY - minY + 1);
        }
    }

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

static QPixmap eyeIconPixmap(const QSize &size)
{
    QPixmap pixmap(size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(size.width() / 24.0, size.height() / 24.0);
    QPainterPath eye;
    eye.moveTo(2.0, 12.0);
    eye.cubicTo(6.5, 5.2, 17.5, 5.2, 22.0, 12.0);
    eye.cubicTo(17.5, 18.8, 6.5, 18.8, 2.0, 12.0);
    eye.closeSubpath();
    painter.setPen(QPen(Qt::white, 1.8));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(eye);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::white);
    painter.drawEllipse(QPointF(12.0, 12.0), 3.2, 3.2);
    return pixmap;
}

static QPixmap paletteIconPixmap(const QSize &size)
{
    QPixmap pixmap(size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(size.width() / 24.0, size.height() / 24.0);
    QPainterPath palette;
    palette.moveTo(12.0, 2.0);
    palette.cubicTo(6.0, 2.0, 2.0, 6.5, 2.0, 12.0);
    palette.cubicTo(2.0, 17.5, 6.5, 22.0, 12.0, 22.0);
    palette.cubicTo(13.7, 22.0, 14.8, 20.7, 14.8, 19.2);
    palette.cubicTo(14.8, 18.0, 14.0, 17.2, 14.0, 16.2);
    palette.cubicTo(14.0, 15.0, 15.0, 14.0, 16.3, 14.0);
    palette.lineTo(18.0, 14.0);
    palette.cubicTo(20.3, 14.0, 22.0, 12.2, 22.0, 10.0);
    palette.cubicTo(22.0, 5.5, 17.7, 2.0, 12.0, 2.0);
    palette.closeSubpath();
    painter.setPen(QPen(Qt::white, 1.5));
    painter.setBrush(QColor(255, 255, 255, 24));
    painter.drawPath(palette);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#ff647c"));
    painter.drawEllipse(QPointF(7.2, 9.0), 1.5, 1.5);
    painter.setBrush(QColor("#f5c451"));
    painter.drawEllipse(QPointF(11.5, 6.5), 1.5, 1.5);
    painter.setBrush(QColor("#65d8ff"));
    painter.drawEllipse(QPointF(16.0, 8.5), 1.5, 1.5);
    painter.setBrush(QColor("#69ff94"));
    painter.drawEllipse(QPointF(8.5, 14.0), 1.5, 1.5);
    return pixmap;
}

static QHash<QString, QByteArray> &embeddedAudioCache()
{
    static QHash<QString, QByteArray> cache;
    return cache;
}

static const QByteArray &loadEmbeddedAudio(const QString &resourcePath)
{
    auto &cache = embeddedAudioCache();
    auto it = cache.constFind(resourcePath);
    if (it != cache.constEnd()) return it.value();

    QByteArray data;
    QFile f(resourcePath);
    if (f.open(QIODevice::ReadOnly)) {
        data = f.readAll();
    } else {
        qWarning() << "[AUDIO] Failed to load embedded resource" << resourcePath << ":" << f.errorString();
    }
    return cache.insert(resourcePath, data).value();
}

#ifdef Q_OS_ANDROID
class AndroidEmbeddedSound final : public QObject {
public:
    explicit AndroidEmbeddedSound(QObject *parent) : QObject(parent)
    {
        setObjectName(QStringLiteral("androidEmbeddedSound"));
    }

    ~AndroidEmbeddedSound() override
    {
        if (m_player.isValid()) {
            m_player.callMethod<void>("release");
            QJniEnvironment().checkAndClearExceptions();
        }
    }

    bool play(const QString &path)
    {
        QJniEnvironment env;
        m_player = QJniObject("android/media/MediaPlayer");
        const bool creationFailed = env.checkAndClearExceptions();
        if (!m_player.isValid() || creationFailed) {
            qWarning() << "[AUDIO] Unable to create Android MediaPlayer";
            return false;
        }
        const QJniObject file = QJniObject::fromString(path);
        m_player.callMethod<void>("setDataSource", "(Ljava/lang/String;)V", file.object<jstring>());
        if (env.checkAndClearExceptions()) {
            qWarning() << "[AUDIO] Android MediaPlayer could not open" << path;
            return false;
        }
        m_player.callMethod<void>("prepare");
        if (env.checkAndClearExceptions()) {
            qWarning() << "[AUDIO] Android MediaPlayer could not prepare" << path;
            return false;
        }
        const int duration = m_player.callMethod<jint>("getDuration");
        if (env.checkAndClearExceptions() || duration <= 0) {
            qWarning() << "[AUDIO] Android MediaPlayer returned an invalid duration for" << path;
            return false;
        }
        m_player.callMethod<void>("start");
        if (env.checkAndClearExceptions()) {
            qWarning() << "[AUDIO] Android MediaPlayer could not start" << path;
            return false;
        }
        QTimer::singleShot(duration + 1000, this, &QObject::deleteLater);
        return true;
    }

private:
    QJniObject m_player;
};
#endif

static void playEmbeddedSoundAsync(const QString &resourcePath)
{
    if (resourcePath.isEmpty()) return;
    const QByteArray &data = loadEmbeddedAudio(resourcePath);
    if (data.isEmpty()) return;
    qDebug() << "[AUDIO] Playing" << resourcePath;

#ifdef Q_OS_WIN
    PlaySoundW(reinterpret_cast<LPCWSTR>(data.constData()), nullptr,
               SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
#elif defined(Q_OS_ANDROID)
    const QString tmpPath = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                            + QStringLiteral("/kinetiqo_") + QFileInfo(resourcePath).fileName();
    if (!QDir().mkpath(QFileInfo(tmpPath).absolutePath())) {
        qWarning() << "[AUDIO] Could not create audio cache directory for" << tmpPath;
        return;
    }
    QFile cached(tmpPath);
    const bool cacheMatches = cached.open(QIODevice::ReadOnly) && cached.readAll() == data;
    cached.close();
    if (!cacheMatches) {
        QSaveFile out(tmpPath);
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
            qWarning() << "[AUDIO] Could not cache" << resourcePath << ":" << out.errorString();
            return;
        }
    }
    auto *sound = new AndroidEmbeddedSound(qApp);
    if (!sound->play(tmpPath))
        delete sound;
#else
    const QString baseName = QFileInfo(resourcePath).fileName();
    const QString tmpPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation) +
                            QStringLiteral("/kinetiqo_") + baseName;
    if (!QFileInfo::exists(tmpPath) || QFileInfo(tmpPath).size() != data.size()) {
        QFile out(tmpPath);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(data);
        }
    }
    for (const char *cmd : {"paplay", "pw-play", "aplay", "afplay"}) {
        const QString exe = QStandardPaths::findExecutable(QString::fromLatin1(cmd));
        if (!exe.isEmpty()) {
            const QStringList args = (qstrcmp(cmd, "aplay") == 0)
                ? QStringList{QStringLiteral("-q"), tmpPath}
                : QStringList{tmpPath};
            QProcess::startDetached(exe, args);
            break;
        }
    }
#endif
}

static void stopEmbeddedSounds()
{
#ifdef Q_OS_WIN
    PlaySoundW(nullptr, nullptr, 0);
#elif defined(Q_OS_ANDROID)
    const auto sounds = qApp->findChildren<QObject *>(QStringLiteral("androidEmbeddedSound"),
                                                       Qt::FindDirectChildrenOnly);
    for (QObject *sound : sounds)
        delete sound;
#endif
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
        : QDialog(parent),
          m_buffer(kOutW, kOutH, QImage::Format_RGB32),
          m_phase(static_cast<qreal>(QRandomGenerator::global()->bounded(10000)) * 0.001)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        s_instances.append(this);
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

        m_timer.setInterval(90); // ~11 FPS calm drift with minimal CPU load
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (m_paused || !shouldAnimate()) return;
            m_phase += 0.028;
            renderFrame();
            update();
        });
        renderFrame();
    }

    ~AmbientDialog() override
    {
        s_instances.removeAll(this);
    }

    static void setGlobalMorphSettings(const AmbientMorphSettings &settings)
    {
        s_globalSettings = settings;
        for (AmbientDialog *dlg : std::as_const(s_instances)) {
            if (dlg) dlg->applyMorphSettings();
        }
    }

    static const AmbientMorphSettings &globalMorphSettings()
    {
        return s_globalSettings;
    }

    void setAmbientPaused(bool paused)
    {
        if (m_paused == paused) return;
        m_paused = paused;
        if (paused || !shouldAnimate()) {
            m_timer.stop();
        } else if (isVisible()) {
            renderFrame();
            m_timer.start();
        }
    }

    void applyMorphSettings()
    {
        renderFrame();
        update();
        if (isVisible() && !m_paused && shouldAnimate()) {
            if (!m_timer.isActive()) m_timer.start();
        } else {
            m_timer.stop();
        }
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QDialog::showEvent(event);
        renderFrame();
        if (!m_paused && shouldAnimate()) {
            m_timer.start();
        } else {
            m_timer.stop();
        }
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
    static constexpr int kOutW = 320;
    static constexpr int kOutH = 180;
    static constexpr float kColorIntensity = 1.15f; // Shared by Home, libraries, activity and dialogs.

    static bool shouldAnimate()
    {
        return s_globalSettings.ambientEnabled && s_globalSettings.animatedEnabled;
    }

    void renderFrame()
    {
        const AmbientMorphSettings &cfg = s_globalSettings;
        if (!cfg.ambientEnabled) {
            m_buffer.fill(Qt::black);
            return;
        }
        struct BlobSpec {
            float cxBase, cyBase, ax, ay, fx, fy, phaseOffset, invRx2, invRy2, baseIntensity;
        };
        const BlobSpec blobs[3] = {
            {0.25f, 0.30f, 0.24f, 0.20f, 0.65f, 0.45f, 0.0f, 1.45f, 1.70f, 15.0f},
            {0.76f, 0.34f, 0.22f, 0.24f, 0.50f, 0.75f, 1.7f, 1.55f, 1.55f, 13.5f},
            {0.52f, 0.72f, 0.26f, 0.18f, 0.42f, 0.62f, 3.1f, 1.35f, 1.75f, 14.0f}
        };

        // 80% black opacity matches the default ambient brightness; 100% is total black.
        const float blackScale = static_cast<float>(qBound(0, 100 - cfg.blackOpacityPct, 100)) / 20.0f;
        const AmbientMorphSettings defaults;

        struct ActiveBlob {
            float cx, cy, invRx2, invRy2, r, g, b;
        } active[3];
        for (int k = 0; k < 3; ++k) {
            const auto &b = blobs[k];
            QColor c(cfg.blobs[k].colorHex);
            if (!c.isValid()) c = QColor(defaults.blobs[k].colorHex);
            active[k].cx = b.cxBase + b.ax * std::sin(static_cast<float>(m_phase) * b.fx + b.phaseOffset);
            active[k].cy = b.cyBase + b.ay * std::cos(static_cast<float>(m_phase) * b.fy + b.phaseOffset);
            const float morphX = 1.0f + 0.14f * std::sin(static_cast<float>(m_phase) * 0.48f + b.phaseOffset * 1.3f);
            const float morphY = 1.0f + 0.14f * std::cos(static_cast<float>(m_phase) * 0.41f + b.phaseOffset * 0.9f);
            active[k].invRx2 = b.invRx2 * morphX;
            active[k].invRy2 = b.invRy2 * morphY;
            const float blobScale = static_cast<float>(qBound(0, cfg.blobs[k].intensityPct, 100)) / 100.0f;
            const float intensity = b.baseIntensity * kColorIntensity * blackScale * blobScale;
            active[k].r = static_cast<float>(c.redF()) * intensity;
            active[k].g = static_cast<float>(c.greenF()) * intensity;
            active[k].b = static_cast<float>(c.blueF()) * intensity;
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
    bool m_paused = false;
    qreal m_phase = 0.0;
    std::array<float, kGridW * kGridH> m_gridR{};
    std::array<float, kGridW * kGridH> m_gridG{};
    std::array<float, kGridW * kGridH> m_gridB{};
    std::array<int, kOutW> m_x0{};
    std::array<float, kOutW> m_fx{};
    std::array<int, kOutH> m_y0{};
    std::array<float, kOutH> m_fy{};
    inline static AmbientMorphSettings s_globalSettings{};
    inline static QList<AmbientDialog *> s_instances{};
};

class ShimmerLabel final : public QWidget {
public:
    explicit ShimmerLabel(const QString &text, int pixelSize, QWidget *parent = nullptr)
        : QWidget(parent), m_text(text)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        // Keep an explicit QFont so MainWindow's global QSS ("font-size:11.7pt") cannot shrink it.
        m_font.setFamily(QStringLiteral("Inter"));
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

// Karaoke-style subtitle for spoken coaching phrases. Uses the engine's word callbacks when
// available and otherwise estimates progress from a typical speaking rate.
class SubtitleLabel final : public QWidget {
public:
    explicit SubtitleLabel(int pixelSize, QWidget *parent = nullptr, int hideDelayMs = 1500)
        : QWidget(parent), m_pixelSize(pixelSize)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        m_tick.setParent(this);
        m_tick.setInterval(50);
        connect(&m_tick, &QTimer::timeout, this, [this] {
            if (m_wordDriven || m_text.isEmpty()) return;
            m_spokenEnd = qMin(static_cast<int>(m_text.size()), static_cast<int>(m_clock.elapsed() * 0.014));
            update();
        });
        m_hide.setParent(this);
        m_hide.setSingleShot(true);
        m_hide.setInterval(hideDelayMs);
        connect(&m_hide, &QTimer::timeout, this, [this] { m_text.clear(); update(); });
    }

    QSize minimumSizeHint() const override { return QSize(0, 0); }
    QSize sizeHint() const override { return QSize(0, qCeil(QFontMetricsF(fontAt(m_pixelSize)).height() * 2)); }

    void showText(const QString &text)
    {
        m_hide.stop();
        m_text = text.simplified();
        m_spokenEnd = 0;
        m_wordDriven = false;
        m_clock.restart();
        m_tick.start();
        update();
    }

    void setWord(int start, int length)
    {
        if (m_text.isEmpty()) return;
        m_wordDriven = true;
        m_spokenStart = qBound(0, start, static_cast<int>(m_text.size()));
        m_spokenEnd = qBound(m_spokenStart, start + length, static_cast<int>(m_text.size()));
        update();
    }

    void finishText()
    {
        m_tick.stop();
        m_spokenEnd = m_text.size();
        m_spokenStart = m_spokenEnd;
        m_wordDriven = true;
        m_hide.start();
        update();
    }

    void clearText()
    {
        m_tick.stop();
        m_hide.stop();
        m_text.clear();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (m_text.isEmpty()) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        const int margin = 8;
        const int available = qMax(10, width() - 2 * margin);
        int px = m_pixelSize;
        QFont font = fontAt(px);
        QTextLayout layout(m_text, font);
        auto build = [&] {
            layout.setFont(font);
            layout.beginLayout();
            int lines = 0;
            qreal y = 0;
            for (;;) {
                QTextLine line = layout.createLine();
                if (!line.isValid()) break;
                line.setLineWidth(available);
                line.setPosition(QPointF(0, y));
                y += line.height();
                ++lines;
            }
            layout.endLayout();
            return lines;
        };
        while (build() > 2 && px > 11) font = fontAt(--px);

        const qreal totalHeight = layout.boundingRect().height();
        const qreal top = qMax<qreal>(0, (height() - totalHeight) * 0.5);
        painter.setFont(font);
        for (int li = 0; li < layout.lineCount(); ++li) {
            const QTextLine line = layout.lineAt(li);
            const qreal offsetX = (width() - line.naturalTextWidth()) * 0.5;
            const qreal baseline = top + line.position().y() + line.ascent();
            for (int i = line.textStart(); i < line.textStart() + line.textLength(); ++i) {
                const QChar ch = m_text.at(i);
                if (ch.isSpace()) continue;
                const bool current = m_wordDriven ? (i >= m_spokenStart && i < m_spokenEnd && m_spokenEnd > m_spokenStart)
                                                  : (i == m_spokenEnd - 1);
                const bool spoken = i < m_spokenEnd;
                painter.setPen(QColor(current ? "#ffffff" : spoken ? "#d0dae8" : "#8f9bb0"));
                painter.drawText(QPointF(offsetX + line.cursorToX(i), baseline), QString(ch));
            }
        }
    }

private:
    static QFont fontAt(int pixelSize)
    {
        QFont f;
        f.setFamily(QStringLiteral("Inter"));
        f.setPixelSize(pixelSize);
        f.setWeight(QFont::Bold);
        return f;
    }

    QString m_text;
    QTimer m_tick;
    QTimer m_hide;
    QElapsedTimer m_clock;
    int m_pixelSize;
    int m_spokenStart = 0;
    int m_spokenEnd = 0;
    bool m_wordDriven = false;
};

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
    m.headerFontPx = qMax(22, qRound(m.screenH * 0.063));
    m.buttonIconSize = fullscreenActionIconSize(m.screenH);
    m.regularTextPx = qMax(16, qRound(m.screenH * 0.045));
    m.topSafeHeight = qRound(m.screenH * 0.20);
    m.bottomSafeHeight = qRound(m.screenH * 0.20);
    m.maxMiddleHeight = qMax(180, m.screenH - m.topSafeHeight - m.bottomSafeHeight);
    const int defaultMarginX = qMax(18, qRound(42 * 0.70));
    m.contentWidth = qMin(m.screenW - defaultMarginX * 2, qMax(640, qRound(m.screenW * 0.804)));
    return m;
}

class ButtonGlowController final : public QObject {
public:
    explicit ButtonGlowController(QPushButton *button, bool hoverGlowEnabled = true)
        : QObject(button), m_button(button), m_hoverGlowEnabled(hoverGlowEnabled)
    {
        if (m_button) {
            setObjectName(QStringLiteral("buttonGlowController"));
            m_button->setAttribute(Qt::WA_Hover, true);
            m_button->installEventFilter(this);
            updateEffect();
        }
    }

    void setStateGlow(const QColor &color, int blurRadius = 28)
    {
        m_stateGlowColor = color;
        m_stateGlowBlur = blurRadius;
        updateEffect();
    }

    void clearStateGlow()
    {
        m_stateGlowColor = QColor();
        updateEffect();
    }

    void setHoverGlowEnabled(bool enabled)
    {
        m_hoverGlowEnabled = enabled;
        updateEffect();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_button) {
            switch (event->type()) {
            case QEvent::Enter:
            case QEvent::HoverEnter:
                m_hovered = true;
                updateEffect();
                break;
            case QEvent::Leave:
            case QEvent::HoverLeave:
            case QEvent::Hide:
                m_hovered = false;
                updateEffect();
                break;
            case QEvent::EnabledChange:
                updateEffect();
                break;
            default:
                break;
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void updateEffect()
    {
        if (!m_button) return;

        QColor glowColor;
        int blurRadius = 28;

        if (m_stateGlowColor.isValid()) {
            glowColor = m_stateGlowColor;
            blurRadius = m_hovered ? m_stateGlowBlur + 6 : m_stateGlowBlur;
        } else if (m_hoverGlowEnabled && m_hovered && m_button->isEnabled()) {
            glowColor = QColor(255, 255, 255, 225);
            blurRadius = 28;
        }

        if (!glowColor.isValid()) {
            m_button->setGraphicsEffect(nullptr);
            return;
        }

        auto *effect = qobject_cast<QGraphicsDropShadowEffect *>(m_button->graphicsEffect());
        if (!effect) {
            effect = new QGraphicsDropShadowEffect(m_button);
            effect->setOffset(0, 0);
            m_button->setGraphicsEffect(effect);
        }
        effect->setBlurRadius(blurRadius);
        effect->setColor(glowColor);
    }

    QPointer<QPushButton> m_button;
    QColor m_stateGlowColor;
    int m_stateGlowBlur = 28;
    bool m_hoverGlowEnabled = true;
    bool m_hovered = false;
};

static QPushButton *makeFullscreenIconButton(const QString &iconPath, int iconSize, const QString &tip, QWidget *parent)
{
    auto *btn = new QPushButton(parent);
    if (!iconPath.isEmpty()) {
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(iconSize, iconSize))));
    }
    btn->setIconSize(QSize(iconSize, iconSize));
    const int box = iconSize + 12;
    btn->setFixedSize(box, box);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFocusPolicy(Qt::StrongFocus);
    btn->setAttribute(Qt::WA_AlwaysShowToolTips);
    btn->setToolTip(tip);
    if (isButtonIconResource(iconPath)) {
        // Keep the focus outline circular even if the button style changes.
        btn->setProperty("tvFocusRadius", box / 2.0);
        btn->setStyleSheet(QStringLiteral("QPushButton{background:transparent;border:0;padding:0;border-radius:50%;} QPushButton:hover{background:transparent;}"));
        new ButtonGlowController(btn, true);
    } else {
        btn->setStyleSheet(QString("QPushButton{background:transparent;border:0;padding:0;border-radius:%1px;} QPushButton:hover{background:rgba(255,255,255,0.12);}").arg(box / 2));
    }
    return btn;
}

static void applyProtocolButtonState(QPushButton *btn, const QString &iconPath, int iconSize,
                                     ProtocolState state, const QString &protocolLabel,
                                     const QString &unsupportedHint)
{
    if (!btn) return;
    auto *glowCtrl = static_cast<ButtonGlowController *>(
        btn->findChild<QObject *>(QStringLiteral("buttonGlowController"), Qt::FindDirectChildrenOnly));
    if (state == ProtocolState::Unsupported) {
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(iconSize, iconSize), QColor("#5a5a5a"))));
        if (glowCtrl) {
            glowCtrl->setHoverGlowEnabled(false);
            glowCtrl->clearStateGlow();
        } else {
            btn->setGraphicsEffect(nullptr);
        }
        btn->setCursor(Qt::ArrowCursor);
        btn->setToolTip(unsupportedHint);
    } else if (state == ProtocolState::Disabled) {
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(iconSize, iconSize), QColor("#ffffff"))));
        if (glowCtrl) {
            glowCtrl->setHoverGlowEnabled(true);
            glowCtrl->clearStateGlow();
        } else {
            btn->setGraphicsEffect(nullptr);
        }
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(QString("%1 is disabled — click to enable and scan").arg(protocolLabel));
    } else {
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(iconSize, iconSize), QColor("#69ff94"))));
        if (glowCtrl) {
            glowCtrl->setHoverGlowEnabled(true);
            glowCtrl->setStateGlow(QColor(105, 255, 148, 235), 28);
        } else {
            auto *glow = new QGraphicsDropShadowEffect(btn);
            glow->setBlurRadius(28);
            glow->setOffset(0, 0);
            glow->setColor(QColor(105, 255, 148, 235));
            btn->setGraphicsEffect(glow);
        }
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(QString("%1 is active — click to disable and disconnect %1 sensors").arg(protocolLabel));
    }
}

static QColor workoutPowerZoneColor(double fraction)
{
    if (fraction < 0.56) return QColor("#7c8ea6");
    if (fraction < 0.76) return QColor("#38a8ff");
    if (fraction < 0.91) return QColor("#35d07f");
    if (fraction < 1.06) return QColor("#f5bd4f");
    if (fraction < 1.21) return QColor("#ff8a3b");
    return QColor("#ff4f5e");
}

static double computeCyclingSpeedKmh(double powerWatts, double riderWeightKg)
{
    if (powerWatts <= 1.0) return 0.0;
    const double massKg = qBound(40.0, riderWeightKg, 200.0) + 8.5;
    const double rolling = 0.004 * massKg * 9.80665;
    const double aero = 0.5 * 1.225 * 0.32;
    const double effectivePower = powerWatts * 0.97;
    double v = 8.0;
    for (int iter = 0; iter < 12; ++iter) {
        const double f = aero * v * v * v + rolling * v - effectivePower;
        const double df = 3.0 * aero * v * v + rolling;
        if (df > 1e-6) v = qMax(0.1, v - f / df);
    }
    return v * 3.6;
}

class IntervalCountdownBar final : public QWidget {
public:
    explicit IntervalCountdownBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setFixedHeight(14);
    }

    void setState(double remainingFraction, const QColor &color)
    {
        m_fraction = qBound(0.0, remainingFraction, 1.0);
        m_color = color.isValid() ? color : QColor("#65d8ff");
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track(0.0, 0.0, width(), height());
        const qreal r = height() * 0.5;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 24));
        p.drawRoundedRect(track, r, r);

        const qreal fillW = track.width() * m_fraction;
        if (fillW > 2.0) {
            p.setBrush(m_color);
            p.drawRoundedRect(QRectF(0.0, 0.0, fillW, height()), r, r);
        }
    }

private:
    double m_fraction = 1.0;
    QColor m_color = QColor("#65d8ff");
};

class ActivityChartWidget final : public QWidget {
public:
    explicit ActivityChartWidget(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setMinimumHeight(210);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setPlan(const Workout &workout, int ftpWatts, int maxHrBpm, const TelemetryLineStyle &hrLineStyle = {}, const TelemetryLineStyle &powerLineStyle = {}, const TelemetryLineStyle &hrvLineStyle = {})
    {
        m_workout = workout;
        m_ftp = qMax(1, ftpWatts);
        m_maxHr = qBound(120, maxHrBpm, 240);
        m_hrLineStyle = hrLineStyle;
        m_powerLineStyle = powerLineStyle;
        m_hrvLineStyle = hrvLineStyle;
        update();
    }

    void setLiveTrace(const QList<ActivitySample> &samples, int elapsedSec, bool showPlayhead)
    {
        m_samples = samples;
        const int rawWindow = QSettings().value(QStringLiteral("presentation/dataSmoothingSeconds"), 3).toInt();
        const int window = rawWindow <= 0 ? 1 : qBound(2, rawWindow, 5);
        // Apply the same trailing moving-average window to every rendered telemetry trace.
        // Work on the chart's private copy: stored activity samples and FIT exports stay raw.
        const QList<ActivitySample> rawSamples = samples;
        for (int i = 0; i < m_samples.size(); ++i) {
            double powerSum = 0.0;
            int powerCount = 0;
            double hrSum = 0.0;
            int hrCount = 0;
            const int first = qMax(0, i - window + 1);
            for (int j = first; j <= i; ++j) {
                const auto &sample = rawSamples[j];
                if (sample.hasPower) {
                    powerSum += sample.powerWatts;
                    ++powerCount;
                }
                if (sample.hasHeartRate && sample.heartRateBpm > 0) {
                    hrSum += sample.heartRateBpm;
                    ++hrCount;
                }
            }
            if (powerCount > 0) m_samples[i].powerWatts = powerSum / powerCount;
            if (hrCount > 0) m_samples[i].heartRateBpm = qRound(hrSum / hrCount);
        }
        m_elapsedSec = qMax(0, elapsedSec);
        m_showPlayhead = showPlayhead;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const int leftMargin = 54;
        const int rightMargin = 54;
        const int topMargin = 16;
        const int bottomMargin = 20;
        const QRectF area = QRectF(rect()).adjusted(leftMargin, topMargin, -rightMargin, -bottomMargin);
        if (area.width() <= 20 || area.height() <= 20) return;

        double maxWatts = qMax(300.0, m_ftp * 1.25);
        for (const auto &v : m_workout.intervals) {
            maxWatts = qMax(maxWatts, qMax(v.startPowerFraction, v.endPowerFraction) * m_ftp * 1.12);
        }
        for (const auto &s : m_samples) {
            if (s.hasPower) maxWatts = qMax(maxWatts, s.powerWatts * 1.10);
        }
        const int maxScaleWatts = qMax(300, static_cast<int>(std::ceil(maxWatts / 100.0)) * 100);

        p.setPen(QPen(QColor(255, 255, 255, 26), 1));
        for (int i = 0; i <= 2; ++i) {
            const qreal y = area.bottom() - i * area.height() / 2.0;
            p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        }

        if (m_ftp <= maxScaleWatts) {
            const qreal ftpY = area.bottom() - area.height() * (static_cast<double>(m_ftp) / maxScaleWatts);
            p.setPen(QPen(QColor(255, 255, 255, 65), 1, Qt::DashLine));
            p.drawLine(QPointF(area.left(), ftpY), QPointF(area.right(), ftpY));
        }

        QFont axisFont = font();
        axisFont.setFamily(QStringLiteral("Inter"));
        axisFont.setPixelSize(12);
        axisFont.setWeight(QFont::DemiBold);
        p.setFont(axisFont);

        p.setPen(QColor(214, 222, 235, 190));
        p.drawText(QRectF(0, area.top() - 10, leftMargin - 8, 20), Qt::AlignRight | Qt::AlignVCenter, QString("%1 W").arg(maxScaleWatts));
        p.drawText(QRectF(0, area.center().y() - 10, leftMargin - 8, 20), Qt::AlignRight | Qt::AlignVCenter, QString("%1 W").arg(maxScaleWatts / 2));
        p.drawText(QRectF(0, area.bottom() - 10, leftMargin - 8, 20), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("0 W"));

        p.setPen(QColor(255, 110, 128, 190));
        p.drawText(QRectF(area.right() + 8, area.top() - 10, rightMargin - 10, 20), Qt::AlignLeft | Qt::AlignVCenter, QString("%1 bpm").arg(m_maxHr));
        p.drawText(QRectF(area.right() + 8, area.bottom() - 10, rightMargin - 10, 20), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("40 bpm"));

        int total = 0;
        for (const auto &v : m_workout.intervals) total += qMax(1, v.durationSeconds);
        if (total <= 0) total = qMax(1, m_elapsedSec);

        // Planned workout zone bars and ramps.
        qreal x = area.left();
        const qreal gap = 2.0;
        for (const auto &v : m_workout.intervals) {
            const qreal w = area.width() * qMax(1, v.durationSeconds) / static_cast<qreal>(total);
            const qreal barW = qMax(1.5, w - gap);
            const qreal hStart = area.height() * qBound(0.04, (v.startPowerFraction * m_ftp) / maxScaleWatts, 1.0);
            const qreal hEnd = area.height() * qBound(0.04, (v.endPowerFraction * m_ftp) / maxScaleWatts, 1.0);
            const qreal yStart = area.bottom() - hStart;
            const qreal yEnd = area.bottom() - hEnd;
            QColor fill = workoutPowerZoneColor((v.startPowerFraction + v.endPowerFraction) * 0.5);
            fill.setAlpha(155);

            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            QPolygonF poly;
            poly << QPointF(x, area.bottom())
                 << QPointF(x, yStart)
                 << QPointF(x + barW, yEnd)
                 << QPointF(x + barW, area.bottom());
            p.drawPolygon(poly);
            x += w;
        }

        // Optional HR trace uses the reusable user-configured telemetry line style.
        if (m_hrLineStyle.enabled && !m_samples.isEmpty()) {
            QPainterPath hrPath;
            bool hrStarted = false;
            const double minHr = 40.0;
            const double hrSpan = qMax(40.0, static_cast<double>(m_maxHr) - minHr);
            for (const auto &s : m_samples) {
                if (!s.hasHeartRate || s.heartRateBpm <= 0) {
                    hrStarted = false;
                    continue;
                }
                const qreal sx = area.left() + area.width() * qBound(0.0, static_cast<double>(s.elapsedSec) / total, 1.0);
                const qreal normHr = qBound(0.0, (static_cast<double>(s.heartRateBpm) - minHr) / hrSpan, 1.0);
                const qreal sy = area.bottom() - area.height() * normHr;
                if (!hrStarted) {
                    hrPath.moveTo(sx, sy);
                    hrStarted = true;
                } else {
                    hrPath.lineTo(sx, sy);
                }
            }
            if (!hrPath.isEmpty()) {
                const qreal hrWidth = m_hrLineStyle.size == QStringLiteral("thick") ? 4.2
                    : (m_hrLineStyle.size == QStringLiteral("medium") ? 3.0 : 1.8);
                Qt::PenStyle penStyle = Qt::DotLine;
                if (m_hrLineStyle.style == QStringLiteral("solid")) penStyle = Qt::SolidLine;
                else if (m_hrLineStyle.style == QStringLiteral("dashed")) penStyle = Qt::DashLine;
                QPen hrPen(QColor(m_hrLineStyle.color), hrWidth, penStyle, Qt::RoundCap, Qt::RoundJoin);
                p.setPen(hrPen);
                p.setBrush(Qt::NoBrush);
                p.drawPath(hrPath);
            }

        }

        // HRV is derived only from actual RR-interval telemetry; no data means no trace.
        if (m_hrvLineStyle.enabled && !m_samples.isEmpty()) {
            QPainterPath hrvPath;
            bool hrvStarted = false;
            QList<double> rrHistory;
            for (const auto &s : m_samples) {
                for (double rr : s.rrIntervalsMs) {
                    if (rr >= 250.0 && rr <= 2500.0)
                        rrHistory.append(rr);
                }
                while (rrHistory.size() > 60) rrHistory.removeFirst();
                if (rrHistory.size() < 2) {
                    hrvStarted = false;
                    continue;
                }
                double squaredDiffSum = 0.0;
                for (int i = 1; i < rrHistory.size(); ++i) {
                    const double diff = rrHistory.at(i) - rrHistory.at(i - 1);
                    squaredDiffSum += diff * diff;
                }
                const double rmssd = std::sqrt(squaredDiffSum / (rrHistory.size() - 1));
                if (!std::isfinite(rmssd)) { hrvStarted = false; continue; }
                const qreal sx = area.left() + area.width() * qBound(0.0, static_cast<double>(s.elapsedSec) / total, 1.0);
                const qreal normRr = qBound(0.0, rmssd / 200.0, 1.0);
                const qreal sy = area.bottom() - area.height() * normRr;
                if (!hrvStarted) { hrvPath.moveTo(sx, sy); hrvStarted = true; }
                else hrvPath.lineTo(sx, sy);
            }
            if (!hrvPath.isEmpty()) {
                const qreal width = m_hrvLineStyle.size == QStringLiteral("thick") ? 4.2
                    : (m_hrvLineStyle.size == QStringLiteral("medium") ? 3.0 : 1.8);
                Qt::PenStyle style = Qt::SolidLine;
                if (m_hrvLineStyle.style == QStringLiteral("dotted")) style = Qt::DotLine;
                else if (m_hrvLineStyle.style == QStringLiteral("dashed")) style = Qt::DashLine;
                p.setPen(QPen(QColor(m_hrvLineStyle.color), width, style, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                p.drawPath(hrvPath);
            }
        }

        // Watts is independent and remains visible when HR is disabled.
        if (m_powerLineStyle.enabled && !m_samples.isEmpty()) {
            QPainterPath pwrPath;
            bool pwrStarted = false;
            for (const auto &s : m_samples) {
                const qreal sx = area.left() + area.width() * qBound(0.0, static_cast<double>(s.elapsedSec) / total, 1.0);
                const qreal normPwr = qBound(0.0, s.powerWatts / maxScaleWatts, 1.0);
                const qreal sy = area.bottom() - area.height() * normPwr;
                if (!pwrStarted) {
                    pwrPath.moveTo(sx, sy);
                    pwrStarted = true;
                } else {
                    pwrPath.lineTo(sx, sy);
                }
            }
            if (!pwrPath.isEmpty()) {
                const qreal wattsWidth = m_powerLineStyle.size == QStringLiteral("thick") ? 4.2
                    : (m_powerLineStyle.size == QStringLiteral("thin") ? 1.8 : 3.0);
                Qt::PenStyle wattsPenStyle = Qt::SolidLine;
                if (m_powerLineStyle.style == QStringLiteral("dotted")) wattsPenStyle = Qt::DotLine;
                else if (m_powerLineStyle.style == QStringLiteral("dashed")) wattsPenStyle = Qt::DashLine;
                p.setPen(QPen(QColor(m_powerLineStyle.color), wattsWidth, wattsPenStyle, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                p.drawPath(pwrPath);
            }
        }

        // Moving vertical gray playhead line.
        if (m_showPlayhead && total > 0) {
            const qreal playX = area.left() + area.width() * qBound(0.0, static_cast<double>(m_elapsedSec) / total, 1.0);
            p.setPen(QPen(QColor(210, 220, 234, 215), 2.5));
            p.drawLine(QPointF(playX, area.top() - 4), QPointF(playX, area.bottom()));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(210, 220, 234, 235));
            p.drawEllipse(QPointF(playX, area.top() - 4), 4.5, 4.5);
        }
    }

private:
    Workout m_workout;
    int m_ftp = 200;
    int m_maxHr = 180;
    TelemetryLineStyle m_hrLineStyle;
    TelemetryLineStyle m_powerLineStyle;
    TelemetryLineStyle m_hrvLineStyle;
    QList<ActivitySample> m_samples;
    int m_elapsedSec = 0;
    bool m_showPlayhead = true;
};

struct WorkoutPowerMetrics {
    double normalizedPowerWatts = 0.0;
    double intensityFactor = 0.0;
    double tss = 0.0;
};

static WorkoutPowerMetrics computeWorkoutPowerMetrics(const Workout &workout, int ftpWatts)
{
    WorkoutPowerMetrics metrics;
    const int safeFtp = qMax(1, ftpWatts);
    if (workout.intervals.isEmpty() || workout.durationSeconds <= 0) return metrics;

    QList<double> samples;
    samples.reserve(workout.durationSeconds);
    for (const auto &iv : workout.intervals) {
        const int dur = qMax(0, iv.durationSeconds);
        for (int s = 0; s < dur; ++s) {
            const double t = (dur > 1) ? static_cast<double>(s) / static_cast<double>(dur - 1) : 0.0;
            const double frac = iv.startPowerFraction + (iv.endPowerFraction - iv.startPowerFraction) * t;
            samples.append(qMax(0.0, frac * safeFtp));
        }
    }
    if (samples.isEmpty()) return metrics;

    double np = 0.0;
    if (samples.size() >= 30) {
        double windowSum = 0.0;
        for (int i = 0; i < 30; ++i) windowSum += samples[i];
        double sumFourth = std::pow(windowSum / 30.0, 4.0);
        int count = 1;
        for (int i = 30; i < samples.size(); ++i) {
            windowSum += samples[i] - samples[i - 30];
            const double avg30 = windowSum / 30.0;
            sumFourth += std::pow(avg30, 4.0);
            ++count;
        }
        np = std::pow(sumFourth / static_cast<double>(count), 0.25);
    } else {
        double total = 0.0;
        for (double w : samples) total += w;
        np = total / static_cast<double>(samples.size());
    }

    metrics.normalizedPowerWatts = np;
    metrics.intensityFactor = np / static_cast<double>(safeFtp);
    metrics.tss = (static_cast<double>(samples.size()) * np * metrics.intensityFactor)
                / (static_cast<double>(safeFtp) * 3600.0) * 100.0;
    return metrics;
}

class WorkoutProfileWidget final : public QWidget {
public:
    explicit WorkoutProfileWidget(QWidget *parent=nullptr):QWidget(parent){setMinimumHeight(230);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
    void setAmbientMode(bool enabled)
    {
        m_ambientMode = enabled;
        setAttribute(Qt::WA_TranslucentBackground, enabled);
        update();
    }
    void setWorkout(const Workout &workout,int ftp){m_workout=workout;m_ftp=qMax(1,ftp);update();}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (!m_ambientMode) {
            p.fillRect(rect(), QColor("#191e26"));
        }
        const int leftMargin = m_ambientMode ? 54 : 28;
        const int bottomMargin = m_ambientMode ? 18 : 28;
        const QRectF area = QRectF(rect()).adjusted(leftMargin, 18, -12, -bottomMargin);
        if (area.width() <= 10 || area.height() <= 10) return;

        double maxFrac = 1.0;
        for (const auto &v : m_workout.intervals) {
            maxFrac = qMax(maxFrac, qMax(v.startPowerFraction, v.endPowerFraction));
        }
        const int maxScaleWatts = m_ambientMode
            ? qMax(300, static_cast<int>(std::ceil((maxFrac * m_ftp * 1.12) / 100.0)) * 100)
            : m_ftp;

        p.setPen(QPen(m_ambientMode ? QColor(255, 255, 255, 28) : QColor("#303a49"), 1));
        for (int i = 0; i <= (m_ambientMode ? 2 : 3); ++i) {
            const qreal denom = m_ambientMode ? 2.0 : 3.0;
            const qreal y = area.bottom() - i * area.height() / denom;
            p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        }

        if (m_ambientMode && m_ftp <= maxScaleWatts) {
            const qreal ftpY = area.bottom() - area.height() * (static_cast<double>(m_ftp) / maxScaleWatts);
            QPen ftpPen(QColor(255, 255, 255, 65), 1, Qt::DashLine);
            p.setPen(ftpPen);
            p.drawLine(QPointF(area.left(), ftpY), QPointF(area.right(), ftpY));
        }

        p.setPen(m_ambientMode ? QColor(214, 222, 235, 190) : QColor("#9aa6b5"));
        QFont axisFont = font();
        axisFont.setPixelSize(m_ambientMode ? 13 : 11);
        axisFont.setWeight(QFont::DemiBold);
        p.setFont(axisFont);
        if (m_ambientMode) {
            p.drawText(QRectF(0, area.top() - 10, leftMargin - 8, 20), Qt::AlignRight | Qt::AlignVCenter, QString("%1 W").arg(maxScaleWatts));
            p.drawText(QRectF(0, area.center().y() - 10, leftMargin - 8, 20), Qt::AlignRight | Qt::AlignVCenter, QString("%1 W").arg(maxScaleWatts / 2));
            p.drawText(QRectF(0, area.bottom() - 10, leftMargin - 8, 20), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("0 W"));
        } else {
            p.drawText(QRectF(0, area.top() - 12, 26, 18), Qt::AlignRight | Qt::AlignVCenter, "500");
            p.drawText(QRectF(0, area.bottom() - 10, 26, 18), Qt::AlignRight | Qt::AlignVCenter, "0");
        }

        if (m_workout.intervals.isEmpty()) return;
        int total = 0;
        for (const auto &v : m_workout.intervals) total += qMax(1, v.durationSeconds);

        qreal x = area.left();
        const qreal gap = m_ambientMode ? 2.5 : 3.0;
        const QColor legacyColors[] = {QColor("#344155"),QColor("#24495a"),QColor("#24483d"),QColor("#5a4827"),QColor("#59392f"),QColor("#343d60")};
        for (int i = 0; i < m_workout.intervals.size(); ++i) {
            const auto &v = m_workout.intervals.at(i);
            const qreal w = area.width() * qMax(1, v.durationSeconds) / qMax(1, total);
            const qreal barW = qMax(2.0, w - gap);

            if (m_ambientMode) {
                const double startW = v.startPowerFraction * m_ftp;
                const double endW = v.endPowerFraction * m_ftp;
                const qreal hStart = area.height() * qBound(0.04, startW / maxScaleWatts, 1.0);
                const qreal hEnd = area.height() * qBound(0.04, endW / maxScaleWatts, 1.0);
                const qreal yStart = area.bottom() - hStart;
                const qreal yEnd = area.bottom() - hEnd;
                const QColor fill = workoutPowerZoneColor((v.startPowerFraction + v.endPowerFraction) * 0.5);

                p.setPen(Qt::NoPen);
                p.setBrush(fill);
                if (qFuzzyCompare(yStart, yEnd) && barW >= 8.0) {
                    QPainterPath path;
                    const qreal r = qMin(6.0, barW * 0.35);
                    path.moveTo(x, area.bottom());
                    path.lineTo(x, yStart + r);
                    path.quadTo(x, yStart, x + r, yStart);
                    path.lineTo(x + barW - r, yStart);
                    path.quadTo(x + barW, yStart, x + barW, yStart + r);
                    path.lineTo(x + barW, area.bottom());
                    path.closeSubpath();
                    p.drawPath(path);
                } else {
                    QPolygonF poly;
                    poly << QPointF(x, area.bottom())
                         << QPointF(x, yStart)
                         << QPointF(x + barW, yEnd)
                         << QPointF(x + barW, area.bottom());
                    p.drawPolygon(poly);
                }
            } else {
                const qreal fraction = qMax(v.startPowerFraction, v.endPowerFraction);
                const qreal h = area.height() * qBound(0.06, fraction, 1.0);
                QRectF bar(x, area.bottom() - h, barW, h);
                p.setPen(Qt::NoPen);
                p.setBrush(legacyColors[i % 6]);
                p.drawRoundedRect(bar, 5, 5);
                if (w > 35) {
                    p.setPen(QColor("#d2dbe8"));
                    p.setFont(QFont(QStringLiteral("Inter"), 8, QFont::DemiBold));
                    p.drawText(QRectF(x, area.bottom() + 5, w, 16), Qt::AlignHCenter, QString::number(qRound(v.endPowerFraction * m_ftp)) + " W");
                }
            }
            x += w;
        }
    }
private:
    Workout m_workout;
    int m_ftp=200;
    bool m_ambientMode = false;
};

struct FullscreenMetrics;
static FullscreenMetrics computeFullscreenMetrics(QWidget *reference);
static QPushButton *makeFullscreenIconButton(const QString &iconPath, int iconSize, const QString &tip, QWidget *parent);

class DeviceStatusStrip final : public QWidget {
public:
    explicit DeviceStatusStrip(int iconSize, int fontPx, QWidget *parent = nullptr)
        : QWidget(parent), m_iconSize(iconSize), m_fontPx(fontPx)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setStyleSheet(QStringLiteral("background:transparent;"));

        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(qMax(14, qRound(iconSize * 0.42)));

        auto makeIconLabel = [this, iconSize](const QString &tip) {
            auto *lbl = new QLabel(this);
            lbl->setFixedSize(iconSize + 10, iconSize + 10);
            lbl->setAlignment(Qt::AlignCenter);
            lbl->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
            lbl->setToolTip(tip);
            return lbl;
        };
        auto makeValueLabel = [this, fontPx]() {
            auto *lbl = new QLabel(this);
            lbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;").arg(fontPx));
            lbl->hide();
            return lbl;
        };
        auto addGroup = [layout, this](QLabel *icon, QLabel *value = nullptr) {
            auto *group = new QHBoxLayout();
            group->setContentsMargins(0, 0, 0, 0);
            group->setSpacing(qMax(6, qRound(m_iconSize * 0.16)));
            group->addWidget(icon, 0, Qt::AlignVCenter);
            if (value) group->addWidget(value, 0, Qt::AlignVCenter);
            layout->addLayout(group);
        };

        m_hrIcon = makeIconLabel(QStringLiteral("Heart rate sensor"));
        m_hrValue = makeValueLabel();
        addGroup(m_hrIcon, m_hrValue);

        m_powerIcon = makeIconLabel(QStringLiteral("Power meter"));
        m_powerValue = makeValueLabel();
        addGroup(m_powerIcon, m_powerValue);

        m_cadenceIcon = makeIconLabel(QStringLiteral("Cadence sensor"));
        m_cadenceValue = makeValueLabel();
        addGroup(m_cadenceIcon, m_cadenceValue);

        m_trainerIcon = makeIconLabel(QStringLiteral("Smart trainer"));
        addGroup(m_trainerIcon);

        m_hrBeatTimer = new QTimer(this);
        m_hrPulseOffTimer = new QTimer(this);
        m_hrPulseOffTimer->setSingleShot(true);
        connect(m_hrPulseOffTimer, &QTimer::timeout, this, [this] {
            setHeartBeatVisual(false);
        });
        connect(m_hrBeatTimer, &QTimer::timeout, this, [this] {
            if (!m_hrConnected || m_currentHrBpm <= 0) {
                m_hrBeatTimer->stop();
                setHeartBeatVisual(false);
                return;
            }
            setHeartBeatVisual(true);
            m_hrPulseOffTimer->start(qMin(180, qMax(80, m_hrBeatTimer->interval() / 3)));
        });

        applyStaticState(m_powerIcon, QStringLiteral(":/icons/power.png"), false, QColor("#f5c451"), QColor(245, 196, 81, 225));
        applyStaticState(m_cadenceIcon, QStringLiteral(":/icons/cadence.png"), false, QColor("#65d8ff"), QColor(101, 216, 255, 225));
        applyStaticState(m_trainerIcon, QStringLiteral(":/icons/trainer.png"), false, QColor("#69ff94"), QColor(105, 255, 148, 225));
        setHeartBeatVisual(false);
    }

    void updateStatus(bool hrConnected, bool powerConnected, bool cadenceConnected, bool trainerConnected,
                      const WorkoutTelemetry &telemetry, const QColor &hrZoneColor)
    {
        m_hrConnected = hrConnected;
        if (hrConnected) {
            int bpm = 0;
            if (telemetry.heartRateAvailable && telemetry.heartRateBpm > 0) {
                const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
                m_hrSamples.append(qMakePair(nowMs, telemetry.heartRateBpm));
                while (!m_hrSamples.isEmpty() && nowMs - m_hrSamples.first().first > 2000)
                    m_hrSamples.removeFirst();
                int total = 0;
                for (const auto &sample : m_hrSamples) total += sample.second;
                bpm = m_hrSamples.isEmpty() ? telemetry.heartRateBpm : qRound(double(total) / m_hrSamples.size());
            } else {
                m_hrSamples.clear();
            }
            const QColor activeColor = (telemetry.heartRateAvailable && bpm > 0) ? hrZoneColor : QColor("#ff4f6d");
            m_activeHrColor = activeColor;
            m_hrValue->setText(QString("%1 bpm").arg(bpm));
            m_hrValue->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;").arg(m_fontPx).arg(activeColor.name()));
            m_hrValue->show();
            m_hrIcon->setToolTip(QString("Heart rate connected (%1 bpm)").arg(bpm));

            if (telemetry.heartRateAvailable && bpm > 0) {
                m_currentHrBpm = qBound(30, bpm, 220);
                const int intervalMs = qRound(60000.0 / m_currentHrBpm);
                const bool wasActive = m_hrBeatTimer->isActive();
                m_hrBeatTimer->setInterval(intervalMs);
                if (!wasActive) {
                    setHeartBeatVisual(true);
                    m_hrPulseOffTimer->start(qMin(180, qMax(80, intervalMs / 3)));
                    m_hrBeatTimer->start();
                }
            } else {
                m_currentHrBpm = 0;
                m_hrBeatTimer->stop();
                m_hrPulseOffTimer->stop();
                setHeartBeatVisual(true);
            }
        } else {
            m_currentHrBpm = 0;
            m_hrBeatTimer->stop();
            m_hrPulseOffTimer->stop();
            m_hrValue->hide();
            m_hrIcon->setToolTip(QStringLiteral("Heart rate not connected"));
            setHeartBeatVisual(false);
        }

        if (powerConnected != m_powerConnected || !m_initialized) {
            m_powerConnected = powerConnected;
            applyStaticState(m_powerIcon, QStringLiteral(":/icons/power.png"), powerConnected, QColor("#f5c451"), QColor(245, 196, 81, 225));
        }
        if (powerConnected) {
            const int watts = telemetry.powerAvailable ? qRound(telemetry.powerWatts) : 0;
            m_powerValue->setText(QString("%1 W").arg(watts));
            m_powerValue->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#f5c451;background:transparent;").arg(m_fontPx));
            m_powerValue->show();
            m_powerIcon->setToolTip(QString("Power meter connected (%1 W)").arg(watts));
        } else {
            m_powerValue->hide();
            m_powerIcon->setToolTip(QStringLiteral("Power meter not connected"));
        }

        if (cadenceConnected != m_cadenceConnected || !m_initialized) {
            m_cadenceConnected = cadenceConnected;
            applyStaticState(m_cadenceIcon, QStringLiteral(":/icons/cadence.png"), cadenceConnected, QColor("#65d8ff"), QColor(101, 216, 255, 225));
        }
        if (cadenceConnected) {
            const int rpm = telemetry.cadenceAvailable ? telemetry.cadenceRpm : 0;
            m_cadenceValue->setText(QString("%1 rpm").arg(rpm));
            m_cadenceValue->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#65d8ff;background:transparent;").arg(m_fontPx));
            m_cadenceValue->show();
            m_cadenceIcon->setToolTip(QString("Cadence sensor connected (%1 rpm)").arg(rpm));
        } else {
            m_cadenceValue->hide();
            m_cadenceIcon->setToolTip(QStringLiteral("Cadence sensor not connected"));
        }

        if (trainerConnected != m_trainerConnected || !m_initialized) {
            m_trainerConnected = trainerConnected;
            applyStaticState(m_trainerIcon, QStringLiteral(":/icons/trainer.png"), trainerConnected, QColor("#69ff94"), QColor(105, 255, 148, 225));
        }
        m_trainerIcon->setToolTip(trainerConnected ? QStringLiteral("Trainer connected") : QStringLiteral("Trainer not connected"));

        m_initialized = true;
    }

private:
    void setHeartBeatVisual(bool beat)
    {
        if (!m_hrIcon) return;
        if (!m_hrConnected) {
            m_hrIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(m_iconSize, m_iconSize), QColor("#5a5a5a")));
            m_hrIcon->setGraphicsEffect(nullptr);
            return;
        }
        if (beat) {
            m_hrIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(m_iconSize, m_iconSize), m_activeHrColor));
            auto *glow = qobject_cast<QGraphicsDropShadowEffect *>(m_hrIcon->graphicsEffect());
            if (!glow) {
                glow = new QGraphicsDropShadowEffect(m_hrIcon);
                glow->setOffset(0, 0);
                m_hrIcon->setGraphicsEffect(glow);
            }
            glow->setBlurRadius(24);
            QColor glowColor = m_activeHrColor;
            glowColor.setAlpha(235);
            glow->setColor(glowColor);
        } else {
            m_hrIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(m_iconSize, m_iconSize), m_activeHrColor.darker(165)));
            m_hrIcon->setGraphicsEffect(nullptr);
        }
    }

    void applyStaticState(QLabel *iconLabel, const QString &iconPath, bool active,
                          const QColor &activeColor, const QColor &glowColor)
    {
        if (!iconLabel) return;
        if (active) {
            iconLabel->setPixmap(tintedIconPixmap(iconPath, QSize(m_iconSize, m_iconSize), activeColor));
            auto *glow = qobject_cast<QGraphicsDropShadowEffect *>(iconLabel->graphicsEffect());
            if (!glow) {
                glow = new QGraphicsDropShadowEffect(iconLabel);
                glow->setOffset(0, 0);
                iconLabel->setGraphicsEffect(glow);
            }
            glow->setBlurRadius(22);
            glow->setColor(glowColor);
        } else {
            iconLabel->setPixmap(tintedIconPixmap(iconPath, QSize(m_iconSize, m_iconSize), QColor("#5a5a5a")));
            iconLabel->setGraphicsEffect(nullptr);
        }
    }

    int m_iconSize = 42;
    int m_fontPx = 28;
    bool m_initialized = false;
    bool m_hrConnected = false;
    bool m_powerConnected = false;
    bool m_cadenceConnected = false;
    bool m_trainerConnected = false;
    int m_currentHrBpm = 0;
    QList<QPair<qint64, int>> m_hrSamples;
    QColor m_activeHrColor = QColor("#ff4f6d");
    QLabel *m_hrIcon = nullptr;
    QLabel *m_hrValue = nullptr;
    QLabel *m_powerIcon = nullptr;
    QLabel *m_powerValue = nullptr;
    QLabel *m_cadenceIcon = nullptr;
    QLabel *m_cadenceValue = nullptr;
    QLabel *m_trainerIcon = nullptr;
    QTimer *m_hrBeatTimer = nullptr;
    QTimer *m_hrPulseOffTimer = nullptr;
};

class WorkoutRowDelegate final : public QStyledItemDelegate {
public:
    WorkoutRowDelegate(QTableWidget *table, int fontPx)
        : QStyledItemDelegate(table), m_table(table), m_fontPx(fontPx)
    {}

    bool setHoveredRow(int row)
    {
        if (m_hoveredRow == row) return false;
        m_hoveredRow = row;
        return true;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const bool hovered = (index.row() == m_hoveredRow);
        QWidget *focusedWidget = QApplication::focusWidget();
        const bool tableHasFocus = m_table && focusedWidget &&
            (focusedWidget == m_table || m_table->isAncestorOf(focusedWidget));
        const bool activeRow = tableHasFocus && m_table->currentRow() == index.row();

        if (hovered || activeRow) {
            painter->save();
            painter->setClipRect(option.rect);
            const int vpWidth = m_table && m_table->viewport() ? m_table->viewport()->width() : option.rect.width();
            const QRectF pillRect(2.0, option.rect.top() + 6.0, qMax(10, vpWidth - 4), qMax(10, option.rect.height() - 12));
            painter->setPen(QPen(activeRow ? QColor("#65d8ff") : QColor(255, 255, 255, 78), activeRow ? 2.0 : 1.0));
            painter->setBrush(activeRow ? QColor(101, 216, 255, 18) : QColor(255, 255, 255, 28));
            painter->drawRoundedRect(pillRect, 18.0, 18.0);
            painter->restore();
        }

        if (m_table && m_table->cellWidget(index.row(), index.column()) != nullptr) {
            painter->restore();
            return;
        }

        QFont font = option.font;
        font.setPixelSize(m_fontPx);
        font.setWeight(index.column() == 1 ? QFont::Bold : QFont::DemiBold);
        painter->setFont(font);

        QColor textColor;
        if (hovered) {
            textColor = (index.column() == 1) ? QColor("#ffffff") : QColor("#dbeafe");
        } else {
            textColor = (index.column() == 1) ? QColor("#eef2f8") : QColor("#9ea9ba");
        }
        painter->setPen(textColor);

        const int padX = 24;
        const QRect textRect = option.rect.adjusted(padX, 6, -padX, -6);
        const Qt::Alignment align = (index.column() == 1)
            ? (Qt::AlignLeft | Qt::AlignVCenter)
            : (Qt::AlignRight | Qt::AlignVCenter);
        const QString text = QFontMetrics(font).elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, textRect.width());
        painter->drawText(textRect, align | Qt::TextSingleLine, text);

        painter->restore();
    }

private:
    QTableWidget *m_table = nullptr;
    int m_fontPx = 32;
    int m_hoveredRow = -1;
};

class WorkoutTableHoverFilter final : public QObject {
public:
    WorkoutTableHoverFilter(QTableWidget *table, WorkoutRowDelegate *delegate)
        : QObject(table), m_table(table), m_delegate(delegate)
    {}

    void updateFromGlobalCursor()
    {
        if (!m_table || !m_table->viewport() || !m_delegate) return;
        const QPoint localPos = m_table->viewport()->mapFromGlobal(QCursor::pos());
        const int row = m_table->viewport()->rect().contains(localPos) ? m_table->rowAt(localPos.y()) : -1;
        if (m_delegate->setHoveredRow(row)) m_table->viewport()->update();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (m_table && watched == m_table->viewport() && m_delegate) {
            if (event->type() == QEvent::MouseMove || event->type() == QEvent::HoverMove) {
                const QPoint pos = (event->type() == QEvent::MouseMove)
                    ? static_cast<QMouseEvent *>(event)->pos()
                    : static_cast<QHoverEvent *>(event)->position().toPoint();
                if (m_delegate->setHoveredRow(m_table->rowAt(pos.y()))) {
                    m_table->viewport()->update();
                }
            } else if (event->type() == QEvent::Leave || event->type() == QEvent::HoverLeave) {
                const QPoint localPos = m_table->viewport()->mapFromGlobal(QCursor::pos());
                if (!m_table->viewport()->rect().contains(localPos)) {
                    if (m_delegate->setHoveredRow(-1)) {
                        m_table->viewport()->update();
                    }
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QTableWidget *m_table = nullptr;
    WorkoutRowDelegate *m_delegate = nullptr;
};

static QColor heartRateZoneColor(int bpm);

class CountdownOverlay final : public QWidget {
public:
    explicit CountdownOverlay(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAttribute(Qt::WA_StyledBackground, false);
        setAttribute(Qt::WA_NoSystemBackground, true);
        // While visible, remote/keyboard navigation must not reach the HUD
        // controls underneath the countdown or FINISH banner.
        setProperty("tvModal", true);
        hide();
    }

    void setCount(int value)
    {
        m_text = QString::number(value);
        update();
    }

    void setText(const QString &text)
    {
        m_text = text;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        // 30% semi-transparent dark backdrop over the blurred activity screen.
        p.fillRect(rect(), QColor(0, 0, 0, qRound(255.0 * 0.30)));

        const int numPx = m_text.size() > 2
            ? qMax(48, qRound(height() * 0.22))
            : qMax(72, qRound(height() * 0.40));
        QFont f = font();
        f.setFamily(QStringLiteral("Inter"));
        f.setWeight(QFont::ExtraBold);
        f.setPixelSize(numPx);
        p.setFont(f);

        // 10% transparency (90% opacity), with no shadow underneath.
        p.setPen(QColor(255, 255, 255, qRound(255.0 * 0.90)));
        p.drawText(rect(), Qt::AlignCenter, m_text);
    }

private:
    QString m_text = QStringLiteral("3");
};

static void setWidgetBlurred(QWidget *target, int screenH, bool blurred)
{
    if (!target) return;
    if (!blurred) {
        target->setGraphicsEffect(nullptr);
        return;
    }
    auto *blur = new QGraphicsBlurEffect(target);
    blur->setBlurHints(QGraphicsBlurEffect::PerformanceHint);
    blur->setBlurRadius(qBound(12.0, screenH * 0.018, 28.0));
    target->setGraphicsEffect(blur);
}

static void showAppError(QWidget *parent, const QString &title, const QString &message);
static void showAppNotice(QWidget *parent, const QString &title, const QString &message);

class ConfirmOverlay final : public QWidget {
public:
    ConfirmOverlay(int buttonIconSize, int screenH, QWidget *parent,
                   const std::function<void()> &onConfirm = {},
                   const std::function<void()> &onCancel = {})
        : QWidget(parent), m_onConfirm(onConfirm), m_onCancel(onCancel)
    {
        setAttribute(Qt::WA_StyledBackground, false);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setProperty("tvModal", true);

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(42, 42, 42, 42);
        root->setAlignment(Qt::AlignCenter);

        const int textPx = qMax(24, qRound(screenH * 0.042));
        const int cardRadius = qBound(22, qRound(screenH * 0.032), 40);

        auto *card = new QFrame(this);
        card->setObjectName(QStringLiteral("confirmCard"));
        card->setStyleSheet(QString(
            "QFrame#confirmCard{background:rgba(16,16,16,215);border:1px solid rgba(255,255,255,48);border-radius:%1px;}")
            .arg(cardRadius));
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(42, 34, 42, 34);
        cl->setSpacing(qMax(24, qRound(screenH * 0.032)));

        m_promptLbl = new QLabel(card);
        m_promptLbl->setAlignment(Qt::AlignCenter);
        m_promptLbl->setWordWrap(true);
        m_promptLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#ffffff;background:transparent;border:0;").arg(textPx));
        cl->addWidget(m_promptLbl);

        auto *btnRow = new QHBoxLayout();
        btnRow->setSpacing(qMax(36, qRound(buttonIconSize * 0.65)));
        btnRow->setAlignment(Qt::AlignCenter);

        auto makeConfirmBtn = [&](const QString &iconPath, const QColor &tint, const QColor &glowColor, const QString &tip) {
            auto *btn = new QPushButton(card);
            btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(buttonIconSize, buttonIconSize), tint)));
            btn->setIconSize(QSize(buttonIconSize, buttonIconSize));
            const int box = buttonIconSize + 12;
            btn->setFixedSize(box, box);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setFocusPolicy(Qt::NoFocus);
            btn->setAttribute(Qt::WA_AlwaysShowToolTips);
            btn->setToolTip(tip);
            btn->setStyleSheet(QStringLiteral("QPushButton{background:transparent;border:0;padding:0;border-radius:50%;} QPushButton:hover{background:transparent;}"));
            auto *ctrl = new ButtonGlowController(btn, true);
            ctrl->setStateGlow(glowColor, 20);
            return btn;
        };

        m_confirmButton = makeConfirmBtn(QStringLiteral(":/icons/ok.png"), QColor("#69ff94"), QColor(105, 255, 148, 120), QStringLiteral("Confirm"));
        m_cancelButton = makeConfirmBtn(QStringLiteral(":/icons/cancel.png"), QColor("#ff647c"), QColor(255, 100, 124, 120), QStringLiteral("Cancel"));
        connect(m_confirmButton, &QPushButton::clicked, this, [this] {
            auto cb = m_onConfirm;
            if (cb) cb();
        });
        connect(m_cancelButton, &QPushButton::clicked, this, [this] {
            auto cb = m_onCancel;
            if (cb) cb();
        });

        btnRow->addWidget(m_confirmButton);
        btnRow->addWidget(m_cancelButton);
        cl->addLayout(btnRow);

        root->addWidget(card, 0, Qt::AlignCenter);
        hide();
    }

    void showPrompt(const QString &text,
                    const std::function<void()> &onConfirm,
                    const std::function<void()> &onCancel)
    {
        m_promptLbl->setText(text);
        m_onConfirm = onConfirm;
        m_onCancel = onCancel;
        show();
        raise();
        if (m_cancelButton) m_cancelButton->setFocus(Qt::OtherFocusReason);
    }

    void triggerCancel()
    {
        auto cb = m_onCancel;
        if (cb) cb();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(0, 0, 0, qRound(255.0 * 0.30)));
    }

private:
    QLabel *m_promptLbl = nullptr;
    QPushButton *m_confirmButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    std::function<void()> m_onConfirm;
    std::function<void()> m_onCancel;
};

class OverlayHostAmbientPage final : public AmbientDialog {
public:
    OverlayHostAmbientPage(QWidget *content, QWidget *overlay, QWidget *parent = nullptr)
        : AmbientDialog(parent), m_content(content), m_overlay(overlay)
    {
        setWindowFlags(Qt::Widget);
    }

    void setLayers(QWidget *content, QWidget *overlay)
    {
        m_content = content;
        m_overlay = overlay;
        syncGeometry();
    }

    void syncGeometry()
    {
        if (m_content) m_content->setGeometry(rect());
        if (m_overlay) {
            m_overlay->setGeometry(rect());
            m_overlay->raise();
        }
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        AmbientDialog::resizeEvent(event);
        syncGeometry();
    }

private:
    QWidget *m_content = nullptr;
    QWidget *m_overlay = nullptr;
};


class MetricCardWidget final : public QFrame {
public:
    MetricCardWidget(const QColor &accent, int cornerRadius, double phaseSeed, QWidget *parent = nullptr)
        : QFrame(parent), m_accent(accent), m_radius(cornerRadius), m_phase(phaseSeed)
    {
        setFrameShape(QFrame::NoFrame);
        setAttribute(Qt::WA_TranslucentBackground);
        setStyleSheet(QStringLiteral("QFrame{background:transparent;border:0;}"));
        m_timer.setInterval(90);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            m_phase += 0.032;
            update();
        });
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QFrame::showEvent(event);
        m_timer.start();
    }

    void hideEvent(QHideEvent *event) override
    {
        m_timer.stop();
        QFrame::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clipPath;
        clipPath.addRoundedRect(r, m_radius, m_radius);
        p.setClipPath(clipPath);

        // Borderless, very light semi-transparent tinted fill derived from the card accent.
        const QColor darkBase(
            qRound(m_accent.red() * 0.14),
            qRound(m_accent.green() * 0.14),
            qRound(m_accent.blue() * 0.14),
            175);
        p.fillRect(r, darkBase);

        QColor veil = m_accent;
        veil.setAlpha(24);
        p.fillRect(r, veil);

        // Decent morphing darker-accent shapes inside the card.
        const qreal w = r.width();
        const qreal h = r.height();
        struct Blob { qreal bx, by, fx, fy, sx, sy, rotSpeed; int alpha; int darkerFactor; };
        const Blob blobs[3] = {
            {0.26, 0.36, 0.85, 0.65, 0.68, 0.92,  0.40, 56, 155},
            {0.74, 0.64, 0.70, 0.90, 0.74, 0.88, -0.35, 48, 185},
            {0.50, 0.45, 0.55, 0.75, 0.62, 0.82,  0.25, 42, 215}
        };

        for (int i = 0; i < 3; ++i) {
            const auto &b = blobs[i];
            const qreal cx = w * (b.bx + 0.22 * std::sin(m_phase * b.fx + i * 2.1));
            const qreal cy = h * (b.by + 0.24 * std::cos(m_phase * b.fy + i * 1.7));
            const qreal rx = w * (b.sx + 0.10 * std::sin(m_phase * 0.6 + i));
            const qreal ry = h * (b.sy + 0.12 * std::cos(m_phase * 0.5 + i * 1.3));
            const qreal radius = qMax(rx, ry);

            QColor cCenter = m_accent.darker(b.darkerFactor);
            cCenter.setAlpha(b.alpha);
            QColor cEdge = cCenter;
            cEdge.setAlpha(0);

            p.save();
            p.translate(cx, cy);
            p.rotate(std::sin(m_phase * b.rotSpeed + i) * 18.0);
            p.scale(rx / radius, ry / radius);
            QRadialGradient grad(QPointF(0.0, 0.0), radius);
            grad.setColorAt(0.0, cCenter);
            grad.setColorAt(0.65, QColor(cCenter.red(), cCenter.green(), cCenter.blue(), b.alpha / 3));
            grad.setColorAt(1.0, cEdge);
            p.setPen(Qt::NoPen);
            p.setBrush(grad);
            p.drawEllipse(QPointF(0.0, 0.0), radius, radius);
            p.restore();
        }
    }

private:
    QColor m_accent;
    int m_radius = 20;
    double m_phase = 0.0;
    QTimer m_timer;
};

class ActivitySessionWidget final : public AmbientDialog {
public:
    ActivitySessionWidget(QWidget *parent,
                          const std::function<void()> &onPlay,
                          const std::function<void()> &onPause,
                          const std::function<void()> &onStop,
                          const std::function<void()> &onOpenSetup,
                          const std::function<void()> &onBack,
                          bool audioCoachEnabled)
        : AmbientDialog(parent), m_onPlay(onPlay), m_onPause(onPause), m_onBack(onBack),
          m_audioCoachEnabled(audioCoachEnabled)
    {
        setWindowFlags(Qt::Widget);
        setStyleSheet(QStringLiteral(
            "QScrollArea{background:transparent;border:0;}"
            "QScrollArea > QWidget > QWidget{background:transparent;}"
            "QScrollBar:vertical{width:8px;background:rgba(255,255,255,15);border-radius:4px;}"
            "QScrollBar::handle:vertical{background:rgba(255,255,255,75);border-radius:4px;min-height:28px;}"
            "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}"));

        const FullscreenMetrics m = computeFullscreenMetrics(parent);
        const int h = m.screenH;
        const int cardRadius = qBound(18, qRound(h * 0.024), 34);
        const int metricValuePx = qMax(24, qRound(h * 0.038));
        const int metricAvgPx = qMax(13, qRound(h * 0.018));
        const int metricHeaderPx = qMax(14, qRound(h * 0.020));
        const int metricIconPx = qMax(20, qRound(h * 0.027));
        const int titlePx = qMax(24, qRound(h * 0.040));
        const int subMetaPx = qMax(15, qRound(h * 0.022));
        const int targetPx = qMax(26, qRound(h * 0.044));
        const int segFontPx = qMax(15, qRound(h * 0.022));
        m_segHeight = qMax(40, qRound(segFontPx * 1.95));
        m_segFontPx = segFontPx;
        m_hrIconSize = metricIconPx;

        m_hudContent = new QWidget(this);
        m_hudContent->setAttribute(Qt::WA_TranslucentBackground);
        m_hudContent->setStyleSheet(QStringLiteral("background:transparent;"));

        auto *root = new QVBoxLayout(m_hudContent);
        const int defaultMarginX = qMax(18, qRound(42 * 0.70));
        root->setContentsMargins(defaultMarginX, 22, defaultMarginX, 22);
        root->setSpacing(qMax(12, qRound(h * 0.016)));

        // Top bar: workout name + elapsed/total + device setup & back buttons.
        auto *topBar = new QHBoxLayout();
        topBar->setSpacing(16);
        auto *topIcon = new QLabel(m_hudContent);
        const int topIconSize = qMax(34, qRound(h * 0.052));
        topIcon->setFixedSize(topIconSize, topIconSize);
        topIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/trainer.png"), QSize(topIconSize, topIconSize)));
        topIcon->setStyleSheet(QStringLiteral("background:transparent;border:0;"));

        auto *titleCol = new QVBoxLayout();
        titleCol->setSpacing(2);
        m_workoutTitle = new QLabel(QStringLiteral("Workout"), m_hudContent);
        m_workoutTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;").arg(titlePx));
        m_clockLabel = new QLabel(QStringLiteral("00:00 / 00:00"), m_hudContent);
        m_clockLabel->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;").arg(subMetaPx));
        titleCol->addWidget(m_workoutTitle);
        titleCol->addWidget(m_clockLabel);
        const int smoothingSeconds = QSettings().value(QStringLiteral("presentation/dataSmoothingSeconds"), 3).toInt();
        const QString powerCardTitle = smoothingSeconds > 0
            ? QStringLiteral("Power (%1s)").arg(smoothingSeconds)
            : QStringLiteral("Power");

        auto *setupBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_device_setup.png"), m.buttonIconSize, QStringLiteral("Device setup"), m_hudContent);
        auto *backBtn = makeFullscreenIconButton(QStringLiteral(":/icons/left-arrow.png"), m.buttonIconSize, QStringLiteral("Back to workouts"), m_hudContent);
        connect(setupBtn, &QPushButton::clicked, this, onOpenSetup);
        connect(backBtn, &QPushButton::clicked, this, [this] { handleBackRequested(); });

        topBar->addWidget(topIcon, 0, Qt::AlignVCenter);
        topBar->addLayout(titleCol, 1);
        topBar->addWidget(setupBtn, 0, Qt::AlignVCenter);
        topBar->addWidget(backBtn, 0, Qt::AlignVCenter);
        root->addLayout(topBar);

        // Six always-visible morphing-tint metric cards plus a conditional HRV card when RR data arrives.
        auto *metricsRow = new QHBoxLayout();
        metricsRow->setSpacing(qMax(10, qRound(h * 0.012)));
        const QString cardCss = QString(
            "QFrame#hudCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
            .arg(cardRadius);

        int cardIndex = 0;
        auto buildMetricCard = [&](const QString &label, const QString &iconPath, const QColor &accent,
                                   bool showSubRow, const QString &initialValue,
                                   QLabel **iconOut, QLabel **valOut, QLabel **avgOut,
                                   QLabel **maxOut, QLabel **nameOut, QWidget **cardOut) {
            auto *card = new MetricCardWidget(accent, cardRadius, cardIndex * 1.15, m_hudContent);
            ++cardIndex;
            card->setMinimumHeight(qRound(h * 0.15));
            auto *cl = new QVBoxLayout(card);
            cl->setContentsMargins(16, 15, 16, 15);
            cl->setSpacing(5);

            auto *hdr = new QHBoxLayout();
            hdr->setSpacing(8);
            auto *ic = new QLabel(card);
            ic->setFixedSize(metricIconPx + 4, metricIconPx + 4);
            ic->setAlignment(Qt::AlignCenter);
            ic->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
            ic->setPixmap(tintedIconPixmap(iconPath, QSize(metricIconPx, metricIconPx), accent));
            auto *nameLbl = new QLabel(label, card);
            nameLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#b8c5d6;background:transparent;border:0;").arg(metricHeaderPx));
            hdr->addWidget(ic, 0, Qt::AlignVCenter);
            hdr->addWidget(nameLbl, 1, Qt::AlignVCenter);

            auto *valLbl = new QLabel(initialValue, card);
            valLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;")
                                      .arg(metricValuePx).arg(accent.name()));

            cl->addLayout(hdr);
            cl->addWidget(valLbl);
            if (showSubRow) {
                auto *avgLbl = new QLabel(QStringLiteral("AVG —"), card);
                avgLbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;border:0;").arg(metricAvgPx));
                cl->addWidget(avgLbl);
                auto *maxLbl = new QLabel(QStringLiteral("MAX —"), card);
                maxLbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;border:0;").arg(metricAvgPx));
                cl->addWidget(maxLbl);
                if (avgOut) *avgOut = avgLbl;
                if (maxOut) *maxOut = maxLbl;
            } else {
                for (int i = 0; i < 2; ++i) {
                    auto *spacerLbl = new QLabel(QStringLiteral(" "), card);
                    spacerLbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:transparent;background:transparent;border:0;").arg(metricAvgPx));
                    cl->addWidget(spacerLbl);
                }
                if (avgOut) *avgOut = nullptr;
                if (maxOut) *maxOut = nullptr;
            }

            metricsRow->addWidget(card, 1);
            if (iconOut) *iconOut = ic;
            *valOut = valLbl;
            if (nameOut) *nameOut = nameLbl;
            if (cardOut) *cardOut = card;
        };

        buildMetricCard(QStringLiteral("Speed"), QStringLiteral(":/icons/speed.png"), QColor("#65d8ff"), true, QStringLiteral("—"),
                        nullptr, &m_speedVal, &m_speedAvg, &m_speedMax, nullptr, nullptr);
        buildMetricCard(QStringLiteral("Cadence"), QStringLiteral(":/icons/cadence.png"), QColor("#35d07f"), true, QStringLiteral("—"),
                        nullptr, &m_cadenceVal, &m_cadenceAvg, &m_cadenceMax, nullptr, nullptr);
        buildMetricCard(powerCardTitle, QStringLiteral(":/icons/power.png"), QColor("#f5bd4f"), true, QStringLiteral("—"),
                        nullptr, &m_powerVal, &m_powerAvg, &m_powerMax, &m_powerTitleLabel, nullptr);
        buildMetricCard(QStringLiteral("Heart rate"), QStringLiteral(":/icons/heart.png"), QColor("#ff647c"), true, QStringLiteral("—"),
                        &m_hrIcon, &m_hrVal, &m_hrAvg, &m_hrMax, nullptr, nullptr);
        buildMetricCard(QStringLiteral("Energy"), QStringLiteral(":/icons/flame.png"), QColor("#ff8a4c"), false, QStringLiteral("0 kcal"),
                        nullptr, &m_energyVal, nullptr, nullptr, nullptr, nullptr);
        buildMetricCard(QStringLiteral("Distance"), QStringLiteral(":/icons/distance.png"), QColor("#5eead4"), false, QStringLiteral("0.00 km"),
                        nullptr, &m_distVal, nullptr, nullptr, nullptr, nullptr);
        buildMetricCard(QStringLiteral("HRV"), QStringLiteral(":/icons/hrv.png"), QColor("#ff8b9b"), true, QStringLiteral("—"),
                        &m_hrvIcon, &m_hrvVal, &m_hrvAvg, &m_hrvMax, nullptr, &m_hrvCard);
        m_hrvCard->setVisible(false);
        root->addLayout(metricsRow);

        // Two-column workout area: Left = interval structure checklist, Right = target + bar + full chart.
        auto *bodyCols = new QHBoxLayout();
        bodyCols->setSpacing(qMax(14, qRound(h * 0.018)));

        auto *leftCard = new QFrame(m_hudContent);
        leftCard->setObjectName(QStringLiteral("hudCard"));
        leftCard->setStyleSheet(cardCss);
        auto *leftLayout = new QVBoxLayout(leftCard);
        leftLayout->setContentsMargins(18, 16, 18, 16);
        leftLayout->setSpacing(10);

        auto *structHeader = new QHBoxLayout();
        auto *structTitle = new QLabel(QStringLiteral("Intervals"), leftCard);
        m_segmentsTitle = structTitle;
        structTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(metricHeaderPx + 2));
        m_stepCounterLabel = new QLabel(leftCard);
        m_stepCounterLabel->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;border:0;").arg(metricAvgPx + 1));
        structHeader->addWidget(structTitle, 1);
        structHeader->addWidget(m_stepCounterLabel);
        leftLayout->addLayout(structHeader);

        m_segmentsScroll = new QScrollArea(leftCard);
        m_segmentsScroll->setWidgetResizable(true);
        m_segmentsScroll->setFrameShape(QFrame::NoFrame);
        m_segmentsScroll->setAttribute(Qt::WA_TranslucentBackground);
        m_segmentsScroll->viewport()->setAutoFillBackground(false);
        m_segmentsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_segmentsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

        m_segmentsHost = new QWidget(m_segmentsScroll);
        m_segmentsHost->setAttribute(Qt::WA_TranslucentBackground);
        m_segmentsHost->setStyleSheet(QStringLiteral("background:transparent;"));
        m_segmentsLayout = new QVBoxLayout(m_segmentsHost);
        m_segmentsLayout->setContentsMargins(2, 2, 6, 2);
        m_segmentsLayout->setSpacing(8);
        m_segmentsScroll->setWidget(m_segmentsHost);
        leftLayout->addWidget(m_segmentsScroll, 1);

        auto *rightCard = new QFrame(m_hudContent);
        rightCard->setObjectName(QStringLiteral("hudCard"));
        rightCard->setStyleSheet(cardCss);
        auto *rightLayout = new QVBoxLayout(rightCard);
        rightLayout->setContentsMargins(22, 16, 22, 16);
        rightLayout->setSpacing(12);

        auto *targetTop = new QHBoxLayout();
        targetTop->setSpacing(14);
        auto *targetTextCol = new QVBoxLayout();
        targetTextCol->setSpacing(2);
        m_expectedIntensityLabel = new QLabel(QStringLiteral("Target — W"), rightCard);
        m_expectedIntensityLabel->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(targetPx));
        m_expectedSubLabel = new QLabel(QStringLiteral("Press Start to begin interval"), rightCard);
        m_expectedSubLabel->setWordWrap(true);
        m_expectedSubLabel->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#b8c5d6;background:transparent;border:0;").arg(metricAvgPx + 3));
        auto *targetMainRow = new QHBoxLayout();
        targetMainRow->setSpacing(14);
        targetMainRow->addWidget(m_expectedIntensityLabel, 0, Qt::AlignVCenter);
        m_intervalAvgLabel = new QLabel(QStringLiteral("| Interval AVG — W"), rightCard);
        m_intervalAvgLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#f5bd4f;background:transparent;border:0;").arg(metricAvgPx + 2));
        targetMainRow->addWidget(m_intervalAvgLabel, 0, Qt::AlignVCenter);
        targetMainRow->addStretch(1);
        targetTextCol->addLayout(targetMainRow);
        targetTextCol->addWidget(m_expectedSubLabel);

        m_intervalLeftLabel = new QLabel(QStringLiteral("00:00"), rightCard);
        m_intervalLeftLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_intervalCountdownFontPx = targetPx;
        m_intervalLeftLabel->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(targetPx));

        targetTop->addLayout(targetTextCol, 1);
        targetTop->addWidget(m_intervalLeftLabel);
        rightLayout->addLayout(targetTop);

        m_intervalBar = new IntervalCountdownBar(rightCard);
        rightLayout->addWidget(m_intervalBar);

        m_textEventBanner = new QLabel(rightCard);
        m_textEventBanner->setWordWrap(true);
        m_textEventBanner->setAlignment(Qt::AlignCenter);
        m_textEventBanner->setStyleSheet(
            QString("font-size:%1px;font-weight:700;color:#ffffff;background:rgba(16,16,16,215);"
                    "border:1px solid rgba(101,216,255,140);border-radius:%2px;padding:10px 16px;")
                .arg(qMax(16, qRound(h * 0.024)))
                .arg(qMax(10, qRound(h * 0.014))));
        m_textEventBanner->hide();
        rightLayout->addWidget(m_textEventBanner);

        m_rightLayout = rightLayout;
        m_chart = new ActivityChartWidget(rightCard);
        rightLayout->addWidget(m_chart, 1);
        m_routeVisualizationHost = new QWidget(rightCard);
        m_routeVisualizationLayout = new QHBoxLayout(m_routeVisualizationHost);
        m_routeVisualizationLayout->setContentsMargins(0, 0, 0, 0);
        m_routeVisualizationLayout->setSpacing(10);
        m_terrainView = new Terrain3D::Terrain3DViewWidget(m_routeVisualizationHost);
        m_terrainView->setMinimumHeight(qMax(150, qRound(h * 0.22)));
        connect(m_terrainView, &Terrain3D::Terrain3DViewWidget::renderFailed,
                this, [this](const QString &reason) {
            qWarning() << "[TERRAIN] Active 3D rendering failed; continuing with 2D profile:" << reason;
            clearTerrainScene();
        });
        m_routeProfile = new RouteProfileWidget(m_routeVisualizationHost);
        m_routeProfile->setCompact(true);
        m_routeVisualizationLayout->addWidget(m_terrainView, 7);
        m_routeVisualizationLayout->addWidget(m_routeProfile, 3);
        rightLayout->addWidget(m_routeVisualizationHost, 1);
        m_routeVisualizationHost->hide();

        bodyCols->addWidget(leftCard, 3);
        bodyCols->addWidget(rightCard, 7);
        root->addLayout(bodyCols, 1);

        // Bottom bar: Ride controls on the left, Play / Pause / Stop aligned to the bottom-right.
        auto *bottomBar = new QHBoxLayout();
        bottomBar->setSpacing(14);
        const int ctrlFontPx = qMax(14, qRound(h * 0.019));
        const int ctrlHeight = qMax(40, qRound(h * 0.052));
        auto makeRideControlBtn = [&](const QString &text, const QString &tooltip, const QString &accName) {
            auto *btn = new QPushButton(text, m_hudContent);
            btn->setFocusPolicy(Qt::StrongFocus);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setMinimumHeight(ctrlHeight);
            btn->setToolTip(tooltip);
            btn->setAccessibleName(accName);
            btn->setProperty("tvFocusRadius", 10);
            btn->setStyleSheet(QString(
                "QPushButton{font-size:%1px;font-weight:700;color:#e8eef7;"
                "background:rgba(255,255,255,20);border:1px solid rgba(255,255,255,55);"
                "border-radius:10px;padding:6px 12px;}"
                "QPushButton:hover{background:rgba(255,255,255,38);}"
                "QPushButton:disabled{color:#5a5a5a;border-color:rgba(255,255,255,20);}")
                .arg(ctrlFontPx));
            return btn;
        };

        auto *rideCtrlRow = new QHBoxLayout();
        rideCtrlRow->setSpacing(6);
        m_biasDownBtn = makeRideControlBtn(QStringLiteral("-5%"), QStringLiteral("Decrease workout intensity by 5% (- or [)"), QStringLiteral("Decrease intensity bias"));
        m_biasValueBtn = makeRideControlBtn(QStringLiteral("100%"), QStringLiteral("Reset workout intensity bias to 100%"), QStringLiteral("Reset intensity bias"));
        m_biasUpBtn = makeRideControlBtn(QStringLiteral("+5%"), QStringLiteral("Increase workout intensity by 5% (+ or ])"), QStringLiteral("Increase intensity bias"));
        m_ergToggleBtn = makeRideControlBtn(QStringLiteral("ERG ON"), QStringLiteral("Toggle ERG mode / manual resistance"), QStringLiteral("Toggle ERG mode"));
        m_resDownBtn = makeRideControlBtn(QStringLiteral("R-"), QStringLiteral("Decrease manual resistance by 5%"), QStringLiteral("Decrease manual resistance"));
        m_resUpBtn = makeRideControlBtn(QStringLiteral("R+"), QStringLiteral("Increase manual resistance by 5%"), QStringLiteral("Increase manual resistance"));
        m_skipIntervalBtn = makeRideControlBtn(QStringLiteral("Skip >>"), QStringLiteral("Skip current interval (N)"), QStringLiteral("Skip interval"));
        m_resDownBtn->hide();
        m_resUpBtn->hide();

        connect(m_biasDownBtn, &QPushButton::clicked, this, [this] { if (m_onBiasDelta) m_onBiasDelta(-5); });
        connect(m_biasValueBtn, &QPushButton::clicked, this, [this] { if (m_onBiasReset) m_onBiasReset(); });
        connect(m_biasUpBtn, &QPushButton::clicked, this, [this] { if (m_onBiasDelta) m_onBiasDelta(5); });
        connect(m_ergToggleBtn, &QPushButton::clicked, this, [this] { if (m_onToggleErg) m_onToggleErg(); });
        connect(m_resDownBtn, &QPushButton::clicked, this, [this] { if (m_onResistanceDelta) m_onResistanceDelta(-5); });
        connect(m_resUpBtn, &QPushButton::clicked, this, [this] { if (m_onResistanceDelta) m_onResistanceDelta(5); });
        connect(m_skipIntervalBtn, &QPushButton::clicked, this, [this] { if (m_onSkipInterval) m_onSkipInterval(); });

        rideCtrlRow->addWidget(m_biasDownBtn);
        rideCtrlRow->addWidget(m_biasValueBtn);
        rideCtrlRow->addWidget(m_biasUpBtn);
        rideCtrlRow->addSpacing(6);
        rideCtrlRow->addWidget(m_ergToggleBtn);
        rideCtrlRow->addWidget(m_resDownBtn);
        rideCtrlRow->addWidget(m_resUpBtn);
        rideCtrlRow->addSpacing(6);
        rideCtrlRow->addWidget(m_skipIntervalBtn);
        bottomBar->addLayout(rideCtrlRow);
        m_playBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_play.png"), m.buttonIconSize, QStringLiteral("Start / Resume workout"), m_hudContent);
        m_pauseBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_pause.png"), m.buttonIconSize, QStringLiteral("Pause workout"), m_hudContent);
        m_stopBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_stop.png"), m.buttonIconSize, QStringLiteral("Stop & save activity"), m_hudContent);
        connect(m_playBtn, &QPushButton::clicked, this, [this] { handleStartClicked(); });
        connect(m_pauseBtn, &QPushButton::clicked, this, [this, onPause] {
            if (m_currentState == WorkoutSnapshot::State::Running && onPause) {
                onPause();
            }
        });
        m_playBtn->setFocusPolicy(Qt::StrongFocus);
        m_pauseBtn->setFocusPolicy(Qt::StrongFocus);
        m_stopBtn->setFocusPolicy(Qt::StrongFocus);
        connect(m_stopBtn, &QPushButton::clicked, this, [this, onStop] {
            if (m_currentState == WorkoutSnapshot::State::Running || m_currentState == WorkoutSnapshot::State::Paused) {
                if (m_currentState == WorkoutSnapshot::State::Running) {
                    m_pausedByExitPrompt = true;
                    if (m_onPause) m_onPause();
                } else {
                    m_pausedByExitPrompt = false;
                }
                showExitConfirmOverlay(
                    QStringLiteral("Do you really want to stop your ride? You current progress will be saved."),
                    onStop);
                return;
            }
            cancelCountdown();
            cancelExitConfirmOverlay();
            if (onStop) onStop();
        });

        m_postRideStatusLabel = new QLabel(m_hudContent);
        m_postRideStatusLabel->setWordWrap(true);
        m_postRideStatusLabel->setMaximumWidth(qRound(m.contentWidth * 0.45));
        m_postRideStatusLabel->setStyleSheet(
            QString("font-size:%1px;font-weight:600;color:#dce5f2;background:transparent;")
                .arg(qMax(15, qRound(h * 0.022))));
        m_postRideStatusLabel->hide();

        m_subtitle = new SubtitleLabel(qMax(14, qRound(h * 0.026)), m_hudContent);
        bottomBar->addWidget(m_postRideStatusLabel, 0, Qt::AlignVCenter);
        bottomBar->addWidget(m_subtitle, 1, Qt::AlignVCenter);
        bottomBar->addWidget(m_playBtn);
        bottomBar->addWidget(m_pauseBtn);
        bottomBar->addWidget(m_stopBtn);
        root->addLayout(bottomBar);

        m_countdownOverlay = new CountdownOverlay(this);
        for (const QString &res : {
                 QStringLiteral(":/sounds/countdown_3.wav"),
                 QStringLiteral(":/sounds/countdown_2.wav"),
                 QStringLiteral(":/sounds/countdown_1.wav"),
                 QStringLiteral(":/sounds/countdown_go.wav")}) {
            loadEmbeddedAudio(res);
        }
        m_exitOverlay = new ConfirmOverlay(m.buttonIconSize, h, this);

        auto *spaceShortcut = new QShortcut(QKeySequence(Qt::Key_Space), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        connect(spaceShortcut, &QShortcut::activated, this, [this] {
            if (m_countdownActive || (m_exitOverlay && m_exitOverlay->isVisible())) return;
            if (m_currentState == WorkoutSnapshot::State::Running) {
                if (m_onPause) m_onPause();
            } else if (m_currentState == WorkoutSnapshot::State::Paused) {
                if (m_onPlay) m_onPlay();
            }
        });
        auto handleWorkoutBack = [this] { handleBackRequested(); };
        auto *escShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        auto *backShortcut = new QShortcut(QKeySequence(Qt::Key_Back), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        connect(escShortcut, &QShortcut::activated, this, handleWorkoutBack);
        connect(backShortcut, &QShortcut::activated, this, handleWorkoutBack);

        auto bindRideShortcut = [&](Qt::Key key, const std::function<void()> &fn) {
            auto *sc = new QShortcut(QKeySequence(key), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
            connect(sc, &QShortcut::activated, this, [this, fn] {
                if (m_countdownActive || (m_exitOverlay && m_exitOverlay->isVisible())) return;
                if (fn) fn();
            });
        };
        bindRideShortcut(Qt::Key_Minus, [this] { if (m_onBiasDelta) m_onBiasDelta(-5); });
        bindRideShortcut(Qt::Key_BracketLeft, [this] { if (m_onBiasDelta) m_onBiasDelta(-5); });
        bindRideShortcut(Qt::Key_Plus, [this] { if (m_onBiasDelta) m_onBiasDelta(5); });
        bindRideShortcut(Qt::Key_Equal, [this] { if (m_onBiasDelta) m_onBiasDelta(5); });
        bindRideShortcut(Qt::Key_BracketRight, [this] { if (m_onBiasDelta) m_onBiasDelta(5); });
        bindRideShortcut(Qt::Key_N, [this] { if (m_onSkipInterval) m_onSkipInterval(); });
        bindRideShortcut(Qt::Key_MediaNext, [this] { if (m_onSkipInterval) m_onSkipInterval(); });
        m_countdownTimer = new QTimer(this);
        m_countdownTimer->setInterval(1000);
        connect(m_countdownTimer, &QTimer::timeout, this, [this] { advanceCountdown(); });

        m_finishOverlayTimer = new QTimer(this);
        m_finishOverlayTimer->setSingleShot(true);
        m_finishOverlayTimer->setInterval(3000);
        m_intervalBlinkTimer = new QTimer(this);
        m_intervalBlinkTimer->setInterval(380);
        connect(m_intervalBlinkTimer, &QTimer::timeout, this, [this] {
            m_intervalBlinkOn = !m_intervalBlinkOn;
            const QColor color = m_intervalBlinkOn ? QColor("#65d8ff") : QColor("#ffffff");
            m_intervalLeftLabel->setStyleSheet(
                QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;")
                    .arg(m_intervalCountdownFontPx).arg(color.name()));
        });
        connect(m_finishOverlayTimer, &QTimer::timeout, this, [this] { endFinishOverlayAfterVoice(); });

        m_hrBeatTimer = new QTimer(this);
        m_hrPulseOffTimer = new QTimer(this);
        m_hrPulseOffTimer->setSingleShot(true);
        connect(m_hrPulseOffTimer, &QTimer::timeout, this, [this] { setHeartBeatVisual(false); });
        connect(m_hrBeatTimer, &QTimer::timeout, this, [this] {
            if (m_currentHrBpm <= 0) {
                m_hrBeatTimer->stop();
                setHeartBeatVisual(false);
                return;
            }
            setHeartBeatVisual(true);
            m_hrPulseOffTimer->start(qMin(180, qMax(80, m_hrBeatTimer->interval() / 3)));
        });
    }

    void triggerStartWithCountdown()
    {
        if (m_hasStartedOnce) {
            if (m_onPlay) m_onPlay();
            return;
        }
        if (m_countdownActive) return;
        m_countdownActive = true;
        m_countdownValue = 3;

        if (m_hudContent) {
            m_hudContent->setGeometry(rect());
            setWidgetBlurred(m_hudContent, height(), true);
        }
        if (m_countdownOverlay) {
            m_countdownOverlay->setGeometry(rect());
            m_countdownOverlay->setCount(m_countdownValue);
            m_countdownOverlay->show();
            m_countdownOverlay->raise();
        }
        if (m_onCountdown) m_onCountdown(m_countdownValue);
        playEmbeddedSoundAsync(QStringLiteral(":/sounds/countdown_3.wav"));
        m_countdownTimer->start();
    }

    void showFinishOverlay()
    {
        if (m_countdownActive) cancelCountdown();
        if (m_finishOverlayTimer && m_finishOverlayTimer->isActive()) {
            m_finishOverlayTimer->stop();
        }
        if (m_hudContent) {
            m_hudContent->setGeometry(rect());
            setWidgetBlurred(m_hudContent, height(), true);
        }
        if (m_countdownOverlay) {
            m_countdownOverlay->setGeometry(rect());
            m_countdownOverlay->setText(QStringLiteral("FINISH"));
            m_countdownOverlay->show();
            m_countdownOverlay->raise();
        }
        if (m_finishOverlayTimer) {
            m_finishOverlayTimer->start();
        }
    }

    bool finishOverlayActive() const { return m_finishOverlayTimer && m_finishOverlayTimer->isActive(); }

    // Called after the FINISH overlay has been visible for its full duration
    // (or when Back skips it): hide it and hand over to the result page.
    void completeFinishOverlay()
    {
        if (m_finishOverlayTimer) m_finishOverlayTimer->stop();
        ++m_finishGeneration;
        hideFinishOverlay();
        if (m_onFinishShown) m_onFinishShown();
    }

    // Normal end of the FINISH overlay: reveal the HUD (with subtitles), let the spoken
    // summary finish, then switch to the result page.
    void endFinishOverlayAfterVoice()
    {
        hideFinishOverlay();
        waitForFinishVoice(++m_finishGeneration, 0);
    }

    void hideFinishOverlay()
    {
        if (m_countdownOverlay && !m_countdownActive) {
            m_countdownOverlay->hide();
        }
        if (m_hudContent && !m_countdownActive && (!m_exitOverlay || !m_exitOverlay->isVisible())) {
            m_hudContent->setGraphicsEffect(nullptr);
        }
    }

    void waitForFinishVoice(int generation, int waitedMs)
    {
        if (generation != m_finishGeneration) return;
        if (waitedMs < 45000 && m_voiceBusy && m_voiceBusy()) {
            QTimer::singleShot(100, this, [this, generation, waitedMs] {
                waitForFinishVoice(generation, waitedMs + 100);
            });
            return;
        }
        // Brief pause so the last subtitle words stay readable.
        QTimer::singleShot(1500, this, [this, generation] {
            if (generation != m_finishGeneration) return;
            ++m_finishGeneration;
            if (m_onFinishShown) m_onFinishShown();
        });
    }

    void setFinishShownHandler(const std::function<void()> &handler) { m_onFinishShown = handler; }

    void cancelCountdown()
    {
        const bool wasActive = m_countdownActive;
        if (m_countdownTimer && m_countdownTimer->isActive()) {
            m_countdownTimer->stop();
        }
        m_countdownActive = false;
        ++m_countdownGeneration;
        if (wasActive && m_onCountdown) m_onCountdown(0);
        stopEmbeddedSounds();
        if (m_countdownOverlay) {
            m_countdownOverlay->hide();
        }
        if (m_hudContent && (!m_exitOverlay || !m_exitOverlay->isVisible())) {
            m_hudContent->setGraphicsEffect(nullptr);
        }
    }

    void showExitConfirmOverlay(
        const QString &promptText = QStringLiteral("Are you sure to exit current workout?"),
        const std::function<void()> &onConfirm = {})
    {
        if (m_countdownActive) return;
        if (m_hudContent) {
            m_hudContent->setGeometry(rect());
            setWidgetBlurred(m_hudContent, height(), true);
        }
        if (m_exitOverlay) {
            m_exitOverlay->setGeometry(rect());
            m_exitOverlay->showPrompt(
                promptText,
                [this, onConfirm] {
                    m_pausedByExitPrompt = false;
                    cancelExitConfirmOverlay();
                    cancelCountdown();
                    if (onConfirm) {
                        onConfirm();
                    } else if (m_onBack) {
                        m_onBack();
                    }
                },
                [this] {
                    const bool shouldResume = m_pausedByExitPrompt;
                    m_pausedByExitPrompt = false;
                    cancelExitConfirmOverlay();
                    if (shouldResume && m_onPlay) {
                        m_onPlay();
                    }
                });
        }
    }

    void cancelExitConfirmOverlay()
    {
        if (m_exitOverlay) {
            m_exitOverlay->hide();
        }
        if (m_hudContent && !m_countdownActive) {
            setWidgetBlurred(m_hudContent, height(), false);
        }
    }

    void handleBackRequested()
    {
        if (finishOverlayActive()) {
            completeFinishOverlay();
            return;
        }
        if (m_exitOverlay && m_exitOverlay->isVisible()) {
            const bool shouldResume = m_pausedByExitPrompt;
            m_pausedByExitPrompt = false;
            cancelExitConfirmOverlay();
            if (shouldResume && m_onPlay) {
                m_onPlay();
            }
            return;
        }
        if (m_countdownActive) {
            cancelCountdown();
            if (m_onBack) m_onBack();
            return;
        }
        if (m_currentState == WorkoutSnapshot::State::Running) {
            m_pausedByExitPrompt = true;
            if (m_onPause) m_onPause();
            showExitConfirmOverlay();
            return;
        }
        if (m_currentState == WorkoutSnapshot::State::Paused) {
            m_pausedByExitPrompt = false;
            showExitConfirmOverlay();
            return;
        }
        if (m_onBack) m_onBack();
    }

    void focusStartButton()
    {
        if (m_playBtn && m_playBtn->isVisible() && m_playBtn->isEnabled())
            m_playBtn->setFocus(Qt::OtherFocusReason);
    }

    void loadSession(const Workout &workout, int ftpWatts, int maxHrBpm, double riderWeightKg, const TelemetryLineStyle &hrLineStyle, const TelemetryLineStyle &powerLineStyle, const TelemetryLineStyle &hrvLineStyle)
    {
        m_workout = workout;
        m_routeMode = false;
        m_hasTerrainScene = false;
        if (m_terrainView) {
            m_terrainView->setTerrainChunks({});
            m_terrainView->clearCameraPose();
            m_terrainView->hide();
        }
        m_routeSegmentFrames.clear();
        m_routeSegmentLabels.clear();
        m_routeSegmentColors.clear();
        if (m_chart) m_chart->show();
        if (m_routeProfile) m_routeProfile->hide();
        if (m_segmentsTitle) m_segmentsTitle->setText(QStringLiteral("Intervals"));
        if (m_intervalLeftLabel) m_intervalLeftLabel->show();
        if (m_intervalBar) m_intervalBar->show();
        if (m_intervalAvgLabel) m_intervalAvgLabel->show();
        if (m_expectedIntensityLabel) m_expectedIntensityLabel->show();
        if (m_expectedSubLabel) m_expectedSubLabel->show();
        if (m_biasDownBtn) m_biasDownBtn->show();
        if (m_biasValueBtn) m_biasValueBtn->show();
        if (m_biasUpBtn) m_biasUpBtn->show();
        if (m_ergToggleBtn) m_ergToggleBtn->show();
        if (m_skipIntervalBtn) m_skipIntervalBtn->show();
        const int smoothingSeconds = QSettings().value(QStringLiteral("presentation/dataSmoothingSeconds"), 3).toInt();
        if (m_powerTitleLabel) {
            m_powerTitleLabel->setText(smoothingSeconds > 0
                ? QStringLiteral("Power (%1s)").arg(smoothingSeconds)
                : QStringLiteral("Power"));
        }
        m_ftp = qMax(1, ftpWatts);
        m_maxHr = qBound(120, maxHrBpm, 240);
        m_riderWeightKg = riderWeightKg;
        m_planMetrics = computeWorkoutPowerMetrics(workout, m_ftp);

        resetRecordingState();
        clearPostRideStatus();

        m_workoutTitle->setText(workout.name);
        m_chart->setPlan(workout, m_ftp, m_maxHr, hrLineStyle, powerLineStyle, hrvLineStyle);
        m_chart->setLiveTrace({}, 0, true);
        rebuildSegmentsList();
        updateSegmentHighlight(-1, 0);
        updateControlButtons(WorkoutSnapshot::State::Idle);
    }

    static QString formatSegmentDistance(double meters)
    {
        if (meters >= 1000.0) {
            return QStringLiteral("%1 km").arg(meters / 1000.0, 0, 'f', 1);
        }
        return QStringLiteral("%1 m").arg(qRound(meters));
    }

    static QString formatEtaText(int seconds)
    {
        if (seconds <= 0) return QStringLiteral("ETA —");
        const int mins = qMax(1, qRound(seconds / 60.0));
        const int hours = mins / 60;
        const int remMins = mins % 60;
        if (hours > 0) {
            return QStringLiteral("ETA ~%1h %2m").arg(hours).arg(remMins, 2, 10, QLatin1Char('0'));
        }
        return QStringLiteral("ETA ~%1m").arg(mins);
    }

    void setRouteMode(const GpxRoute &route)
    {
        m_routeMode = true;
        m_route = route;
        m_routeProgressMeters = 0.0;
        m_workoutTitle->setText(route.name);
        if (m_segmentsTitle) m_segmentsTitle->setText(QStringLiteral("Route segments"));
        if (m_chart) m_chart->hide();
        if (m_routeProfile) {
            m_routeProfile->setRoute(route);
            m_routeProfile->setProgress(0.0);
            m_routeProfile->show();
        }
        updateTerrainLayout();
        if (m_intervalLeftLabel) m_intervalLeftLabel->hide();
        if (m_intervalBar) m_intervalBar->hide();
        if (m_intervalAvgLabel) m_intervalAvgLabel->hide();
        if (m_textEventBanner) m_textEventBanner->hide();
        if (m_biasDownBtn) m_biasDownBtn->hide();
        if (m_biasValueBtn) m_biasValueBtn->hide();
        if (m_biasUpBtn) m_biasUpBtn->hide();
        if (m_ergToggleBtn) m_ergToggleBtn->hide();
        if (m_resDownBtn) m_resDownBtn->hide();
        if (m_resUpBtn) m_resUpBtn->hide();
        if (m_skipIntervalBtn) m_skipIntervalBtn->hide();
        m_expectedIntensityLabel->setText(QStringLiteral("Grade —"));
        m_expectedSubLabel->setText(route.hasElevation
            ? QStringLiteral("Waiting for route start · %1 m total ascent").arg(qRound(route.ascentMeters))
            : QStringLiteral("Elevation is unavailable · distance-only route"));
        rebuildRouteSegmentsList();
        applyRouteSnapshot(RouteRideSnapshot{});
    }

    bool hasTerrainScene() const { return m_hasTerrainScene; }
    Terrain3D::Terrain3DViewWidget *terrainView() const { return m_terrainView; }

    void setTerrainScene(std::shared_ptr<const QVector<Terrain3D::TerrainMeshChunk>> chunks,
                         double originLatitude = 0.0, double originLongitude = 0.0,
                         bool hasOrigin = false)
    {
        m_hasTerrainScene = chunks && !chunks->isEmpty();
        if (m_terrainView) {
            if (hasOrigin) m_terrainView->setRouteOrigin(originLatitude, originLongitude);
            m_terrainView->setTerrainChunks(std::move(chunks));
        }
        updateTerrainLayout();
    }

    void setTerrainCameraPose(const Terrain3D::TerrainCameraPose &pose)
    {
        if (m_terrainView && m_hasTerrainScene) m_terrainView->setCameraPose(pose);
    }

    void clearTerrainScene()
    {
        m_hasTerrainScene = false;
        if (m_terrainView) {
            m_terrainView->setTerrainChunks({});
            m_terrainView->clearCameraPose();
        }
        updateTerrainLayout();
    }

    void applyRouteSnapshot(const RouteRideSnapshot &snapshot)
    {
        if (!m_routeMode) return;
        m_routeProgressMeters = snapshot.routePositionMeters;
        if (m_routeProfile) m_routeProfile->setProgress(snapshot.routePositionMeters);
        const QString gradeText = m_route.hasElevation
            ? QStringLiteral("Grade %1%2%")
                  .arg(snapshot.currentGradePercent > 0.0 ? QStringLiteral("+") : QString())
                  .arg(QString::number(snapshot.currentGradePercent, 'f', 1))
            : QStringLiteral("Grade —");
        m_expectedIntensityLabel->setText(gradeText);
        QString detail;
        if (snapshot.state == RouteRideSnapshot::State::Idle) {
            detail = QStringLiteral("Press Start to begin route");
        } else if (snapshot.state == RouteRideSnapshot::State::Paused) {
            detail = QStringLiteral("Paused · %1 km completed")
                .arg(snapshot.routePositionMeters / 1000.0, 0, 'f', 1);
        } else if (snapshot.state == RouteRideSnapshot::State::Finished) {
            detail = QStringLiteral("Route complete · %1 km")
                .arg(m_route.distanceMeters / 1000.0, 0, 'f', 1);
        } else if (!snapshot.speedAvailable) {
            detail = QStringLiteral("Waiting for trainer / wheel speed data · %1 km remaining")
                .arg(snapshot.remainingDistanceMeters / 1000.0, 0, 'f', 1);
        } else {
            detail = QStringLiteral("%1 m elevation · %2 km remaining")
                .arg(snapshot.currentElevationMeters, 0, 'f', 0)
                .arg(snapshot.remainingDistanceMeters / 1000.0, 0, 'f', 1);
            if (snapshot.nextSegmentIndex >= 0) {
                detail += QStringLiteral(" · next terrain in %1 m")
                    .arg(qRound(snapshot.distanceToNextSegmentMeters));
            }
        }
        m_expectedSubLabel->setText(detail);
        m_clockLabel->setText(QStringLiteral("%1 · %2 / %3 km · %4 / %5 m · %6")
            .arg(clockText(snapshot.elapsedSeconds))
            .arg(snapshot.routePositionMeters / 1000.0, 0, 'f', 1)
            .arg(m_route.distanceMeters / 1000.0, 0, 'f', 1)
            .arg(qRound(snapshot.completedAscentMeters))
            .arg(qRound(m_route.ascentMeters))
            .arg(formatEtaText(snapshot.estimatedRemainingSeconds)));

        const int segmentCount = m_route.segments.size();
        constexpr int maximumVisibleRouteSegments = 12;
        if (segmentCount > maximumVisibleRouteSegments && snapshot.currentSegmentIndex >= 0 &&
            (snapshot.currentSegmentIndex < m_routeVisibleSegmentStart ||
             snapshot.currentSegmentIndex >= m_routeVisibleSegmentStart + maximumVisibleRouteSegments)) {
            rebuildRouteSegmentsList(snapshot.currentSegmentIndex);
        }
        if (snapshot.currentSegmentIndex >= 0) {
            m_stepCounterLabel->setText(QStringLiteral("%1 / %2")
                .arg(snapshot.currentSegmentIndex + 1).arg(segmentCount));
        } else {
            m_stepCounterLabel->setText(QStringLiteral("%1 segments").arg(segmentCount));
        }
        for (int i = 0; i < m_routeSegmentFrames.size(); ++i) {
            const int routeSegmentIndex = m_routeVisibleSegmentStart + i;
            QFrame *frame = m_routeSegmentFrames.at(i);
            QLabel *label = m_routeSegmentLabels.at(i);
            const QColor color = m_routeSegmentColors.at(i);
            const int radius = qRound(m_segHeight * 0.28);
            if (routeSegmentIndex == snapshot.currentSegmentIndex) {
                frame->setStyleSheet(QString("QFrame{background:rgba(%1,%2,%3,55);border:2px solid %4;border-radius:%5px;}")
                    .arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.name()).arg(radius));
                label->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(m_segFontPx));
            } else if (routeSegmentIndex < snapshot.currentSegmentIndex) {
                frame->setStyleSheet(QString("QFrame{background:rgba(255,255,255,8);border:1px solid rgba(255,255,255,18);border-radius:%1px;}").arg(radius));
                label->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#758195;background:transparent;border:0;").arg(m_segFontPx));
            } else {
                frame->setStyleSheet(QString("QFrame{background:rgba(%1,%2,%3,18);border:1px solid rgba(%1,%2,%3,65);border-radius:%4px;}")
                    .arg(color.red()).arg(color.green()).arg(color.blue()).arg(radius));
                label->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#dce5f2;background:transparent;border:0;").arg(m_segFontPx));
            }
        }
    }

    void rebuildRouteSegmentsList(int currentIndex = 0)
    {
        constexpr int maximumVisibleRouteSegments = 12;
        const int segmentCount = m_route.segments.size();
        m_routeVisibleSegmentStart = segmentCount > maximumVisibleRouteSegments
            ? qBound(0, currentIndex - 2, segmentCount - maximumVisibleRouteSegments)
            : 0;
        const int visibleEnd = qMin(segmentCount, m_routeVisibleSegmentStart + maximumVisibleRouteSegments);
        m_segments.clear();
        m_routeSegmentFrames.clear();
        m_routeSegmentLabels.clear();
        m_routeSegmentColors.clear();
        while (QLayoutItem *item = m_segmentsLayout->takeAt(0)) {
            if (QWidget *widget = item->widget()) {
                widget->hide();
                widget->setParent(nullptr);
                widget->deleteLater();
            }
            delete item;
        }
        const int rowHeight = qMax(42, m_segHeight);
        for (int i = m_routeVisibleSegmentStart; i < visibleEnd; ++i) {
            const RouteSegment &segment = m_route.segments.at(i);
            const QColor color = RouteAnalyzer::colorForTerrain(segment.kind);
            QString kind;
            switch (segment.kind) {
            case TerrainKind::Flat: kind = QStringLiteral("Flat"); break;
            case TerrainKind::GentleClimb: kind = QStringLiteral("Gentle climb"); break;
            case TerrainKind::Climb: kind = QStringLiteral("Climb"); break;
            case TerrainKind::HardClimb: kind = QStringLiteral("Hard climb"); break;
            case TerrainKind::SteepClimb: kind = QStringLiteral("Steep climb"); break;
            case TerrainKind::Descent: kind = QStringLiteral("Descent"); break;
            case TerrainKind::Unknown: kind = QStringLiteral("Flat"); break;
            }
            QString summary;
            if (segment.kind == TerrainKind::Flat || segment.kind == TerrainKind::Unknown) {
                summary = QStringLiteral("%1 · %2 · %3% avg")
                    .arg(kind, formatSegmentDistance(segment.lengthMeters()))
                    .arg(segment.averageGradePercent, 0, 'f', 1);
            } else if (segment.kind == TerrainKind::Descent) {
                summary = QStringLiteral("%1 · %2 · %3% avg · -%4 m")
                    .arg(kind, formatSegmentDistance(segment.lengthMeters()))
                    .arg(segment.averageGradePercent, 0, 'f', 1)
                    .arg(qRound(segment.descentMeters));
            } else {
                summary = QStringLiteral("%1 · %2 · %3% avg · +%4 m")
                    .arg(kind, formatSegmentDistance(segment.lengthMeters()))
                    .arg(segment.averageGradePercent, 0, 'f', 1)
                    .arg(qRound(segment.ascentMeters));
            }
            auto *frame = new QFrame(m_segmentsHost);
            frame->setFixedHeight(rowHeight);
            auto *layout = new QHBoxLayout(frame);
            layout->setContentsMargins(12, 0, 12, 0);
            auto *swatch = new QLabel(frame);
            swatch->setFixedSize(qMax(10, rowHeight / 4), qMax(10, rowHeight / 4));
            swatch->setStyleSheet(QString("background:%1;border-radius:%2px;border:0;")
                .arg(color.name()).arg(qMax(3, rowHeight / 8)));
            auto *label = new QLabel(summary, frame);
            label->setWordWrap(false);
            label->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#dce5f2;background:transparent;border:0;").arg(m_segFontPx));
            layout->addWidget(swatch);
            layout->addWidget(label, 1);
            m_segmentsLayout->addWidget(frame);
            m_routeSegmentFrames.append(frame);
            m_routeSegmentLabels.append(label);
            m_routeSegmentColors.append(color);
        }
        m_segmentsLayout->addStretch(1);
    }

    static QString checkpointFilePath()
    {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(dir);
        return dir + QStringLiteral("/active-ride-checkpoint.json");
    }

    static void clearCheckpointFile()
    {
        QFile::remove(checkpointFilePath());
    }

    void saveCheckpoint() const
    {
        if (m_samples.isEmpty() || m_recordingSaved) return;
        QSaveFile file(checkpointFilePath());
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(buildRecordedActivity().toJson()).toJson(QJsonDocument::Compact));
            file.commit();
        }
    }

    bool hasRecordedData() const { return !m_samples.isEmpty(); }
    bool hasUnsavedRecording() const { return hasRecordedData() && !m_recordingSaved; }
    void markRecordingSaved() { m_recordingSaved = true; clearCheckpointFile(); }
    QWidget *hudContent() const { return m_hudContent; }
    void setAudioCoachEnabled(bool enabled) { m_audioCoachEnabled = enabled; }
    void setCountdownHandler(const std::function<void(int)> &handler) { m_onCountdown = handler; }
    void setVoiceBusyHandler(const std::function<bool()> &handler) { m_voiceBusy = handler; }
    void setRideControlHandlers(const std::function<void(int)> &onBiasDelta,
                                const std::function<void()> &onBiasReset,
                                const std::function<void()> &onToggleErg,
                                const std::function<void(int)> &onResistanceDelta,
                                const std::function<void()> &onSkipInterval)
    {
        m_onBiasDelta = onBiasDelta;
        m_onBiasReset = onBiasReset;
        m_onToggleErg = onToggleErg;
        m_onResistanceDelta = onResistanceDelta;
        m_onSkipInterval = onSkipInterval;
    }
    void showSubtitle(const QString &text) { if (m_subtitle) m_subtitle->showText(text); }
    void setSubtitleWord(int start, int length) { if (m_subtitle) m_subtitle->setWord(start, length); }
    void finishSubtitle() { if (m_subtitle) m_subtitle->finishText(); }

    void setPowerMatchStatus(bool active, int offsetWatts)
    {
        if (!m_powerTitleLabel) return;
        const int smoothingSeconds = QSettings().value(QStringLiteral("presentation/dataSmoothingSeconds"), 3).toInt();
        QString title = smoothingSeconds > 0
            ? QStringLiteral("Power (%1s)").arg(smoothingSeconds)
            : QStringLiteral("Power");
        if (active) {
            const QString sign = offsetWatts >= 0 ? QStringLiteral("+") : QString();
            title += QString(" · PM (%1%2W)").arg(sign).arg(offsetWatts);
        }
        m_powerTitleLabel->setText(title);
    }

    void setPostRideStatus(const QString &text, const QColor &color)
    {
        if (!m_postRideStatusLabel) return;
        const int px = qMax(15, qRound(computeFullscreenMetrics(this).screenH * 0.022));
        m_postRideStatusLabel->setText(text);
        m_postRideStatusLabel->setStyleSheet(
            QString("font-size:%1px;font-weight:600;color:%2;background:transparent;")
                .arg(px).arg(color.name()));
        m_postRideStatusLabel->setVisible(!text.trimmed().isEmpty());
    }
    void clearPostRideStatus()
    {
        if (!m_postRideStatusLabel) return;
        m_postRideStatusLabel->clear();
        m_postRideStatusLabel->hide();
    }

    void applySnapshot(const WorkoutSnapshot &s, WorkoutEngine &engine)
    {
        const double currentSpeedKmh = (s.telemetry.speedAvailable && s.telemetry.speedKmh > 0.1)
            ? s.telemetry.speedKmh
            : computeCyclingSpeedKmh(s.telemetry.powerAvailable ? s.telemetry.powerWatts : 0.0, m_riderWeightKg);

        if (s.state == WorkoutSnapshot::State::Running) {
            if (!m_recordingActive) {
                m_recordingActive = true;
                if (m_startedAtSec == 0) {
                    m_startedAtSec = QDateTime::currentDateTimeUtc().toSecsSinceEpoch();
                }
            }
            while (m_lastRecordedElapsedSec < s.elapsedSeconds) {
                ++m_lastRecordedElapsedSec;
                recordOneSecondSample(m_lastRecordedElapsedSec, s, currentSpeedKmh, engine);
            }
        } else {
            flushPendingRrIntervals(engine);
        }

        // Update top clock.
        m_clockLabel->setText(QString("%1 / %2  ·  IF %3  ·  TSS %4  ·  FTP %5 W")
                                  .arg(clockText(s.elapsedSeconds),
                                       clockText(m_workout.durationSeconds),
                                       QString::number(m_planMetrics.intensityFactor, 'f', 2))
                                  .arg(qRound(m_planMetrics.tss))
                                  .arg(m_ftp));
        if (s.state == WorkoutSnapshot::State::Running || s.state == WorkoutSnapshot::State::Finished) {
            m_hasStartedOnce = true;
        }
        updateControlButtons(s.state);

        // Update 6 metric boxes.
        const bool showSpeed = s.telemetry.speedAvailable || s.telemetry.powerAvailable;
        m_speedVal->setText(showSpeed ? QString("%1 km/h").arg(QString::number(currentSpeedKmh, 'f', 1)) : QStringLiteral("—"));
        if (m_speedAvg) {
            m_speedAvg->setText(m_speedCount > 0
                ? QString("AVG %1 km/h").arg(QString::number(m_speedSum / m_speedCount, 'f', 1))
                : QStringLiteral("AVG —"));
        }
        if (m_speedMax) m_speedMax->setText(m_speedCount > 0 ? QString("MAX %1 km/h").arg(QString::number(m_maxSpeed, 'f', 1)) : QStringLiteral("MAX —"));

        m_cadenceVal->setText(s.telemetry.cadenceAvailable ? QString("%1 rpm").arg(s.telemetry.cadenceRpm) : QStringLiteral("—"));
        if (m_cadenceAvg) {
            m_cadenceAvg->setText(m_cadenceCount > 0
                ? QString("AVG %1 rpm").arg(qRound(static_cast<double>(m_cadenceSum) / m_cadenceCount))
                : QStringLiteral("AVG —"));
        }
        if (m_cadenceMax) m_cadenceMax->setText(m_cadenceCount > 0 ? QString("MAX %1 rpm").arg(m_maxCadence) : QStringLiteral("MAX —"));

        m_powerVal->setText(s.telemetry.powerAvailable ? QString("%1 W").arg(qRound(s.telemetry.powerWatts)) : QStringLiteral("—"));
        if (m_powerAvg) {
            m_powerAvg->setText(m_powerCount > 0
                ? QString("AVG %1 W").arg(qRound(m_powerSum / m_powerCount))
                : QStringLiteral("AVG —"));
        }
        if (m_powerMax) m_powerMax->setText(m_powerCount > 0 ? QString("MAX %1 W").arg(qRound(m_maxPower)) : QStringLiteral("MAX —"));

        m_energyVal->setText(QString("%1 kcal").arg(qRound(m_totalWorkKj)));
        m_distVal->setText(QString("%1 km").arg(QString::number(m_distanceMeters / 1000.0, 'f', 2)));

        if (s.telemetry.heartRateAvailable && s.telemetry.heartRateBpm > 0) {
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            m_hrSamples.append(qMakePair(nowMs, s.telemetry.heartRateBpm));
            while (!m_hrSamples.isEmpty() && nowMs - m_hrSamples.first().first > 2000)
                m_hrSamples.removeFirst();
            int hrTotal = 0;
            for (const auto &sample : m_hrSamples) hrTotal += sample.second;
            const int averagedBpm = m_hrSamples.isEmpty()
                ? s.telemetry.heartRateBpm
                : qRound(double(hrTotal) / m_hrSamples.size());
            const QColor zc = heartRateZoneColor(averagedBpm);
            m_activeHrColor = zc;
            m_hrVal->setText(QString("%1 bpm").arg(averagedBpm));
            m_hrVal->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;")
                                       .arg(m_hrVal->font().pixelSize() > 0 ? m_hrVal->font().pixelSize() : 46)
                                       .arg(zc.name()));
            m_currentHrBpm = qBound(30, averagedBpm, 220);
            const int intervalMs = qRound(60000.0 / m_currentHrBpm);
            const bool wasActive = m_hrBeatTimer->isActive();
            m_hrBeatTimer->setInterval(intervalMs);
            if (!wasActive) {
                setHeartBeatVisual(true);
                m_hrPulseOffTimer->start(qMin(180, qMax(80, intervalMs / 3)));
                m_hrBeatTimer->start();
            }
        } else {
            m_hrVal->setText(s.telemetry.heartRateAvailable ? QStringLiteral("0 bpm") : QStringLiteral("—"));
            m_hrSamples.clear();
            m_currentHrBpm = 0;
            m_hrBeatTimer->stop();
            m_hrPulseOffTimer->stop();
            setHeartBeatVisual(false);
        }
        m_hrAvg->setText(m_hrCount > 0
            ? QString("AVG %1 bpm").arg(qRound(static_cast<double>(m_hrSum) / m_hrCount))
            : QStringLiteral("AVG —"));
        if (m_hrMax) m_hrMax->setText(m_hrCount > 0 ? QString("MAX %1 bpm").arg(m_maxHrRecorded) : QStringLiteral("MAX —"));

        // Update expected intensity + shrinking bar + left segment checklist + live chart.
        if (m_textEventBanner) {
            const bool showBanner = (s.state == WorkoutSnapshot::State::Running && !s.activeTextEvent.trimmed().isEmpty());
            if (showBanner) {
                m_textEventBanner->setText(s.activeTextEvent);
            }
            m_textEventBanner->setVisible(showBanner);
        }

        if (s.intervalIndex >= 0 && s.intervalIndex < m_workout.intervals.size()) {
            const auto &iv = s.interval;
            const int targetW = qRound(s.targetPowerWatts);
            const int pctFtp = qRound(s.targetPowerFraction * 100.0 * s.intensityBiasPercent / 100.0);
            const QColor zoneColor = s.intervalIsFreeRide
                ? QColor("#65d8ff")
                : workoutPowerZoneColor(s.targetPowerFraction * s.intensityBiasPercent / 100.0);

            m_expectedIntensityLabel->setText(s.intervalIsFreeRide
                ? QStringLiteral("FREE RIDE")
                : QString("Target  %1 W").arg(targetW));
            QString sub = s.intervalIsFreeRide
                ? QString("Resistance %1%").arg(s.manualResistancePercent)
                : (s.intensityBiasPercent != 100
                    ? QString("%1% FTP (%2% bias)").arg(pctFtp).arg(s.intensityBiasPercent)
                    : QString("%1% FTP").arg(pctFtp));
            int cadenceMin = iv.cadenceMinRpm;
            int cadenceMax = iv.cadenceMaxRpm;
            if (iv.cadenceTargetRpm > 0 && (cadenceMin <= 0 || cadenceMax <= 0)) {
                cadenceMin = qMax(1, iv.cadenceTargetRpm - 5);
                cadenceMax = iv.cadenceTargetRpm + 5;
            }
            if (iv.cadenceTargetRpm > 0) {
                sub += QString("  ·  Cadence %1–%2 rpm").arg(cadenceMin).arg(cadenceMax);
            }

            const auto powerCue = (!s.intervalIsFreeRide && s.ergEnabled && s.telemetry.powerAvailable && s.state == WorkoutSnapshot::State::Running)
                ? WorkoutCoaching::evaluatePower(s.telemetry.powerWatts, targetW)
                : WorkoutCoaching::Cue::Unavailable;
            const auto cadenceCue = s.telemetry.cadenceAvailable && s.state == WorkoutSnapshot::State::Running
                ? WorkoutCoaching::evaluateCadence(s.telemetry.cadenceRpm, cadenceMin, cadenceMax, iv.cadenceTargetRpm)
                : WorkoutCoaching::Cue::Unavailable;

            const QString powerArrow = powerCue == WorkoutCoaching::Cue::TooLow ? QStringLiteral("↑ POWER TOO LOW · RIDE HARDER")
                : powerCue == WorkoutCoaching::Cue::TooHigh ? QStringLiteral("↓ POWER TOO HIGH · EASE OFF") : QString();
            const QString cadenceArrow = cadenceCue == WorkoutCoaching::Cue::TooLow ? QStringLiteral("↑ SPIN FASTER")
                : cadenceCue == WorkoutCoaching::Cue::TooHigh ? QStringLiteral("↓ SLOW CADENCE") : QString();
            if (!powerArrow.isEmpty()) sub += QString("  ·  %1").arg(powerArrow);
            if (!cadenceArrow.isEmpty()) sub += QString("  ·  %1").arg(cadenceArrow);

            const auto powerBand = (!s.intervalIsFreeRide && s.ergEnabled && s.telemetry.powerAvailable && s.state == WorkoutSnapshot::State::Running)
                ? WorkoutCoaching::evaluatePowerBand(s.telemetry.powerWatts, targetW)
                : WorkoutCoaching::PowerBand::Unavailable;
            const QColor powerColor = (powerBand == WorkoutCoaching::PowerBand::Low || powerBand == WorkoutCoaching::PowerBand::High)
                ? QColor("#ff4f5e")
                : ((powerBand == WorkoutCoaching::PowerBand::SlightlyLow || powerBand == WorkoutCoaching::PowerBand::SlightlyHigh)
                    ? QColor("#f5bd4f")
                    : (powerBand == WorkoutCoaching::PowerBand::OnTarget ? QColor("#69ff94") : QColor("#f5bd4f")));
            const QColor cadenceColor = (cadenceCue == WorkoutCoaching::Cue::TooLow || cadenceCue == WorkoutCoaching::Cue::TooHigh)
                ? QColor("#ff4f5e") : (cadenceCue == WorkoutCoaching::Cue::OnTarget ? QColor("#69ff94") : QColor("#35d07f"));
            const int powerFontPx = qMax(24, m_powerVal->font().pixelSize() > 0 ? m_powerVal->font().pixelSize() : 42);
            const int cadenceFontPx = qMax(24, m_cadenceVal->font().pixelSize() > 0 ? m_cadenceVal->font().pixelSize() : 42);
            m_powerVal->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;").arg(powerFontPx).arg(powerColor.name()));
            m_cadenceVal->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;").arg(cadenceFontPx).arg(cadenceColor.name()));
            const QColor cueColor = (!powerArrow.isEmpty() || !cadenceArrow.isEmpty()) ? QColor("#ff647c") : QColor("#b8c5d6");
            const int subFontPx = qMax(13, m_expectedSubLabel->font().pixelSize() > 0 ? m_expectedSubLabel->font().pixelSize() : 20);
            m_expectedSubLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:%2;background:transparent;border:0;").arg(subFontPx).arg(cueColor.name()));
            m_expectedSubLabel->setText(sub);

            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            const bool deviating = !powerArrow.isEmpty() || !cadenceArrow.isEmpty();
            if (s.state == WorkoutSnapshot::State::Running && deviating) {
                if (m_coachDeviationSinceMs == 0) m_coachDeviationSinceMs = nowMs;
                if (m_audioCoachEnabled &&
                    nowMs - m_coachDeviationSinceMs >= 3000 && nowMs - m_lastCoachSoundMs >= 8000) {
                    playEmbeddedSoundAsync(QStringLiteral(":/sounds/countdown_go.wav"));
                    m_lastCoachSoundMs = nowMs;
                }
            } else {
                m_coachDeviationSinceMs = 0;
            }
            m_intervalLeftLabel->setText(iv.durationMeters > 0.0
                ? QString("%1 m").arg(qRound(s.intervalRemainingMeters))
                : clockText(s.intervalRemainingSeconds));

            double intervalPowerSum = 0.0;
            int intervalPowerCount = 0;
            for (const ActivitySample &sample : m_samples) {
                if (sample.intervalIndex == s.intervalIndex && sample.hasPower) {
                    intervalPowerSum += sample.powerWatts;
                    ++intervalPowerCount;
                }
            }
            m_intervalAvgLabel->setText(intervalPowerCount > 0
                ? QString("| Interval AVG %1 W").arg(qRound(intervalPowerSum / intervalPowerCount))
                : QString("| Interval AVG — W"));

            const bool blinkCountdown = s.state == WorkoutSnapshot::State::Running &&
                iv.durationMeters <= 0.0 && s.intervalRemainingSeconds > 0 && s.intervalRemainingSeconds <= 5;
            if (blinkCountdown) {
                if (!m_intervalBlinkTimer->isActive()) {
                    m_intervalBlinkOn = false;
                    m_intervalBlinkTimer->start();
                }
            } else {
                m_intervalBlinkTimer->stop();
                m_intervalBlinkOn = false;
                m_intervalLeftLabel->setStyleSheet(
                    QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;")
                        .arg(m_intervalCountdownFontPx));
            }

            const double remRatio = iv.durationMeters > 0.0
                ? 1.0 - s.intervalProgress
                : (iv.durationSeconds > 0
                    ? static_cast<double>(s.intervalRemainingSeconds) / static_cast<double>(iv.durationSeconds)
                    : 0.0);
            m_intervalBar->setState(remRatio, zoneColor);
            updateSegmentHighlight(s.intervalIndex, s.intervalRemainingSeconds);
            m_stepCounterLabel->setText(QString("%1 / %2").arg(s.intervalIndex + 1).arg(m_workout.intervals.size()));
        }

        m_chart->setLiveTrace(m_samples, s.elapsedSeconds, true);

        updateRideControls(s);
    }

    void updateRideControls(const WorkoutSnapshot &s)
    {
        const bool activeOrPaused = (s.state == WorkoutSnapshot::State::Running || s.state == WorkoutSnapshot::State::Paused);
        const int ctrlFontPx = qMax(14, qRound(computeFullscreenMetrics(this).screenH * 0.019));
        if (m_biasValueBtn) {
            m_biasValueBtn->setText(QString("%1%").arg(s.intensityBiasPercent));
        }
        if (m_biasDownBtn) m_biasDownBtn->setEnabled(s.intensityBiasPercent > 50);
        if (m_biasUpBtn) m_biasUpBtn->setEnabled(s.intensityBiasPercent < 150);

        const bool resistanceMode = (!s.ergEnabled || s.intervalIsFreeRide);
        if (m_ergToggleBtn) {
            m_ergToggleBtn->setText(resistanceMode
                ? QString("RES %1%").arg(s.manualResistancePercent)
                : QStringLiteral("ERG ON"));
            const QString accentBorder = resistanceMode ? QStringLiteral("#f5bd4f") : QStringLiteral("#69ff94");
            const QString accentText = resistanceMode ? QStringLiteral("#f5bd4f") : QStringLiteral("#69ff94");
            m_ergToggleBtn->setStyleSheet(QString(
                "QPushButton{font-size:%1px;font-weight:700;color:%2;"
                "background:rgba(255,255,255,20);border:1px solid %3;"
                "border-radius:10px;padding:6px 12px;}"
                "QPushButton:hover{background:rgba(255,255,255,38);}")
                .arg(ctrlFontPx).arg(accentText, accentBorder));
        }
        if (m_resDownBtn) {
            m_resDownBtn->setVisible(resistanceMode);
            m_resDownBtn->setEnabled(s.manualResistancePercent > 0);
        }
        if (m_resUpBtn) {
            m_resUpBtn->setVisible(resistanceMode);
            m_resUpBtn->setEnabled(s.manualResistancePercent < 100);
        }
        if (m_skipIntervalBtn) {
            m_skipIntervalBtn->setEnabled(activeOrPaused);
        }
    }

    void updateHrvMetricsFromIntervals(const QList<double> &intervals)
    {
        for (double rr : intervals) {
            if (rr >= 250.0 && rr <= 2500.0)
                m_rrHistory.append(rr);
        }
        while (m_rrHistory.size() > 60) m_rrHistory.removeFirst();
        if (m_rrHistory.size() < 2) return;

        double squaredDiffSum = 0.0;
        for (int i = 1; i < m_rrHistory.size(); ++i) {
            const double diff = m_rrHistory.at(i) - m_rrHistory.at(i - 1);
            squaredDiffSum += diff * diff;
        }
        const double rmssd = std::sqrt(squaredDiffSum / (m_rrHistory.size() - 1));
        if (!std::isfinite(rmssd)) return;

        m_hrvSum += rmssd;
        ++m_hrvCount;
        m_maxHrv = qMax(m_maxHrv, rmssd);
        if (m_hrvCard) m_hrvCard->setVisible(true);
        if (m_hrvVal) m_hrvVal->setText(QString("%1 ms").arg(qRound(rmssd)));
        if (m_hrvAvg) m_hrvAvg->setText(QString("AVG %1 ms").arg(qRound(m_hrvSum / m_hrvCount)));
        if (m_hrvMax) m_hrvMax->setText(QString("MAX %1 ms").arg(qRound(m_maxHrv)));
    }

    void flushPendingRrIntervals(WorkoutEngine &engine)
    {
        if (m_samples.isEmpty()) return;
        const QList<double> pending = engine.takeRrIntervals();
        if (pending.isEmpty()) return;
        m_samples.last().rrIntervalsMs.append(pending);
        updateHrvMetricsFromIntervals(pending);
    }

    RecordedActivity buildRecordedActivity() const
    {
        RecordedActivity a;
        a.workoutId = m_workout.id;
        a.workoutName = m_workout.name;
        if (m_routeMode) {
            a.routeId = m_route.id;
            a.routeName = m_route.name;
            a.routeDistanceMeters = m_route.distanceMeters;
            a.routeCompletedDistanceMeters = qBound(0.0, m_routeProgressMeters, m_route.distanceMeters);
            a.routeAscentMeters = m_route.ascentMeters;
            a.routeDescentMeters = m_route.descentMeters;
        }
        a.startedAtSec = m_startedAtSec > 0 ? m_startedAtSec : QDateTime::currentDateTimeUtc().toSecsSinceEpoch();
        a.endedAtSec = m_samples.isEmpty() ? a.startedAtSec : m_samples.last().timestampSec;
        a.durationSeconds = m_samples.size();
        a.elapsedSeconds = static_cast<int>(qMax<qint64>(a.durationSeconds, a.endedAtSec - a.startedAtSec));
        a.ftpWatts = m_ftp;
        a.avgPowerWatts = m_powerCount > 0 ? (m_powerSum / m_powerCount) : 0.0;
        a.maxPowerWatts = m_maxPower;
        a.totalWorkKj = m_totalWorkKj;
        a.avgHeartRate = m_hrCount > 0 ? qRound(static_cast<double>(m_hrSum) / m_hrCount) : 0;
        a.maxHeartRate = m_maxHrRecorded;
        a.avgCadence = m_cadenceCount > 0 ? qRound(static_cast<double>(m_cadenceSum) / m_cadenceCount) : 0;
        a.maxCadence = m_maxCadence;
        a.avgSpeedKmh = m_speedCount > 0 ? (m_speedSum / m_speedCount) : 0.0;
        a.maxSpeedKmh = m_maxSpeed;
        a.distanceMeters = m_distanceMeters;
        a.samples = m_samples;

        // Compute recorded NP, IF, TSS from 1 Hz power samples.
        if (!m_samples.isEmpty()) {
            double np = 0.0;
            if (m_samples.size() >= 30) {
                double win = 0.0;
                for (int i = 0; i < 30; ++i) win += m_samples[i].powerWatts;
                double sum4 = std::pow(win / 30.0, 4.0);
                int cnt = 1;
                for (int i = 30; i < m_samples.size(); ++i) {
                    win += m_samples[i].powerWatts - m_samples[i - 30].powerWatts;
                    sum4 += std::pow(win / 30.0, 4.0);
                    ++cnt;
                }
                np = std::pow(sum4 / static_cast<double>(cnt), 0.25);
            } else {
                np = a.avgPowerWatts;
            }
            a.normalizedPowerWatts = np;
            a.intensityFactor = np / static_cast<double>(qMax(1, m_ftp));
            a.tss = (static_cast<double>(a.durationSeconds) * np * a.intensityFactor)
                  / (static_cast<double>(qMax(1, m_ftp)) * 3600.0) * 100.0;
        }

        for (auto it = m_lapAccums.cbegin(); it != m_lapAccums.cend(); ++it) {
            const LapAccum &acc = it.value();
            if (acc.timerSec <= 0) continue;
            ActivityLap lap;
            lap.lapIndex = acc.lapIndex;
            lap.name = acc.name;
            lap.startTimeSec = acc.startTimeSec;
            lap.totalElapsedSec = acc.timerSec;
            lap.totalTimerSec = acc.timerSec;
            lap.distanceMeters = acc.distanceMeters;
            lap.avgPowerWatts = acc.powerCount > 0 ? (acc.powerSum / acc.powerCount) : 0.0;
            lap.maxPowerWatts = acc.maxPower;
            lap.avgHeartRate = acc.hrCount > 0 ? qRound(static_cast<double>(acc.hrSum) / acc.hrCount) : 0;
            lap.maxHeartRate = acc.maxHr;
            lap.avgCadence = acc.cadenceCount > 0 ? qRound(static_cast<double>(acc.cadenceSum) / acc.cadenceCount) : 0;
            lap.maxCadence = acc.maxCadence;
            lap.avgSpeedKmh = acc.speedCount > 0 ? (acc.speedSum / acc.speedCount) : 0.0;
            lap.maxSpeedKmh = acc.maxSpeed;
            a.laps.append(lap);
        }
        std::sort(a.laps.begin(), a.laps.end(), [](const ActivityLap &x, const ActivityLap &y) {
            return x.lapIndex < y.lapIndex;
        });
        return a;
    }

    void resizeEvent(QResizeEvent *event) override
    {
        AmbientDialog::resizeEvent(event);
        if (m_hudContent) {
            m_hudContent->setGeometry(rect());
        }
        if (m_countdownOverlay) {
            m_countdownOverlay->setGeometry(rect());
            m_countdownOverlay->raise();
        }
        if (m_exitOverlay) {
            m_exitOverlay->setGeometry(rect());
            m_exitOverlay->raise();
        }
    }

    void reject() override {}

private:
    void updateTerrainLayout()
    {
        if (!m_terrainView || !m_routeProfile ||
            !m_routeVisualizationHost || !m_routeVisualizationLayout) return;
        if (m_routeMode) {
            m_routeVisualizationHost->show();
            m_routeProfile->show();
            if (m_hasTerrainScene) {
                m_terrainView->show();
                m_routeVisualizationLayout->setStretchFactor(m_terrainView, 7);
                m_routeVisualizationLayout->setStretchFactor(m_routeProfile, 3);
            } else {
                m_terrainView->hide();
                m_routeVisualizationLayout->setStretchFactor(m_routeProfile, 1);
            }
        } else {
            m_routeVisualizationHost->hide();
        }
    }

    struct SegmentWidgets {
        QFrame *frame = nullptr;
        QLabel *icon = nullptr;
        QLabel *name = nullptr;
        QLabel *time = nullptr;
        QColor zoneColor;
        int durationSec = 0;
    };

    struct LapAccum {
        int lapIndex = 0;
        QString name;
        qint64 startTimeSec = 0;
        int timerSec = 0;
        double distanceMeters = 0.0;
        double powerSum = 0.0;
        double maxPower = 0.0;
        int powerCount = 0;
        qint64 hrSum = 0;
        int maxHr = 0;
        int hrCount = 0;
        qint64 cadenceSum = 0;
        int maxCadence = 0;
        int cadenceCount = 0;
        double speedSum = 0.0;
        double maxSpeed = 0.0;
        int speedCount = 0;
    };

    void resetRecordingState()
    {
        cancelCountdown();
        cancelExitConfirmOverlay();
        m_pausedByExitPrompt = false;
        m_currentState = WorkoutSnapshot::State::Idle;
        m_hasStartedOnce = false;
        m_recordingActive = false;
        m_recordingSaved = false;
        m_startedAtSec = 0;
        m_lastRecordedElapsedSec = -1;
        m_samples.clear();
        m_lapAccums.clear();
        m_powerSum = 0.0; m_maxPower = 0.0; m_powerCount = 0;
        m_hrSum = 0; m_maxHrRecorded = 0; m_hrCount = 0;
        m_hrvSum = 0.0; m_maxHrv = 0.0; m_hrvCount = 0; m_rrHistory.clear();
        if (m_hrvCard) m_hrvCard->hide();
        if (m_hrvVal) m_hrvVal->setText(QStringLiteral("—"));
        if (m_hrvAvg) m_hrvAvg->setText(QStringLiteral("AVG —"));
        if (m_hrvMax) m_hrvMax->setText(QStringLiteral("MAX —"));
        m_cadenceSum = 0; m_maxCadence = 0; m_cadenceCount = 0;
        m_speedSum = 0.0; m_maxSpeed = 0.0; m_speedCount = 0;
        m_distanceMeters = 0.0;
        m_totalWorkKj = 0.0;
        m_lastHighlightedIndex = -2;
        m_coachDeviationSinceMs = 0;
        m_lastCoachSoundMs = 0;
        if (m_energyVal) m_energyVal->setText(QStringLiteral("0 kcal"));
        if (m_distVal) m_distVal->setText(QStringLiteral("0.00 km"));
        if (m_intervalBlinkTimer) m_intervalBlinkTimer->stop();
    }

    void handleStartClicked()
    {
        if (m_currentState == WorkoutSnapshot::State::Running || m_currentState == WorkoutSnapshot::State::Finished) {
            return;
        }
        if (!m_hasStartedOnce) {
            triggerStartWithCountdown();
        } else if (m_onPlay) {
            m_onPlay();
        }
    }

    void advanceCountdown()
    {
        if (!m_countdownActive) return;
        --m_countdownValue;
        if (m_countdownValue > 0) {
            if (m_countdownOverlay) m_countdownOverlay->setCount(m_countdownValue);
            if (m_onCountdown) m_onCountdown(m_countdownValue);
            if (m_countdownValue == 2) {
                playEmbeddedSoundAsync(QStringLiteral(":/sounds/countdown_2.wav"));
            } else if (m_countdownValue == 1) {
                playEmbeddedSoundAsync(QStringLiteral(":/sounds/countdown_1.wav"));
            }
            return;
        }
        m_countdownTimer->stop();
        completeCountdownWhenVoiceIdle(++m_countdownGeneration, 0);
    }

    // Let the spoken countdown finish before the workout starts (bounded wait).
    void completeCountdownWhenVoiceIdle(int generation, int waitedMs)
    {
        if (!m_countdownActive || generation != m_countdownGeneration) return;
        if (m_voiceBusy && waitedMs < 4000 && m_voiceBusy()) {
            QTimer::singleShot(100, this, [this, generation, waitedMs] {
                completeCountdownWhenVoiceIdle(generation, waitedMs + 100);
            });
            return;
        }
        cancelCountdown();
        m_hasStartedOnce = true;
        playEmbeddedSoundAsync(QStringLiteral(":/sounds/countdown_go.wav"));
        if (m_onPlay) m_onPlay();
    }

    void recordOneSecondSample(int elapsedSec, const WorkoutSnapshot &s, double speedKmh, WorkoutEngine &engine)
    {
        const qint64 ts = m_startedAtSec + elapsedSec;
        const double watts = s.telemetry.powerAvailable ? qMax(0.0, s.telemetry.powerWatts) : 0.0;
        m_distanceMeters += speedKmh / 3.6;
        m_totalWorkKj += watts / 1000.0;

        ActivitySample sample;
        sample.timestampSec = ts;
        sample.elapsedSec = elapsedSec;
        sample.intervalIndex = s.intervalIndex;
        sample.powerWatts = watts;
        sample.targetPowerWatts = s.targetPowerWatts;
        sample.cadenceRpm = s.telemetry.cadenceAvailable ? s.telemetry.cadenceRpm : 0;
        sample.heartRateBpm = s.telemetry.heartRateAvailable ? s.telemetry.heartRateBpm : 0;
        sample.speedKmh = speedKmh;
        sample.distanceMeters = m_distanceMeters;
        sample.caloriesKcal = m_totalWorkKj;
        sample.hasPower = s.telemetry.powerAvailable;
        sample.hasCadence = s.telemetry.cadenceAvailable;
        sample.hasHeartRate = s.telemetry.heartRateAvailable && s.telemetry.heartRateBpm > 0;
        sample.rrIntervalsMs = engine.takeRrIntervals();
        updateHrvMetricsFromIntervals(sample.rrIntervalsMs);
        sample.respirationRateBrpm = s.telemetry.respirationRateBrpm;
        sample.hasRespirationRate = s.telemetry.respirationRateAvailable;
        if (m_routeMode && m_route.isValid()) {
            const RoutePosition rp = RouteAnalyzer::positionAtDistance(m_route, m_routeProgressMeters);
            sample.latitude = rp.latitude;
            sample.longitude = rp.longitude;
            sample.hasPosition = rp.hasPosition;
            sample.elevationMeters = rp.elevationMeters;
            sample.hasElevation = rp.hasElevation;
        }
        m_samples.append(sample);
        if (m_samples.size() % 10 == 0) {
            saveCheckpoint();
        }

        if (sample.hasPower) {
            m_powerSum += watts;
            m_maxPower = qMax(m_maxPower, watts);
            ++m_powerCount;
        }
        if (sample.hasHeartRate) {
            m_hrSum += sample.heartRateBpm;
            m_maxHrRecorded = qMax(m_maxHrRecorded, sample.heartRateBpm);
            ++m_hrCount;
        }
        if (sample.hasCadence) {
            m_cadenceSum += sample.cadenceRpm;
            m_maxCadence = qMax(m_maxCadence, sample.cadenceRpm);
            ++m_cadenceCount;
        }
        m_speedSum += speedKmh;
        m_maxSpeed = qMax(m_maxSpeed, speedKmh);
        ++m_speedCount;

        if (s.intervalIndex >= 0) {
            LapAccum &acc = m_lapAccums[s.intervalIndex];
            if (acc.timerSec == 0) {
                acc.lapIndex = s.intervalIndex;
                acc.name = s.interval.name;
                acc.startTimeSec = ts;
            }
            ++acc.timerSec;
            acc.distanceMeters += speedKmh / 3.6;
            if (sample.hasPower) {
                acc.powerSum += watts;
                acc.maxPower = qMax(acc.maxPower, watts);
                ++acc.powerCount;
            }
            if (sample.hasHeartRate) {
                acc.hrSum += sample.heartRateBpm;
                acc.maxHr = qMax(acc.maxHr, sample.heartRateBpm);
                ++acc.hrCount;
            }
            if (sample.hasCadence) {
                acc.cadenceSum += sample.cadenceRpm;
                acc.maxCadence = qMax(acc.maxCadence, sample.cadenceRpm);
                ++acc.cadenceCount;
            }
            acc.speedSum += speedKmh;
            acc.maxSpeed = qMax(acc.maxSpeed, speedKmh);
            ++acc.speedCount;
        }
    }

    void rebuildSegmentsList()
    {
        m_segments.clear();
        while (QLayoutItem *item = m_segmentsLayout->takeAt(0)) {
            if (QWidget *w = item->widget()) {
                w->hide();
                w->setParent(nullptr);
                w->deleteLater();
            }
            delete item;
        }

        const int iconSize = qMax(18, qRound(m_segFontPx * 1.05));
        for (int i = 0; i < m_workout.intervals.size(); ++i) {
            const auto &iv = m_workout.intervals.at(i);
            const double avgFrac = (iv.startPowerFraction + iv.endPowerFraction) * 0.5;
            const QColor zoneColor = workoutPowerZoneColor(avgFrac);
            const bool isRamp = !qFuzzyCompare(iv.startPowerFraction, iv.endPowerFraction);

            QString labelText;
            if (isRamp) {
                labelText = (iv.endPowerFraction >= iv.startPowerFraction)
                    ? QStringLiteral("Ramp Up")
                    : QStringLiteral("Ramp Down");
            } else if (!iv.name.isEmpty() &&
                       iv.name.compare(QStringLiteral("SteadyState"), Qt::CaseInsensitive) != 0 &&
                       !iv.name.startsWith(QStringLiteral("Interval "), Qt::CaseInsensitive)) {
                labelText = QString("%1 · %2 W").arg(iv.name).arg(qRound(avgFrac * m_ftp));
            } else {
                labelText = QString("%1 W").arg(qRound(avgFrac * m_ftp));
            }

            auto *row = new QFrame(m_segmentsHost);
            row->setFixedHeight(m_segHeight);
            auto *rl = new QHBoxLayout(row);
            rl->setContentsMargins(12, 0, 12, 0);
            rl->setSpacing(10);

            auto *ic = new QLabel(row);
            ic->setFixedSize(iconSize + 2, iconSize + 2);
            ic->setAlignment(Qt::AlignCenter);
            ic->setStyleSheet(QStringLiteral("background:transparent;border:0;"));

            auto *nameLbl = new QLabel(labelText, row);
            nameLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#eef2f8;background:transparent;border:0;").arg(m_segFontPx));
            auto *timeLbl = new QLabel(iv.durationMeters > 0.0 ? QString("%1 m").arg(qRound(iv.durationMeters)) : clockText(iv.durationSeconds), row);
            timeLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            timeLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#d6deeb;background:transparent;border:0;").arg(m_segFontPx));

            rl->addWidget(ic);
            rl->addWidget(nameLbl, 1);
            rl->addWidget(timeLbl);
            m_segmentsLayout->addWidget(row);

            SegmentWidgets sw;
            sw.frame = row;
            sw.icon = ic;
            sw.name = nameLbl;
            sw.time = timeLbl;
            sw.zoneColor = zoneColor;
            sw.durationSec = iv.durationSeconds;
            m_segments.append(sw);
        }
        m_segmentsLayout->addStretch(1);
    }

    void updateSegmentHighlight(int activeIndex, int activeRemainingSec)
    {
        const int iconSize = qMax(18, qRound(m_segFontPx * 1.05));
        const int radius = qRound(m_segHeight * 0.28);
        const bool indexChanged = (activeIndex != m_lastHighlightedIndex);

        for (int i = 0; i < m_segments.size(); ++i) {
            auto &seg = m_segments[i];
            if (i == activeIndex) {
                seg.time->setText(clockText(activeRemainingSec));
            }
            if (!indexChanged) continue;

            if (activeIndex >= 0 && i < activeIndex) {
                seg.frame->setStyleSheet(QString(
                    "QFrame{background:rgba(105,255,148,20);border:1px solid rgba(105,255,148,75);border-radius:%1px;}")
                    .arg(radius));
                seg.frame->setGraphicsEffect(nullptr);
                seg.icon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/ok.png"), QSize(iconSize, iconSize), QColor("#69ff94")));
                seg.name->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#9ee8b8;background:transparent;border:0;").arg(m_segFontPx));
                seg.time->setText(clockText(seg.durationSec));
                seg.time->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#8ccca2;background:transparent;border:0;").arg(m_segFontPx));
            } else if (i == activeIndex) {
                seg.frame->setStyleSheet(QString(
                    "QFrame{background:rgba(%1,%2,%3,56);border:2px solid %4;border-radius:%5px;}")
                    .arg(seg.zoneColor.red()).arg(seg.zoneColor.green()).arg(seg.zoneColor.blue())
                    .arg(seg.zoneColor.name()).arg(radius));
                auto *glow = new QGraphicsDropShadowEffect(seg.frame);
                glow->setBlurRadius(20);
                glow->setOffset(0, 0);
                QColor gc = seg.zoneColor;
                gc.setAlpha(210);
                glow->setColor(gc);
                seg.frame->setGraphicsEffect(glow);
                seg.icon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/power.png"), QSize(iconSize, iconSize), seg.zoneColor));
                seg.name->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(m_segFontPx));
                seg.time->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(m_segFontPx));
            } else {
                seg.frame->setStyleSheet(QString(
                    "QFrame{background:rgba(%1,%2,%3,22);border:1px solid rgba(%1,%2,%3,70);border-radius:%4px;}")
                    .arg(seg.zoneColor.red()).arg(seg.zoneColor.green()).arg(seg.zoneColor.blue()).arg(radius));
                seg.frame->setGraphicsEffect(nullptr);
                seg.icon->clear();
                seg.name->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#dce5f2;background:transparent;border:0;").arg(m_segFontPx));
                seg.time->setText(clockText(seg.durationSec));
                seg.time->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;border:0;").arg(m_segFontPx));
            }
        }

        if (indexChanged) {
            m_lastHighlightedIndex = activeIndex;
            if (activeIndex >= 0 && activeIndex < m_segments.size() && m_segmentsScroll) {
                m_segmentsScroll->ensureWidgetVisible(m_segments[activeIndex].frame, 0, 36);
            }
        }
    }

    void updateControlButtons(WorkoutSnapshot::State state)
    {
        m_currentState = state;
        const bool isRunning = (state == WorkoutSnapshot::State::Running);
        const bool isPaused = (state == WorkoutSnapshot::State::Paused);
        const bool canPlayClick = (state == WorkoutSnapshot::State::Idle || isPaused);
        const bool canPauseClick = isRunning;
        const bool canStopClick = (isRunning || isPaused || state == WorkoutSnapshot::State::Finished);

        setTransportButton(m_playBtn, QStringLiteral(":/icons/button_play.png"), canPlayClick,
                           isRunning ? QColor("#69ff94") : (canPlayClick ? QColor("#ffffff") : QColor("#5a5a5a")),
                           isRunning ? QColor(105, 255, 148, 235) : QColor());
        setTransportButton(m_pauseBtn, QStringLiteral(":/icons/button_pause.png"), canPauseClick,
                           isPaused ? QColor("#f5c451") : (canPauseClick ? QColor("#ffffff") : QColor("#5a5a5a")),
                           isPaused ? QColor(245, 196, 81, 235) : QColor());
        setTransportButton(m_stopBtn, QStringLiteral(":/icons/button_stop.png"), canStopClick,
                           canStopClick ? QColor("#ffffff") : QColor("#5a5a5a"),
                           QColor());
    }

    static void setTransportButton(QPushButton *btn, const QString &iconPath, bool clickable,
                                   const QColor &tint, const QColor &stateGlowColor)
    {
        if (!btn) return;
        const int sz = btn->iconSize().width();
        btn->setEnabled(clickable || stateGlowColor.isValid());
        btn->setProperty("clickSoundEnabled", clickable);
        btn->setCursor(clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(sz, sz), tint)));
        if (auto *ctrl = static_cast<ButtonGlowController *>(
                btn->findChild<QObject *>(QStringLiteral("buttonGlowController"), Qt::FindDirectChildrenOnly))) {
            ctrl->setHoverGlowEnabled(clickable);
            if (stateGlowColor.isValid()) {
                ctrl->setStateGlow(stateGlowColor, 28);
            } else {
                ctrl->clearStateGlow();
            }
        }
    }

    void setHeartBeatVisual(bool beat)
    {
        if (!m_hrIcon) return;
        if (m_currentHrBpm <= 0) {
            m_hrIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(m_hrIconSize, m_hrIconSize), QColor("#5a5a5a")));
            m_hrIcon->setGraphicsEffect(nullptr);
            return;
        }
        if (beat) {
            m_hrIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(m_hrIconSize, m_hrIconSize), m_activeHrColor));
            auto *glow = qobject_cast<QGraphicsDropShadowEffect *>(m_hrIcon->graphicsEffect());
            if (!glow) {
                glow = new QGraphicsDropShadowEffect(m_hrIcon);
                glow->setOffset(0, 0);
                m_hrIcon->setGraphicsEffect(glow);
            }
            glow->setBlurRadius(22);
            QColor gc = m_activeHrColor;
            gc.setAlpha(235);
            glow->setColor(gc);
        } else {
            m_hrIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(m_hrIconSize, m_hrIconSize), m_activeHrColor.darker(165)));
            m_hrIcon->setGraphicsEffect(nullptr);
        }
    }

    Workout m_workout;
    GpxRoute m_route;
    bool m_routeMode = false;
    double m_routeProgressMeters = 0.0;
    int m_routeVisibleSegmentStart = 0;
    WorkoutPowerMetrics m_planMetrics;
    int m_ftp = 200;
    int m_maxHr = 180;
    double m_riderWeightKg = 82.0;
    int m_segFontPx = 22;
    int m_segHeight = 44;
    int m_hrIconSize = 30;
    int m_lastHighlightedIndex = -2;

    bool m_recordingActive = false;
    bool m_recordingSaved = false;
    qint64 m_startedAtSec = 0;
    QList<double> m_rrHistory;
    double m_hrvSum = 0.0;
    double m_maxHrv = 0.0;
    int m_hrvCount = 0;
    int m_lastRecordedElapsedSec = -1;
    QList<ActivitySample> m_samples;
    QHash<int, LapAccum> m_lapAccums;
    double m_powerSum = 0.0, m_maxPower = 0.0; int m_powerCount = 0;
    qint64 m_hrSum = 0; int m_maxHrRecorded = 0; int m_hrCount = 0;
    qint64 m_cadenceSum = 0; int m_maxCadence = 0; int m_cadenceCount = 0;
    double m_speedSum = 0.0, m_maxSpeed = 0.0; int m_speedCount = 0;
    double m_distanceMeters = 0.0;
    double m_totalWorkKj = 0.0;

    std::function<void()> m_onPlay;
    std::function<void()> m_onPause;
    std::function<void()> m_onBack;
    std::function<void(int)> m_onCountdown;
    std::function<bool()> m_voiceBusy;
    SubtitleLabel *m_subtitle = nullptr;
    int m_countdownGeneration = 0;
    QWidget *m_hudContent = nullptr;
    CountdownOverlay *m_countdownOverlay = nullptr;
    ConfirmOverlay *m_exitOverlay = nullptr;
    QTimer *m_countdownTimer = nullptr;
    QTimer *m_finishOverlayTimer = nullptr;
    int m_finishGeneration = 0;
    int m_countdownValue = 3;
    bool m_countdownActive = false;
    bool m_hasStartedOnce = false;
    bool m_pausedByExitPrompt = false;
    std::function<void()> m_onFinishShown;
    std::function<void(int)> m_onBiasDelta;
    std::function<void()> m_onBiasReset;
    std::function<void()> m_onToggleErg;
    std::function<void(int)> m_onResistanceDelta;
    std::function<void()> m_onSkipInterval;
    WorkoutSnapshot::State m_currentState = WorkoutSnapshot::State::Idle;

    QLabel *m_workoutTitle = nullptr;
    QLabel *m_clockLabel = nullptr;
    QLabel *m_speedVal = nullptr;
    QLabel *m_speedAvg = nullptr;
    QLabel *m_speedMax = nullptr;
    QLabel *m_cadenceVal = nullptr;
    QLabel *m_cadenceAvg = nullptr;
    QLabel *m_cadenceMax = nullptr;
    QLabel *m_powerVal = nullptr;
    QLabel *m_powerAvg = nullptr;
    QLabel *m_powerMax = nullptr;
    QLabel *m_powerTitleLabel = nullptr;
    QLabel *m_hrIcon = nullptr;
    QLabel *m_hrVal = nullptr;
    QLabel *m_hrAvg = nullptr;
    QLabel *m_hrMax = nullptr;
    QWidget *m_hrvCard = nullptr;
    QLabel *m_hrvIcon = nullptr;
    QLabel *m_hrvVal = nullptr;
    QLabel *m_hrvAvg = nullptr;
    QLabel *m_hrvMax = nullptr;
    QLabel *m_energyVal = nullptr;
    QLabel *m_distVal = nullptr;
    QLabel *m_segmentsTitle = nullptr;
    QLabel *m_stepCounterLabel = nullptr;
    QScrollArea *m_segmentsScroll = nullptr;
    RouteProfileWidget *m_routeProfile = nullptr;
    Terrain3D::Terrain3DViewWidget *m_terrainView = nullptr;
    QWidget *m_routeVisualizationHost = nullptr;
    QHBoxLayout *m_routeVisualizationLayout = nullptr;
    QVBoxLayout *m_rightLayout = nullptr;
    bool m_hasTerrainScene = false;
    QList<QFrame *> m_routeSegmentFrames;
    QList<QLabel *> m_routeSegmentLabels;
    QList<QColor> m_routeSegmentColors;
    QWidget *m_segmentsHost = nullptr;
    QVBoxLayout *m_segmentsLayout = nullptr;
    QList<SegmentWidgets> m_segments;
    QLabel *m_expectedIntensityLabel = nullptr;
    QLabel *m_intervalAvgLabel = nullptr;
    QLabel *m_expectedSubLabel = nullptr;
    QLabel *m_intervalLeftLabel = nullptr;
    QLabel *m_textEventBanner = nullptr;
    IntervalCountdownBar *m_intervalBar = nullptr;
    ActivityChartWidget *m_chart = nullptr;
    QPushButton *m_biasDownBtn = nullptr;
    QPushButton *m_biasValueBtn = nullptr;
    QPushButton *m_biasUpBtn = nullptr;
    QPushButton *m_ergToggleBtn = nullptr;
    QPushButton *m_resDownBtn = nullptr;
    QPushButton *m_resUpBtn = nullptr;
    QPushButton *m_skipIntervalBtn = nullptr;
    QPushButton *m_playBtn = nullptr;
    QPushButton *m_pauseBtn = nullptr;
    QPushButton *m_stopBtn = nullptr;
    QLabel *m_postRideStatusLabel = nullptr;
    QTimer *m_intervalBlinkTimer = nullptr;
    int m_intervalCountdownFontPx = 40;
    bool m_intervalBlinkOn = false;
    bool m_audioCoachEnabled = true;
    qint64 m_coachDeviationSinceMs = 0;
    qint64 m_lastCoachSoundMs = 0;
    int m_currentHrBpm = 0;
    QList<QPair<qint64, int>> m_hrSamples;
    QColor m_activeHrColor = QColor("#ff647c");
    QTimer *m_hrBeatTimer = nullptr;
    QTimer *m_hrPulseOffTimer = nullptr;
};

class GlobalClickSoundFilter final : public QObject {
public:
    explicit GlobalClickSoundFilter(QList<QTableWidget *> tables, QObject *parent = nullptr)
        : QObject(parent)
    {
        for (QTableWidget *t : tables) {
            if (t) m_tables.append(t);
        }
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            auto *button = qobject_cast<QAbstractButton *>(watched);
            if (button && button == QApplication::focusWidget() && button->isVisible() &&
                button->isEnabled() && button->property("clickSoundEnabled") != QVariant(false) &&
                !key->isAutoRepeat() &&
                (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
                 key->key() == Qt::Key_Select || key->key() == Qt::Key_Space)) {
                playEmbeddedSoundAsync(QStringLiteral(":/sounds/click.wav"));
            }
        }
        if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                if (auto *widget = qobject_cast<QWidget *>(watched); widget && widget->isVisible()) {
                    if (auto *btn = qobject_cast<QAbstractButton *>(widget)) {
                        if (btn->isEnabled() && btn->property("clickSoundEnabled") != QVariant(false)) {
                            playEmbeddedSoundAsync(QStringLiteral(":/sounds/click.wav"));
                        }
                    } else if (widget->property("clickSoundOnPress").toBool()) {
                        playEmbeddedSoundAsync(QStringLiteral(":/sounds/click.wav"));
                    } else {
                        for (const auto &table : m_tables) {
                            if (table && widget == table->viewport() &&
                                table->rowAt(me->position().toPoint().y()) >= 0) {
                                playEmbeddedSoundAsync(QStringLiteral(":/sounds/click.wav"));
                                break;
                            }
                        }
                    }
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QList<QPointer<QTableWidget>> m_tables;
};

static void configureLibraryTable(QTableWidget *table, int rowFontPx, int rowHeight)
{
    table->setFrameShape(QFrame::NoFrame);
    table->horizontalHeader()->hide();
    table->verticalHeader()->hide();
    table->setAlternatingRowColors(false);
    table->setShowGrid(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setFocusPolicy(Qt::StrongFocus);
    table->setProperty("tvSuppressFocusStyle", true);
    table->setTabKeyNavigation(false);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->setCursor(Qt::PointingHandCursor);
    table->viewport()->setAutoFillBackground(false);
    table->viewport()->setAttribute(Qt::WA_TranslucentBackground);
    table->viewport()->setMouseTracking(true);
    table->viewport()->setAttribute(Qt::WA_Hover, true);
    table->setStyleSheet(
        "QTableWidget{background:transparent;border:0;outline:0;gridline-color:transparent;}"
        "QTableWidget::item{background:transparent;border:0;margin:0;padding:0;}"
        "QTableWidget::item:selected{background:rgba(101,216,255,42);color:#ffffff;}"
        "QTableWidget > QWidget{background:transparent;border:0;}"
        "QScrollBar:vertical{width:8px;background:rgba(255,255,255,15);border-radius:4px;}"
        "QScrollBar::handle:vertical{background:rgba(255,255,255,75);border-radius:4px;min-height:28px;}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}");
    table->verticalHeader()->setDefaultSectionSize(rowHeight);

    auto *rowDelegate = new WorkoutRowDelegate(table, rowFontPx);
    table->setItemDelegate(rowDelegate);
    auto *hoverFilter = new WorkoutTableHoverFilter(table, rowDelegate);
    table->viewport()->installEventFilter(hoverFilter);
    QObject::connect(table->verticalScrollBar(), &QAbstractSlider::valueChanged, hoverFilter, [hoverFilter] {
        hoverFilter->updateFromGlobalCursor();
    });
}

static bool exportActivityToFitFile(QWidget *parent, const RecordedActivity &activity, QString *savedFileName = nullptr)
{
    QString safeName = activity.workoutName;
    for (QChar &ch : safeName) {
        if (!ch.isLetterOrNumber() && ch != QLatin1Char('-') && ch != QLatin1Char('_')) ch = QLatin1Char('_');
    }
    const qint64 stampSec = activity.startedAtSec > 0 ? activity.startedAtSec : activity.endedAtSec;
    const QString defaultFile = QString("%1_%2.fit")
        .arg(QDateTime::fromSecsSinceEpoch(stampSec).toString(QStringLiteral("yyyyMMdd_HHmmss")),
             safeName.isEmpty() ? QStringLiteral("activity") : safeName);
    const QString savePath = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Download FIT activity file"),
        defaultFile,
        QStringLiteral("FIT activity (*.fit)"));
    if (savePath.isEmpty()) return false;
    QString writeErr;
    if (!FitExporter::writeFile(activity, savePath, &writeErr)) {
        showAppError(parent, QStringLiteral("FIT export failed"), writeErr);
        return false;
    }
    if (savedFileName) {
        *savedFileName = QFileInfo(savePath).fileName();
    }
    return true;
}

MainWindow::MainWindow(QWidget *parent)
    : MainWindow(nullptr, parent)
{}

MainWindow::MainWindow(QSplashScreen *startupSplash, QWidget *parent)
    : QMainWindow(parent), m_speech(this),
      m_voiceCoach([this] { return m_speech.isReady(); },
                   [this](const QString &text) {
                       const bool spoken = m_speech.speak(text);
                       if (spoken && m_activityPage && !m_voiceCoach.speakingCountdown())
                           m_activityPage->showSubtitle(text);
                       return spoken;
                   },
                   [this] { m_speech.stop(); }),
      m_garminSync(m_repository, this), m_stravaSync(m_repository, this),
      m_intervalsSync(m_repository, this)
{
    m_voiceClock.start();
    reloadVoicePhrases(QStringLiteral("en"));
    connect(&m_speech, &SpeechService::changed, this, [this] {
        if (!m_speech.isUsable())
            return;
        const QString savedVoice = m_repository.settingValue(QStringLiteral("speech/voice"));
        if (!savedVoice.isEmpty()) {
            const QString savedLocale = QJsonDocument::fromJson(savedVoice.toUtf8())
                .object().value(QStringLiteral("locale")).toString();
            if (!savedLocale.isEmpty() &&
                QLocale(savedLocale).language() != QLocale(m_speech.activeLocale()).language()) {
                QString error;
                if (m_repository.setSettingValue(QStringLiteral("speech/voice"), QString(), &error)) {
                    m_speech.setPreferences(m_repository.settingValue(QStringLiteral("speech/locale")), QString());
                    return;
                }
                qWarning() << "[TTS] Could not reset voice preference after system language change:" << error;
            }
        }
        reloadVoicePhrases(m_speech.activeLocale());
    });
    auto *voiceTimer = new QTimer(this);
    voiceTimer->setInterval(100);
    connect(voiceTimer, &QTimer::timeout, this, [this] { m_voiceCoach.poll(m_voiceClock.elapsed()); });
    voiceTimer->start();
    // One-time migration from the previous QSettings location to the
    // application SQLite settings table.
    if (m_repository.settingValue(QStringLiteral("workout/audio_coaching")).isEmpty()) {
        const QString legacyValue = QSettings().value(QStringLiteral("workout/audioCoaching"), true).toBool()
            ? QStringLiteral("1") : QStringLiteral("0");
        QString migrationError;
        if (!m_repository.setSettingValue(QStringLiteral("workout/audio_coaching"), legacyValue, &migrationError))
            qWarning() << "[DB] Could not migrate audio coach preference:" << migrationError;
    }
    m_audioCoachEnabled = m_repository.settingValue(QStringLiteral("workout/audio_coaching"), QStringLiteral("1")) == QStringLiteral("1");
    m_voiceCoachEnabled = m_repository.settingValue(QStringLiteral("speech/enabled"), QStringLiteral("0")) == QStringLiteral("1");
    m_speech.setPreferences(m_repository.settingValue(QStringLiteral("speech/locale")),
                            m_repository.settingValue(QStringLiteral("speech/voice")));
    if (m_audioCoachEnabled && m_voiceCoachEnabled) m_speech.start();
    AmbientDialog::setGlobalMorphSettings(loadMorphingSettings());
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive) {
            m_voiceCoach.cancel();
        }
    });
    if (startupSplash) {
        startupSplash->showMessage(QStringLiteral("✓  Activity database opened and integrity checked\n◌  Building application interface …"), Qt::AlignHCenter | Qt::AlignBottom, QColor("#dce5f2"));
        qApp->processEvents(QEventLoop::AllEvents, 25);
    }
    loadEmbeddedAudio(QStringLiteral(":/sounds/click.wav"));
    connect(&m_engine,&WorkoutEngine::updated,this,&MainWindow::updateExecution);
    connect(&m_sensors,&SensorManager::telemetryChanged,&m_engine,&WorkoutEngine::setTelemetry);
    connect(&m_sensors,&SensorManager::telemetryChanged,&m_routeRideEngine,&RouteRideEngine::setTelemetry);
    connect(&m_routeRideEngine, &RouteRideEngine::updated, this, &MainWindow::updateRouteRide);
    connect(&m_routeRideEngine, &RouteRideEngine::finished, this, [this] {
        if (!m_routeRideActive) return;
        qInfo() << "[ROUTE] Route ride completed" << m_activeRoute.name;
        m_sensors.setTrainerTargetPower(-1);
        finishCurrentActivity(false);
    });
    connect(&m_sensors,&SensorManager::rrIntervalsReceived,&m_engine,&WorkoutEngine::addRrIntervals);
    connect(&m_sensors,&SensorManager::telemetryChanged,this,&MainWindow::updateSensorReadouts);
    connect(&m_sensors,&SensorManager::sensorStateChanged,this,[this]{updateSensorReadouts(m_engine.snapshot().telemetry);});
    connect(&m_sensors,&SensorManager::devicesChanged,this,[this](const QStringList &devices){m_sensorDevices->clear();m_sensorDevices->addItems(devices);});
    connect(&m_sensors,&SensorManager::statusChanged,this,[this](const QString &status){m_sensorStatus->setText(status);});
    connect(&m_sensors, &SensorManager::antPlusDevicesChanged, this, [this](const QStringList &devices) {
        const int selected = m_antPlusDevices->currentIndex();
        m_antPlusDevices->clear();
        m_antPlusDevices->addItems(devices);
        if (selected >= 0 && selected < devices.size()) m_antPlusDevices->setCurrentIndex(selected);
    });
    connect(&m_engine,&WorkoutEngine::finished,this,[this]{
        finishCurrentActivity(false);
    });
    auto handleSyncUiRefresh = [this] {
        updateIntegrationsButtonTooltip();
        refreshActivities();
    };
    connect(&m_garminSync, &GarminSyncService::authStateChanged, this, handleSyncUiRefresh);
    connect(&m_stravaSync, &StravaSyncService::authStateChanged, this, handleSyncUiRefresh);
    connect(&m_intervalsSync, &IntervalsIcuSyncService::authStateChanged, this, handleSyncUiRefresh);
    connect(&m_garminSync, &GarminSyncService::activityUploadChanged, this, [this](qint64) {
        refreshActivities();
    });
    connect(&m_stravaSync, &StravaSyncService::activityUploadChanged, this, [this](qint64) {
        refreshActivities();
    });
    connect(&m_intervalsSync, &IntervalsIcuSyncService::activityUploadChanged, this, [this](qint64) {
        refreshActivities();
    });
    auto handlePostRideUploadResult = [this](const QString &providerName, bool success, const QString &message) {
        if (m_activityPage && m_pages && m_pages->currentWidget() == m_activityPage) {
            m_activityPage->setPostRideStatus(
                success
                    ? QStringLiteral("Saved locally & uploaded to %1").arg(providerName)
                    : QStringLiteral("Saved locally · %1 upload failed (retry from Activities): %2").arg(providerName, message),
                success ? QColor("#69ff94") : QColor("#ff647c"));
        }
    };
    connect(&m_garminSync, &GarminSyncService::uploadCompleted, this,
            [handlePostRideUploadResult](qint64, bool success, const QString &message) {
        handlePostRideUploadResult(QStringLiteral("Garmin Connect"), success, message);
    });
    connect(&m_stravaSync, &StravaSyncService::uploadCompleted, this,
            [handlePostRideUploadResult](qint64, bool success, const QString &message) {
        handlePostRideUploadResult(QStringLiteral("Strava"), success, message);
    });
    connect(&m_intervalsSync, &IntervalsIcuSyncService::uploadCompleted, this,
            [handlePostRideUploadResult](qint64, bool success, const QString &message) {
        handlePostRideUploadResult(QStringLiteral("Intervals.icu"), success, message);
    });
    buildUi();
    m_terrainPreparation = new Terrain3D::TerrainPreparationService(
        &m_routeRepository, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), this);
    const auto scheduleRouteRefresh = [this] {
        if (m_routeRefreshPending) return;
        m_routeRefreshPending = true;
        QTimer::singleShot(0, this, [this] {
            m_routeRefreshPending = false;
            refreshRoutes();
        });
    };
    connect(m_terrainPreparation, &Terrain3D::TerrainPreparationService::routeStatusChanged,
            this, [scheduleRouteRefresh](qint64, int, int, const QString &, const QString &) {
        scheduleRouteRefresh();
    });
    connect(m_terrainPreparation, &Terrain3D::TerrainPreparationService::routeReady,
            this, [scheduleRouteRefresh](qint64) { scheduleRouteRefresh(); });
    connect(m_terrainPreparation, &Terrain3D::TerrainPreparationService::routeFailed,
            this, [scheduleRouteRefresh](qint64, const QString &) { scheduleRouteRefresh(); });
    QString terrainInitError;
    if (!m_terrainPreparation->initialize(&terrainInitError))
        qWarning() << "[TERRAIN] Preparation service unavailable:" << terrainInitError;
    refreshRoutes();
    installTvNavigation(this);
    m_debugConsole = new DebugConsole(this);
    m_debugConsole->setHistory(m_repository.consoleHistory());
    m_debugConsole->setHistoryWriter([this](const QString &command) {
        QString err;
        if (!m_repository.appendConsoleHistory(command, 200, &err) && !err.isEmpty())
            qWarning() << "[CONSOLE] Failed to persist command history:" << err;
    });
    m_debugConsole->setCommandHandler([this](const QString &command) { handleDebugCommand(command); });
    installDebugConsoleToggle(m_debugConsole, this);
    if (startupSplash) {
        startupSplash->showMessage(QStringLiteral("✓  Activity database opened and integrity checked\n✓  Application interface prepared\n◌  Checking recorded activities…"), Qt::AlignHCenter | Qt::AlignBottom, QColor("#dce5f2"));
        qApp->processEvents(QEventLoop::AllEvents, 25);
    }
    updateIntegrationsButtonTooltip();
    qApp->installEventFilter(new GlobalClickSoundFilter({m_workoutTable, m_activityTable, m_routeTable}, this));
    refreshWorkouts();
    if (startupSplash) {
        startupSplash->showMessage(QStringLiteral("✓  Activity database opened and integrity checked\n✓  Application interface prepared\n✓  Workout library loaded\n◌  Validating and caching activity summaries…"), Qt::AlignHCenter | Qt::AlignBottom, QColor("#dce5f2"));
        qApp->processEvents(QEventLoop::AllEvents, 25);
    }
    refreshActivities();
    refreshRoutes();
    recoverInterruptedRide();
    updateSensorReadouts(m_engine.snapshot().telemetry);
    playEmbeddedSoundAsync(QStringLiteral(":/sounds/start.wav"));
    QTimer::singleShot(350, this, [this] { m_sensors.startBackgroundAutoConnect(); });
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
            font-family: "Inter", "Segoe UI", sans-serif;
            font-size:11.7pt;
        }
        QFrame#surfaceCard, QFrame#metricCard {
            background: #191e26;
            border: 1px solid #2b3340;
            border-radius: 16px;
        }
        QLabel { color: #e6eaf0; }
        QLabel#mutedLabel { color: #9aa6b5; }
        QLabel#eyebrow { color: #a6b1c0; font-size:8.1pt; font-weight: 700; }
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
        QTableWidget::item { padding: 10px 12px; border: 0; }
        QHeaderView::section {
            background: #202733; color: #aeb9c8; border: 0;
            border-bottom: 1px solid #303a49; padding: 12px;
            font-size:8.1pt; font-weight: 700;
        }
        QStatusBar { background: #151a21; color: #9aa6b5; border-top: 1px solid #2b3340; }
        QToolTip { background: #18202c; color: #f4f7fb; border: 1px solid #65d8ff; }
    )");;

    const int activeScreenH = qMax(480, screen() ? screen()->geometry().height() : (QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->geometry().height() : 1080));
    QApplication::setEffectEnabled(Qt::UI_AnimateTooltip, false);
    const int tipFontPx = qMax(15, qRound(activeScreenH * 0.017));
    QFont tipFont(QStringLiteral("Inter"));
    tipFont.setPixelSize(tipFontPx);
    tipFont.setWeight(QFont::DemiBold);
    QToolTip::setFont(tipFont);
    qApp->setStyleSheet(qApp->styleSheet() + QStringLiteral(
        "\nQToolTip{background:#18202c;color:#f4f7fb;border:1px solid #65d8ff;"
        "border-radius:8px;padding:8px 12px;font-size:%1px;font-weight:600;}").arg(tipFontPx));

    m_pages = new QStackedWidget(this);
    // Home and both libraries share Device setup's ambient surface and overlay.
    auto *library = new OverlayHostAmbientPage(nullptr, nullptr, m_pages);
    library->setStyleSheet(QStringLiteral("QWidget { background: transparent; }"));

    m_libraryContent = new QWidget(library);
    m_libraryContent->setAttribute(Qt::WA_TranslucentBackground);
    m_libraryContent->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *layout = new QVBoxLayout(m_libraryContent);
    const int defaultMarginX = qMax(18, qRound(42 * 0.70));
    layout->setContentsMargins(defaultMarginX, 24, defaultMarginX, 24);
    layout->setSpacing(18);

    const int mainButtonIconSize = fullscreenActionIconSize(activeScreenH);
    const int brandLogoSize = qMax(38, qRound(activeScreenH * 0.052));
    const int brandTitlePx = qMax(24, qRound(activeScreenH * 0.036));
    const int statusIconSize = qMax(26, qRound(activeScreenH * 0.042));
    const int statusFontPx = qMax(18, qRound(activeScreenH * 0.030));
    const int rowFontPx = qMax(20, qRound(activeScreenH * 0.030));
    const int rowBtnIconSize = qMax(30, qRound(activeScreenH * 0.044));
    const int rowHeight = qMax(rowBtnIconSize + 26, qRound(rowFontPx * 2.25));

    m_libraryConfirmOverlay = new ConfirmOverlay(mainButtonIconSize, activeScreenH, library);
    library->setLayers(m_libraryContent, m_libraryConfirmOverlay);

    // Top navigation: brand + live connected device status strip on the left,
    // user profile, device setup, application setup, and quit buttons on the right.
    auto *header = new QHBoxLayout();
    header->setSpacing(16);
    auto *logoLabel = new QLabel(m_libraryContent);
    logoLabel->setFixedSize(brandLogoSize, brandLogoSize);
    const auto logo = kinetiqoLogo(brandLogoSize);
    if (!logo.isNull()) logoLabel->setPixmap(logo);
    header->addWidget(logoLabel, 0, Qt::AlignVCenter);

    auto *brandTitle = new QLabel("Kinetiqo Trainer", m_libraryContent);
    brandTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;").arg(brandTitlePx));
    header->addWidget(brandTitle, 0, Qt::AlignVCenter);

    header->addSpacing(qMax(12, qRound(activeScreenH * 0.018)));
    m_deviceStatusStrip = new DeviceStatusStrip(statusIconSize, statusFontPx, m_libraryContent);
    header->addWidget(m_deviceStatusStrip, 0, Qt::AlignVCenter);
    header->addStretch(1);

    auto requestQuitConfirm = [this] {
        showLibraryConfirmOverlay(QStringLiteral("Are you sure to exit the application?"), [this] {
            close();
            qApp->quit();
        });
    };

    // Library selection lives on Home; retain the shared application actions.
    auto *userBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_user.png"), mainButtonIconSize, QStringLiteral("User profile"), m_libraryContent);
    m_integrationsBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_integration.png"), mainButtonIconSize, QStringLiteral("Integrations"), m_libraryContent);
    auto *deviceSetupBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_device_setup.png"), mainButtonIconSize, QStringLiteral("Device setup"), m_libraryContent);
    auto *appearanceBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_appearance.png"), mainButtonIconSize, QStringLiteral("Appearance"), m_libraryContent);
    auto *setupBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_settings.png"), mainButtonIconSize, QStringLiteral("Setup"), m_libraryContent);
    auto *quitBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_quit.png"), mainButtonIconSize, QStringLiteral("Quit Kinetiqo Trainer"), m_libraryContent);
    m_quitBtn = quitBtn;
    m_libraryBackBtn = makeFullscreenIconButton(QStringLiteral(":/icons/left-arrow.png"), mainButtonIconSize, QStringLiteral("Back to Home"), m_libraryContent);
    connect(m_libraryBackBtn, &QPushButton::clicked, this, [this] { setLibrarySection(-1); });
    connect(userBtn, &QPushButton::clicked, this, [this] { openProfile(); });
    connect(m_integrationsBtn, &QPushButton::clicked, this, [this] { openIntegrations(); });
    connect(deviceSetupBtn, &QPushButton::clicked, this, [this] { openDeviceSetup(); });
    connect(appearanceBtn, &QPushButton::clicked, this, [this] { openAppearance(); });
    connect(setupBtn, &QPushButton::clicked, this, [this] { openSetup(); });
    connect(quitBtn, &QPushButton::clicked, this, requestQuitConfirm);
    header->addWidget(userBtn);
    header->addWidget(m_integrationsBtn);
    header->addWidget(deviceSetupBtn);
    header->addWidget(appearanceBtn);
    header->addWidget(setupBtn);
    header->addWidget(quitBtn);
    header->addWidget(m_libraryBackBtn);
    layout->addLayout(header);

    // Escape and the Android TV Back key share the main-library back behavior.
    auto handleLibraryBack = [this, requestQuitConfirm] {
        if (m_pages->currentIndex() != 0) return;
        if (m_libraryConfirmOverlay && m_libraryConfirmOverlay->isVisible()) {
            dismissLibraryConfirmOverlay();
            return;
        }
        if (m_librarySection >= 0) {
            setLibrarySection(-1);
        } else {
            requestQuitConfirm();
        }
    };
    auto *libraryEscShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), library, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    auto *libraryBackShortcut = new QShortcut(QKeySequence(Qt::Key_Back), library, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(libraryEscShortcut, &QShortcut::activated, this, handleLibraryBack);
    connect(libraryBackShortcut, &QShortcut::activated, this, handleLibraryBack);

    // Hidden compatibility models are retained for SensorManager's existing discovery signals.
    m_sensorStatus = new QLabel(m_sensors.statusText(), m_libraryContent);
    m_sensorDevices = new QComboBox(m_libraryContent);
    m_antPlusDevices = new QComboBox(m_libraryContent);
    m_sensorStatus->hide();
    m_sensorDevices->hide();
    m_antPlusDevices->hide();

    m_workoutTable = new QTableWidget(0, 7, m_libraryContent);
    configureLibraryTable(m_workoutTable, rowFontPx, rowHeight);

    QFont rowMeasureFont = m_workoutTable->font();
    rowMeasureFont.setPixelSize(rowFontPx);
    rowMeasureFont.setWeight(QFont::DemiBold);
    const QFontMetrics rowFm(rowMeasureFont);
    const int durationColW = rowFm.horizontalAdvance(QStringLiteral("000:00")) + 48;
    const int metaColW = qMax(
        rowFm.horizontalAdvance(QStringLiteral("999 intervals")),
        rowFm.horizontalAdvance(QStringLiteral("0000-00-00 00:00"))) + 48;

    m_workoutTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_workoutTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    for (int col = 2; col < 7; ++col)
        m_workoutTable->horizontalHeader()->setSectionResizeMode(col, QHeaderView::Fixed);
    m_workoutTable->setColumnWidth(0, rowBtnIconSize + 24);
    m_workoutTable->setColumnWidth(2, durationColW);
    m_workoutTable->setColumnWidth(3, metaColW);
    for (int col = 4; col < 7; ++col)
        m_workoutTable->setColumnWidth(col, rowBtnIconSize + (col == 6 ? 32 : 24));

    connect(m_workoutTable, &QTableWidget::cellClicked, this, [this](int row, int col) {
        if (col == 0 || col >= 4) return;
        if (auto *item = m_workoutTable->item(row, 1))
            openWorkoutDetail(item->data(Qt::UserRole).toLongLong());
    });
    auto *returnShortcut = new QShortcut(QKeySequence(Qt::Key_Return), m_workoutTable, nullptr, nullptr, Qt::WidgetShortcut);
    connect(returnShortcut, &QShortcut::activated, this, &MainWindow::openSelectedWorkout);
    auto *enterShortcut = new QShortcut(QKeySequence(Qt::Key_Enter), m_workoutTable, nullptr, nullptr, Qt::WidgetShortcut);
    auto *selectShortcut = new QShortcut(QKeySequence(Qt::Key_Select), m_workoutTable, nullptr, nullptr, Qt::WidgetShortcut);
    connect(enterShortcut, &QShortcut::activated, this, &MainWindow::openSelectedWorkout);
    connect(selectShortcut, &QShortcut::activated, this, &MainWindow::openSelectedWorkout);

    m_activityTable = new QTableWidget(0, 9, m_libraryContent);
    configureLibraryTable(m_activityTable, rowFontPx, rowHeight);
    m_activityTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_activityTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    for (int col = 2; col < 9; ++col)
        m_activityTable->horizontalHeader()->setSectionResizeMode(col, QHeaderView::Fixed);
    m_activityTable->setColumnWidth(0, rowBtnIconSize + 24);
    m_activityTable->setColumnWidth(2, durationColW);
    m_activityTable->setColumnWidth(3, metaColW);
    for (int col = 4; col < 9; ++col)
        m_activityTable->setColumnWidth(col, rowBtnIconSize + (col == 8 ? 32 : 24));

    connect(m_activityTable, &QTableWidget::cellClicked, this, [this](int row, int col) {
        if (col == 0 || col >= 4) return;
        if (auto *item = m_activityTable->item(row, 1))
            openActivityResult(item->data(Qt::UserRole).toLongLong());
    });
    m_routeTable = new QTableWidget(0, 9, m_libraryContent);
    configureLibraryTable(m_routeTable, rowFontPx, rowHeight);
    m_routeTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_routeTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    for (int col = 2; col < 9; ++col)
        m_routeTable->horizontalHeader()->setSectionResizeMode(col, QHeaderView::Fixed);
    m_routeTable->setColumnWidth(0, rowBtnIconSize + 24);
    // Compact metadata columns leave useful space for the actual route name.
    m_routeTable->setWordWrap(true);
    m_routeTable->setTextElideMode(Qt::ElideNone);
    m_routeTable->setColumnWidth(2, qMax(92, rowFm.horizontalAdvance(QStringLiteral("999.9 km")) + 20));
    m_routeTable->setColumnWidth(3, qMax(108, rowFm.horizontalAdvance(QStringLiteral("9999 m ascent")) + 20));
    m_routeTable->setColumnWidth(4, qMax(82, rowFm.horizontalAdvance(QStringLiteral("99 climbs")) + 20));
    m_routeTable->setColumnWidth(5, qMax(100, rowFm.horizontalAdvance(QStringLiteral("9999–9999 m")) + 20));
    m_routeTable->setColumnWidth(6, qMax(260, rowFm.horizontalAdvance(QStringLiteral("Preparing terrain 100%")) + 118));
    for (int col = 7; col < 9; ++col)
        m_routeTable->setColumnWidth(col, rowBtnIconSize + 24);
    connect(m_routeTable, &QTableWidget::cellClicked, this, [this](int row, int col) {
        if (col == 0 || col >= 6) return;
        if (auto *item = m_routeTable->item(row, 1))
            openRoutePreview(item->data(Qt::UserRole).toLongLong());
    });
    auto *routeReturnShortcut = new QShortcut(QKeySequence(Qt::Key_Return), m_routeTable, nullptr, nullptr, Qt::WidgetShortcut);
    auto *routeEnterShortcut = new QShortcut(QKeySequence(Qt::Key_Enter), m_routeTable, nullptr, nullptr, Qt::WidgetShortcut);
    auto *routeSelectShortcut = new QShortcut(QKeySequence(Qt::Key_Select), m_routeTable, nullptr, nullptr, Qt::WidgetShortcut);
    auto openSelectedRoute = [this] {
        if (!m_routeTable || m_routeTable->currentRow() < 0) return;
        if (auto *item = m_routeTable->item(m_routeTable->currentRow(), 1))
            openRoutePreview(item->data(Qt::UserRole).toLongLong());
    };
    connect(routeReturnShortcut, &QShortcut::activated, this, openSelectedRoute);
    connect(routeEnterShortcut, &QShortcut::activated, this, openSelectedRoute);
    connect(routeSelectShortcut, &QShortcut::activated, this, openSelectedRoute);

    auto *actReturnShortcut = new QShortcut(QKeySequence(Qt::Key_Return), m_activityTable, nullptr, nullptr, Qt::WidgetShortcut);
    connect(actReturnShortcut, &QShortcut::activated, this, &MainWindow::openSelectedActivity);
    auto *actEnterShortcut = new QShortcut(QKeySequence(Qt::Key_Enter), m_activityTable, nullptr, nullptr, Qt::WidgetShortcut);
    auto *actSelectShortcut = new QShortcut(QKeySequence(Qt::Key_Select), m_activityTable, nullptr, nullptr, Qt::WidgetShortcut);
    connect(actEnterShortcut, &QShortcut::activated, this, &MainWindow::openSelectedActivity);
    connect(actSelectShortcut, &QShortcut::activated, this, &MainWindow::openSelectedActivity);

    auto makeEmptyStateStack = [this, activeScreenH](QTableWidget *table, const QString &emptyText) {
        auto *stack = new QStackedWidget(m_libraryContent);
        stack->setAttribute(Qt::WA_TranslucentBackground);
        stack->setStyleSheet(QStringLiteral("background:transparent;"));
        auto *emptyLbl = new QLabel(emptyText, stack);
        emptyLbl->setAlignment(Qt::AlignCenter);
        emptyLbl->setWordWrap(true);
        emptyLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#9ea9ba;background:transparent;padding:0 32px;")
                                    .arg(qMax(24, qRound(activeScreenH * 0.07))));
        // Index 0 = table, index 1 = empty-state message.
        stack->addWidget(table);
        stack->addWidget(emptyLbl);
        return stack;
    };

    m_workoutsStack = makeEmptyStateStack(
        m_workoutTable,
        QStringLiteral("You have no workouts yet, click the upload icon and upload a new plan"));
    m_activitiesStack = makeEmptyStateStack(
        m_activityTable,
        QStringLiteral("No saved activities yet"));
    m_routesStack = makeEmptyStateStack(
        m_routeTable,
        QStringLiteral("No routes yet · import a GPX file to create your first route"));

    m_libraryViews = new QStackedWidget(m_libraryContent);
    m_libraryViews->setAttribute(Qt::WA_TranslucentBackground);
    m_libraryViews->setStyleSheet(QStringLiteral("background:transparent;"));
    m_libraryViews->addWidget(m_workoutsStack);
    m_libraryViews->addWidget(m_activitiesStack);
    m_libraryViews->addWidget(m_routesStack);

    auto *home = new QWidget(m_libraryViews);
    home->setObjectName(QStringLiteral("homePage"));
    auto *homeRow = new QHBoxLayout(home);
    homeRow->setContentsMargins(0, 0, 0, 0);
    homeRow->setSpacing(0);
    auto *cardsHost = new QWidget(home);
    cardsHost->setMaximumHeight(qRound(activeScreenH * 0.42));
    auto *cardsRow = new QHBoxLayout(cardsHost);
    cardsRow->setContentsMargins(0, 0, 0, 0);
    cardsRow->setSpacing(qMax(14, qRound(activeScreenH * 0.018)));
    m_workoutsCard = new HomeLibraryCard(QStringLiteral("Workouts"), QStringLiteral(":/branding/home-workouts.png"), activeScreenH, cardsHost);
    m_activitiesCard = new HomeLibraryCard(QStringLiteral("Activities"), QStringLiteral(":/branding/home-activities.png"), activeScreenH, cardsHost);
    m_routesCard = new HomeLibraryCard(QStringLiteral("Routes"), QStringLiteral(":/branding/home-routes.png"), activeScreenH, cardsHost);
    m_workoutsCard->setObjectName(QStringLiteral("homeWorkoutsCard"));
    m_activitiesCard->setObjectName(QStringLiteral("homeActivitiesCard"));
    m_routesCard->setObjectName(QStringLiteral("homeRoutesCard"));
    cardsRow->addWidget(m_workoutsCard, 1);
    cardsRow->addWidget(m_activitiesCard, 1);
    cardsRow->addWidget(m_routesCard, 1);
    homeRow->addStretch(1);
    homeRow->addWidget(cardsHost, 8);
    homeRow->addStretch(1);
    m_libraryViews->addWidget(home); // Index 3 = Home; sections 0-2 are Workouts, Activities and Routes.
    connect(m_workoutsCard, &QPushButton::clicked, this, [this] { setLibrarySection(0); });
    connect(m_activitiesCard, &QPushButton::clicked, this, [this] { setLibrarySection(1); });
    connect(m_routesCard, &QPushButton::clicked, this, [this] { setLibrarySection(2); });

    const int sectionTitlePx = qMax(24, qRound(activeScreenH * 0.05));
    m_librarySectionTitle = new QLabel(m_libraryContent);
    m_librarySectionTitle->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_librarySectionTitle->setStyleSheet(
        QString("font-size:%1px;font-weight:800;color:#9ea9ba;background:transparent;padding:0 24px;")
            .arg(sectionTitlePx));

    auto *libraryColumn = new QVBoxLayout();
    libraryColumn->setContentsMargins(0, 0, 0, 0);
    libraryColumn->setSpacing(qMax(10, qRound(activeScreenH * 0.014)));
    libraryColumn->addWidget(m_librarySectionTitle);
    libraryColumn->addWidget(m_libraryViews, 1);

    auto *tableWrapper = new QHBoxLayout();
    const int tableHorizPad = qMax(17, qRound(qMax(24, qRound(activeScreenH * 0.032)) * 0.70));
    tableWrapper->setContentsMargins(tableHorizPad,
                                     qMax(14, qRound(activeScreenH * 0.018)),
                                     tableHorizPad,
                                     qMax(14, qRound(activeScreenH * 0.018)));
    tableWrapper->addLayout(libraryColumn, 1);
    layout->addLayout(tableWrapper, 1);

    auto *footer = new QHBoxLayout();
    footer->setSpacing(18);
    footer->addStretch(1);
    auto *uploadBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_upload.png"), mainButtonIconSize, QStringLiteral("Upload a .fit or .zwo training plan"), m_libraryContent);
    m_uploadWorkoutBtn = uploadBtn;
    auto *helpBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_question.png"), mainButtonIconSize, QStringLiteral("Help & FIT training plan guide"), m_libraryContent);
    m_importRouteBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_upload.png"), mainButtonIconSize, QStringLiteral("Import a GPX route"), m_libraryContent);
    m_importRouteBtn->hide();
    connect(uploadBtn, &QPushButton::clicked, this, [this] { importWorkout(); });
    connect(m_importRouteBtn, &QPushButton::clicked, this, [this] { importGpxRoute(); });
    connect(helpBtn, &QPushButton::clicked, this, [this] { openHelp(); });
    footer->addWidget(uploadBtn);
    footer->addWidget(m_importRouteBtn);
    footer->addWidget(helpBtn);
    layout->addLayout(footer);
    // Explicit visual reading order; hidden stacked pages are skipped by Qt.
     const QList<QWidget *> tabOrder{userBtn, m_integrationsBtn, deviceSetupBtn, appearanceBtn, setupBtn, quitBtn,
                                    m_libraryBackBtn, m_workoutsCard, m_activitiesCard, m_routesCard,
                                    m_workoutTable, m_activityTable, m_routeTable, uploadBtn, m_importRouteBtn, helpBtn};
    for (qsizetype i = 1; i < tabOrder.size(); ++i)
        QWidget::setTabOrder(tabOrder.at(i - 1), tabOrder.at(i));
    setLibrarySection(-1);
    m_pages->addWidget(library);

    // Workout activity execution screen (MyWhoosh-inspired ambient HUD).
    m_activityPage = new ActivitySessionWidget(
        m_pages,
        [this] {
            const auto snapshot = m_engine.snapshot();
            if (snapshot.state == WorkoutSnapshot::State::Paused) {
                m_engine.resume();
                if (m_routeRideActive) m_routeRideEngine.resume();
            } else if (snapshot.state == WorkoutSnapshot::State::Idle) {
                m_engine.start();
                if (m_routeRideActive) m_routeRideEngine.start();
            }
        },
        [this] {
            if (m_engine.snapshot().state == WorkoutSnapshot::State::Running) {
                m_engine.pause();
                if (m_routeRideActive) m_routeRideEngine.pause();
            }
        },
        [this] {
            finishCurrentActivity(true);
        },
        [this] { openDeviceSetup(); },
        [this] {
            finishCurrentActivity(true);
        },
        m_repository.settingValue(QStringLiteral("workout/audio_coaching"), QStringLiteral("1")) == QStringLiteral("1"));
    m_activityPage->setFinishShownHandler([this] {
        const qint64 activityId = m_lastFinishedActivityId;
        m_lastFinishedActivityId = 0;
        showLibrary();
        if (activityId > 0) {
            setLibrarySection(1);
            QTimer::singleShot(0, this, [this, activityId] { openActivityResult(activityId); });
        }
    });
    m_activityPage->setCountdownHandler([this](int number) {
        if (number == 0) {
            m_voiceCoach.cancel();
        } else if (m_audioCoachEnabled && m_voiceCoachEnabled &&
                   QGuiApplication::applicationState() == Qt::ApplicationActive) {
            m_voiceCoach.countdown(number, m_voiceClock.elapsed());
        }
    });
    m_activityPage->setVoiceBusyHandler([this] {
        return m_audioCoachEnabled && m_voiceCoachEnabled && m_speech.isUsable() && m_voiceCoach.busy();
    });
    m_activityPage->setRideControlHandlers(
        [this](int delta) { m_engine.adjustIntensityBias(delta); },
        [this] { m_engine.setIntensityBiasPercent(100); },
        [this] { m_engine.setErgEnabled(!m_engine.snapshot().ergEnabled); },
        [this](int delta) { m_engine.adjustManualResistance(delta); },
        [this] { m_engine.skipCurrentInterval(); });
    connect(&m_speech, &SpeechService::wordSpoken, m_activityPage, [this](int start, int length) {
        m_activityPage->setSubtitleWord(start, length);
    });
    connect(&m_speech, &SpeechService::utteranceFinished, m_activityPage, [this] {
        m_activityPage->finishSubtitle();
    });
    m_pages->addWidget(m_activityPage);
    setCentralWidget(m_pages);
    statusBar()->hide();
}

static QColor heartRateZoneColor(int bpm)
{
    QSettings settings;
    const int maximum = qBound(100, settings.value("profile/maxHeartRate", 180).toInt(), 240);
    const QList<int> defaults{50, 60, 70, 80, 90, 100};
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

class FullscreenAmbientPage final : public AmbientDialog {
public:
    FullscreenAmbientPage(QWidget *parent,
                          const QString &headerIconPath,
                          const QString &titleText,
                          const std::function<void()> &onBack = {})
        : AmbientDialog(parent), m_metrics(computeFullscreenMetrics(parent)), m_onBack(onBack)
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

        auto *outerBox = new QVBoxLayout(this);
        outerBox->setContentsMargins(0, 0, 0, 0);
        outerBox->setSpacing(0);
        m_contentLayer = new QWidget(this);
        m_contentLayer->setFixedWidth(m_metrics.screenW);
        m_contentLayer->setAttribute(Qt::WA_TranslucentBackground);
        m_contentLayer->setStyleSheet(QStringLiteral("background:transparent;"));
        outerBox->addWidget(m_contentLayer);
        setProperty("overlayBlurTarget", QVariant::fromValue(m_contentLayer));

        auto *pbox = new QVBoxLayout(m_contentLayer);
        pbox->setContentsMargins(0, 0, 0, 0);
        pbox->setSpacing(0);

        // Top 20% safe zone: 7% header on the left, 7% back icon on the right.
        const int defaultMarginX = qMax(18, qRound(42 * 0.70));
        auto *topZone = new QWidget(m_contentLayer);
        topZone->setFixedHeight(m_metrics.topSafeHeight);
        topZone->setAttribute(Qt::WA_TranslucentBackground);
        topZone->setStyleSheet("background:transparent;");
        auto *topZoneLayout = new QVBoxLayout(topZone);
        topZoneLayout->setContentsMargins(defaultMarginX, 24, defaultMarginX, 0);
        topZoneLayout->setSpacing(0);

        auto *topBar = new QHBoxLayout();
        m_topBar = topBar;
        m_topZone = topZone;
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

        // One shared fixed-size back control for every fullscreen page.
        auto *leaveBtn = makeFullscreenIconButton(QStringLiteral(":/icons/left-arrow.png"),
                                                  m_metrics.buttonIconSize,
                                                  QStringLiteral("Back"), topZone);
        if (m_onBack) {
            QObject::connect(leaveBtn, &QPushButton::clicked, this, m_onBack);
        } else {
            QObject::connect(leaveBtn, &QPushButton::clicked, this, &QDialog::reject);
        }
        auto *escShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        connect(escShortcut, &QShortcut::activated, this, [this] {
            if (m_onBack) {
                m_onBack();
            } else {
                reject();
            }
        });
        auto *backShortcut = new QShortcut(QKeySequence(Qt::Key_Back), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        connect(backShortcut, &QShortcut::activated, this, [this] {
            if (m_onBack) {
                m_onBack();
            } else {
                reject();
            }
        });
        topBar->addWidget(leaveBtn);
        topZoneLayout->addLayout(topBar);
        topZoneLayout->addStretch(1);
        pbox->addWidget(topZone);

        // Middle 60% centered zone.
        m_middleZone = new QWidget(m_contentLayer);
        m_middleZone->setAttribute(Qt::WA_TranslucentBackground);
        m_middleZone->setStyleSheet("background:transparent;");
        m_middleLayout = new QVBoxLayout(m_middleZone);
        m_middleLayout->setContentsMargins(defaultMarginX, 0, defaultMarginX, 0);
        m_middleLayout->setSpacing(0);
        m_middleLayout->addStretch(1);
        pbox->addWidget(m_middleZone, 1);

        // Bottom 20% safe zone.
        m_bottomZone = new QWidget(m_contentLayer);
        m_bottomZone->setFixedHeight(m_metrics.bottomSafeHeight);
        m_bottomZone->setAttribute(Qt::WA_TranslucentBackground);
        m_bottomZone->setStyleSheet("background:transparent;");
        auto *bottomZoneLayout = new QVBoxLayout(m_bottomZone);
        bottomZoneLayout->setContentsMargins(defaultMarginX, 0, defaultMarginX, 24);
        bottomZoneLayout->setSpacing(0);
        bottomZoneLayout->addStretch(1);
        m_bottomBar = new QHBoxLayout();
        bottomZoneLayout->addLayout(m_bottomBar);
        pbox->addWidget(m_bottomZone);

        // Keyboard/remote navigation starts on the first content control, not
        // on the shared Back button in the header.
        setProperty("tvPage", true);
        setProperty("tvContentZone", QVariant::fromValue<QObject *>(m_middleZone));
        setProperty("tvBottomZone", QVariant::fromValue<QObject *>(m_bottomZone));
    }

    void applyCompactDetailSpacing(int horizMargin, int topBottomPad, int safeHeight)
    {
        if (m_topZone) {
            // Keep the shared page header anchored consistently. Compact detail
            // layouts may change the content margins, but never move or resize
            // the back button relative to the screen edges.
            m_topZone->setFixedHeight(safeHeight);
            if (auto *tl = qobject_cast<QVBoxLayout *>(m_topZone->layout())) {
                const int headerMarginX = qMax(18, qRound(42 * 0.70));
                tl->setContentsMargins(headerMarginX, 24, headerMarginX, 0);
            }
        }
        if (m_middleLayout) {
            m_middleLayout->setContentsMargins(horizMargin, 0, horizMargin, 0);
        }
        if (m_bottomZone) {
            // Keep bottom-right action/help icons anchored consistently with other fullscreen pages.
            m_bottomZone->setFixedHeight(safeHeight);
            if (auto *bl = qobject_cast<QVBoxLayout *>(m_bottomZone->layout())) {
                const int footerMarginX = qMax(18, qRound(42 * 0.70));
                bl->setContentsMargins(footerMarginX, 0, footerMarginX, 24);
            }
        }
        m_metrics.topSafeHeight = safeHeight;
        m_metrics.bottomSafeHeight = safeHeight;
        m_metrics.maxMiddleHeight = qMax(180, m_metrics.screenH - safeHeight * 2);
        m_metrics.contentWidth = qMax(640, m_metrics.screenW - horizMargin * 2);
    }

    const FullscreenMetrics &metrics() const { return m_metrics; }
    QWidget *topZone() const { return m_topZone; }
    QHBoxLayout *topBar() const { return m_topBar; }
    QWidget *middleZone() const { return m_middleZone; }
    QVBoxLayout *middleLayout() const { return m_middleLayout; }
    QWidget *bottomZone() const { return m_bottomZone; }
    QHBoxLayout *bottomBar() const { return m_bottomBar; }

    void reject() override
    {
        if (m_onBack) {
            m_onBack();
            return;
        }
        AmbientDialog::reject();
    }

    int execFullscreen()
    {
        QList<QPointer<AmbientDialog>> pausedDialogs;
        if (QWidget *p = parentWidget()) {
            if (auto *direct = dynamic_cast<AmbientDialog *>(p)) {
                direct->setAmbientPaused(true);
                pausedDialogs.append(direct);
            } else {
                for (auto *child : p->findChildren<QDialog *>()) {
                    if (child == this) continue;
                    if (auto *amb = dynamic_cast<AmbientDialog *>(child); amb && amb->isVisible()) {
                        amb->setAmbientPaused(true);
                        pausedDialogs.append(amb);
                    }
                }
            }
        }
        showFullScreen();
        const int result = exec();
        for (const auto &amb : pausedDialogs) {
            if (amb) amb->setAmbientPaused(false);
        }
        return result;
    }

private:
    FullscreenMetrics m_metrics;
    std::function<void()> m_onBack;
    QWidget *m_contentLayer = nullptr;
    QWidget *m_topZone = nullptr;
    QHBoxLayout *m_topBar = nullptr;
    QWidget *m_middleZone = nullptr;
    QVBoxLayout *m_middleLayout = nullptr;
    QWidget *m_bottomZone = nullptr;
    QHBoxLayout *m_bottomBar = nullptr;
};

class AppMessageOverlay final : public QDialog {
public:
    AppMessageOverlay(QWidget *parent,
                      const QString &title,
                      const QString &message,
                      bool isError,
                      bool hostVisible)
        : QDialog(parent), m_hostVisible(hostVisible)
    {
        setModal(true);
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);

        const FullscreenMetrics m = computeFullscreenMetrics(parent);
        setGeometry(m.screenGeom);

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(48, 48, 48, 48);
        root->setAlignment(Qt::AlignCenter);

        const int cardRadius = qBound(22, qRound(m.screenH * 0.032), 40);
        const int titlePx = qMax(22, qRound(m.screenH * 0.034));
        const int msgPx = qMax(20, qRound(m.screenH * 0.028));
        const int iconPx = qMax(28, qRound(m.screenH * 0.042));
        const int maxCardW = qMin(m.contentWidth, qMax(640, qRound(m.screenW * 0.62)));
        const int minCardW = qMin(maxCardW, qMax(460, qRound(m.screenW * 0.38)));

        auto *card = new QFrame(this);
        card->setObjectName(QStringLiteral("appMessageCard"));
        card->setFixedWidth(minCardW);
        Q_UNUSED(maxCardW);
        if (isError) {
            card->setStyleSheet(QString(
                "QFrame#appMessageCard{background:rgba(24,10,14,222);"
                "border:1px solid rgba(255,92,112,185);border-radius:%1px;}")
                .arg(cardRadius));
            auto *shadow = new QGraphicsDropShadowEffect(card);
            shadow->setOffset(0, 0);
            shadow->setBlurRadius(36);
            shadow->setColor(QColor(255, 79, 94, 115));
            card->setGraphicsEffect(shadow);
        } else {
            card->setStyleSheet(QString(
                "QFrame#appMessageCard{background:rgba(16,16,16,215);"
                "border:1px solid rgba(255,255,255,48);border-radius:%1px;}")
                .arg(cardRadius));
        }

        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(42, 34, 42, 34);
        cl->setSpacing(qMax(18, qRound(m.screenH * 0.024)));

        if (!title.trimmed().isEmpty()) {
            auto *headerRow = new QHBoxLayout();
            headerRow->setSpacing(14);
            headerRow->setAlignment(Qt::AlignCenter);

            if (isError) {
                auto *iconLbl = new QLabel(card);
                iconLbl->setFixedSize(iconPx, iconPx);
                iconLbl->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/cancel.png"),
                                                    QSize(iconPx, iconPx), QColor("#ff5c70")));
                iconLbl->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
                headerRow->addWidget(iconLbl);
            }

            auto *titleLbl = new QLabel(title, card);
            titleLbl->setAlignment(Qt::AlignCenter);
            titleLbl->setWordWrap(true);
            titleLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;")
                                        .arg(titlePx)
                                        .arg(isError ? QStringLiteral("#ff5c70") : QStringLiteral("#ffffff")));
            // Reserve wrapped-title height explicitly so long titles are not clipped.
            QFont titleFont = titleLbl->font();
            titleFont.setPixelSize(titlePx);
            titleFont.setWeight(QFont::ExtraBold);
            const int titleTextW = qMax(120, minCardW - 84 - (isError ? iconPx + 14 : 0));
            const QRect titleRect = QFontMetrics(titleFont).boundingRect(
                QRect(0, 0, titleTextW, 10000), Qt::AlignCenter | Qt::TextWordWrap, title);
            titleLbl->setMinimumHeight(titleRect.height() + 8);
            headerRow->addWidget(titleLbl, 1);
            cl->addLayout(headerRow);
        }

        auto *msgLbl = new QLabel(message, card);
        msgLbl->setAlignment(Qt::AlignCenter);
        msgLbl->setWordWrap(true);
        msgLbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:%2;background:transparent;border:0;")
                                  .arg(msgPx)
                                  .arg(isError ? QStringLiteral("#ff94a1") : QStringLiteral("#dce5f2")));
        cl->addWidget(msgLbl);

        auto *btnRow = new QHBoxLayout();
        btnRow->setAlignment(Qt::AlignCenter);
        auto *okBtn = new QPushButton(card);
        const QColor btnTint = isError ? QColor("#ffffff") : QColor("#69ff94");
        const QColor btnGlow = isError ? QColor(255, 255, 255, 160) : QColor(105, 255, 148, 120);
        okBtn->setIcon(QIcon(tintedIconPixmap(QStringLiteral(":/icons/ok.png"),
                                              QSize(m.buttonIconSize, m.buttonIconSize), btnTint)));
        okBtn->setIconSize(QSize(m.buttonIconSize, m.buttonIconSize));
        const int box = m.buttonIconSize + 12;
        okBtn->setFixedSize(box, box);
        okBtn->setCursor(Qt::PointingHandCursor);
        okBtn->setFocusPolicy(Qt::NoFocus);
        okBtn->setAttribute(Qt::WA_AlwaysShowToolTips);
        okBtn->setToolTip(QStringLiteral("OK"));
        okBtn->setStyleSheet(QStringLiteral("QPushButton{background:transparent;border:0;padding:0;border-radius:50%;} QPushButton:hover{background:transparent;}"));
        auto *ctrl = new ButtonGlowController(okBtn, true);
        ctrl->setStateGlow(btnGlow, 20);
        connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
        btnRow->addWidget(okBtn);
        cl->addLayout(btnRow);

        root->addWidget(card, 0, Qt::AlignCenter);

        for (const Qt::Key k : {Qt::Key_Escape, Qt::Key_Back, Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}) {
            auto *sc = new QShortcut(QKeySequence(k), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
            connect(sc, &QShortcut::activated, this, &QDialog::accept);
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(0, 0, 0, m_hostVisible ? qRound(255.0 * 0.35) : 210));
    }

private:
    bool m_hostVisible = true;
};

struct GuideCardEntry {
    QString accent;
    QString title;
    QString body;
    QString iconPath = {};
};

static QPointer<QWidget> resolveOverlayBlurTarget(QWidget *parent, bool *outHostVisible = nullptr)
{
    QWidget *hostWindow = parent ? parent->window() : nullptr;
    const bool hostVisible = hostWindow && hostWindow->isVisible();
    if (outHostVisible) *outHostVisible = hostVisible;
    QPointer<QWidget> blurTarget;
    if (hostVisible) {
        if (auto *propTarget = hostWindow->property("overlayBlurTarget").value<QWidget *>()) {
            blurTarget = propTarget;
        } else if (auto *mw = qobject_cast<MainWindow *>(hostWindow)) {
            blurTarget = mw->activeOverlayBlurTarget();
        }
    }
    return blurTarget;
}

class AppLegalTermsOverlay final : public QDialog {
public:
    AppLegalTermsOverlay(QWidget *parent,
                         const QString &titleText,
                         const QList<GuideCardEntry> &entries,
                         bool hostVisible)
        : QDialog(parent), m_hostVisible(hostVisible)
    {
        setModal(true);
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setStyleSheet(
            "QScrollArea{background:transparent;border:0;}"
            "QScrollArea > QWidget > QWidget{background:transparent;}"
            "QScrollBar:vertical{width:8px;background:rgba(255,255,255,15);border-radius:4px;}"
            "QScrollBar::handle:vertical{background:rgba(255,255,255,75);border-radius:4px;min-height:28px;}"
            "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}");

        const FullscreenMetrics m = computeFullscreenMetrics(parent);
        setGeometry(m.screenGeom);

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(34, 34, 34, 34);
        root->setAlignment(Qt::AlignCenter);

        const int cardRadius = qBound(22, qRound(m.screenH * 0.032), 40);
        const int headerPx = qMax(24, qRound(m.screenH * 0.034));
        const int titlePx = qMax(17, qRound(m.screenH * 0.024));
        const int bodyPx = qMax(14, qRound(m.screenH * 0.020));
        const int boxW = qMin(m.screenW - 68, qMax(680, qRound(m.screenW * 0.78)));
        const int boxH = qMin(m.screenH - 68, qMax(420, qRound(m.screenH * 0.78)));

        auto *card = new QFrame(this);
        card->setObjectName(QStringLiteral("legalOverlayCard"));
        card->setFixedSize(boxW, boxH);
        card->setStyleSheet(QString(
            "QFrame#legalOverlayCard{background:rgba(16,16,16,224);"
            "border:1px solid rgba(255,255,255,52);border-radius:%1px;}")
            .arg(cardRadius));

        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(34, 28, 34, 24);
        cl->setSpacing(qMax(14, qRound(m.screenH * 0.018)));

        auto *headerRow = new QHBoxLayout();
        headerRow->setSpacing(12);
        const int iconPx = qMax(26, qRound(m.screenH * 0.036));
        auto *iconLbl = new QLabel(card);
        iconLbl->setFixedSize(iconPx, iconPx);
        iconLbl->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/integration.png"), QSize(iconPx, iconPx)));
        iconLbl->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
        auto *titleLbl = new QLabel(titleText, card);
        titleLbl->setWordWrap(true);
        titleLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(headerPx));
        headerRow->addWidget(iconLbl, 0, Qt::AlignVCenter);
        headerRow->addWidget(titleLbl, 1, Qt::AlignVCenter);
        cl->addLayout(headerRow);

        auto *scroll = new QScrollArea(card);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setAttribute(Qt::WA_TranslucentBackground);
        scroll->viewport()->setAutoFillBackground(false);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

        auto *host = new QWidget(scroll);
        host->setAttribute(Qt::WA_TranslucentBackground);
        host->setStyleSheet(QStringLiteral("background:transparent;"));
        auto *listLayout = new QVBoxLayout(host);
        listLayout->setContentsMargins(0, 2, 10, 2);
        listLayout->setSpacing(qMax(10, qRound(m.screenH * 0.014)));

        const int sectionRadius = qMax(14, cardRadius / 2);
        for (const auto &entry : entries) {
            auto *sec = new QFrame(host);
            sec->setStyleSheet(QString(
                "QFrame{background:rgba(255,255,255,10);border:1px solid rgba(255,255,255,28);border-radius:%1px;}")
                .arg(sectionRadius));
            auto *sl = new QVBoxLayout(sec);
            sl->setContentsMargins(20, 14, 20, 14);
            sl->setSpacing(6);
            auto *tLbl = new QLabel(entry.title, sec);
            tLbl->setWordWrap(true);
            tLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:%2;background:transparent;border:0;")
                                    .arg(titlePx).arg(entry.accent));
            auto *bLbl = new QLabel(entry.body, sec);
            bLbl->setWordWrap(true);
            bLbl->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;border:0;")
                                    .arg(bodyPx));
            sl->addWidget(tLbl);
            sl->addWidget(bLbl);
            listLayout->addWidget(sec);
        }
        listLayout->addStretch(1);
        scroll->setWidget(host);
        cl->addWidget(scroll, 1);

        auto *btnRow = new QHBoxLayout();
        btnRow->setAlignment(Qt::AlignCenter);
        auto *okBtn = new QPushButton(card);
        okBtn->setIcon(QIcon(tintedIconPixmap(QStringLiteral(":/icons/ok.png"),
                                              QSize(m.buttonIconSize, m.buttonIconSize), QColor("#69ff94"))));
        okBtn->setIconSize(QSize(m.buttonIconSize, m.buttonIconSize));
        const int box = m.buttonIconSize + 12;
        okBtn->setFixedSize(box, box);
        okBtn->setCursor(Qt::PointingHandCursor);
        okBtn->setFocusPolicy(Qt::StrongFocus);
        okBtn->setDefault(true);
        okBtn->setAutoDefault(true);
        okBtn->setAccessibleName(QStringLiteral("OK"));
        okBtn->setAttribute(Qt::WA_AlwaysShowToolTips);
        okBtn->setToolTip(QStringLiteral("OK — close legal terms"));
        okBtn->setStyleSheet(QStringLiteral("QPushButton{background:transparent;border:0;padding:0;border-radius:50%;} QPushButton:hover{background:transparent;}"));
        auto *ctrl = new ButtonGlowController(okBtn, true);
        ctrl->setStateGlow(QColor(105, 255, 148, 120), 20);
        connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
        btnRow->addWidget(okBtn);
        cl->addLayout(btnRow);

        root->addWidget(card, 0, Qt::AlignCenter);
        QTimer::singleShot(0, okBtn, [okBtn] { okBtn->setFocus(Qt::OtherFocusReason); });

        for (const Qt::Key k : {Qt::Key_Escape, Qt::Key_Back, Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}) {
            auto *sc = new QShortcut(QKeySequence(k), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
            connect(sc, &QShortcut::activated, this, &QDialog::accept);
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), QColor(0, 0, 0, m_hostVisible ? qRound(255.0 * 0.35) : 210));
    }

private:
    bool m_hostVisible = true;
};

static void showAppLegalTermsOverlay(QWidget *parent, const QString &titleText, const QList<GuideCardEntry> &entries)
{
    QWidget *hostWindow = parent ? parent->window() : nullptr;
    bool hostVisible = true;
    const QPointer<QWidget> blurTarget = resolveOverlayBlurTarget(parent, &hostVisible);
    const int screenH = computeFullscreenMetrics(parent).screenH;
    const bool appliedBlur = blurTarget && blurTarget->isVisible() && !blurTarget->graphicsEffect();
    if (appliedBlur) {
        setWidgetBlurred(blurTarget, screenH, true);
    }

    AppLegalTermsOverlay overlay(hostWindow, titleText, entries, hostVisible);
    overlay.exec();

    if (appliedBlur && blurTarget) {
        setWidgetBlurred(blurTarget, screenH, false);
    }
}

static void showAppMessageOverlay(QWidget *parent, const QString &title, const QString &message, bool isError)
{
    QWidget *hostWindow = parent ? parent->window() : nullptr;
    bool hostVisible = true;
    const QPointer<QWidget> blurTarget = resolveOverlayBlurTarget(parent, &hostVisible);

    const int screenH = computeFullscreenMetrics(parent).screenH;
    const bool appliedBlur = blurTarget && blurTarget->isVisible() && !blurTarget->graphicsEffect();
    if (appliedBlur) {
        setWidgetBlurred(blurTarget, screenH, true);
    }

    AppMessageOverlay overlay(hostWindow, title, message, isError, hostVisible);
    overlay.exec();

    if (appliedBlur && blurTarget) {
        setWidgetBlurred(blurTarget, screenH, false);
    }
}

static void showAppError(QWidget *parent, const QString &title, const QString &message)
{
    showAppMessageOverlay(parent, title, message, true);
}

static void showAppNotice(QWidget *parent, const QString &title, const QString &message)
{
    showAppMessageOverlay(parent, title, message, false);
}

static bool showAppConfirm(QWidget *parent, const QString &promptText)
{
    QWidget *hostWindow = parent ? parent->window() : nullptr;
    const QPointer<QWidget> blurTarget = resolveOverlayBlurTarget(parent);

    const FullscreenMetrics m = computeFullscreenMetrics(parent);
    const bool appliedBlur = blurTarget && blurTarget->isVisible() && !blurTarget->graphicsEffect();
    if (appliedBlur) {
        setWidgetBlurred(blurTarget, m.screenH, true);
    }

    QDialog dlg(hostWindow);
    dlg.setModal(true);
    dlg.setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    dlg.setAttribute(Qt::WA_TranslucentBackground);
    dlg.setGeometry(m.screenGeom);

    auto *root = new QVBoxLayout(&dlg);
    root->setContentsMargins(0, 0, 0, 0);
    auto *overlay = new ConfirmOverlay(m.buttonIconSize, m.screenH, &dlg);
    overlay->setGeometry(dlg.rect());
    overlay->showPrompt(
        promptText,
        [&dlg] { dlg.accept(); },
        [&dlg] { dlg.reject(); });
    root->addWidget(overlay);

    auto *escShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), &dlg, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    QObject::connect(escShortcut, &QShortcut::activated, &dlg, &QDialog::reject);
    auto *backShortcut = new QShortcut(QKeySequence(Qt::Key_Back), &dlg, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    QObject::connect(backShortcut, &QShortcut::activated, &dlg, &QDialog::reject);

    const int res = dlg.exec();

    if (appliedBlur && blurTarget) {
        setWidgetBlurred(blurTarget, m.screenH, false);
    }
    return res == QDialog::Accepted;
}

class ToggleSwitch final : public QPushButton {
public:
    explicit ToggleSwitch(int switchHeight, QWidget *parent = nullptr)
        : QPushButton(parent), m_height(qMax(24, switchHeight))
    {
        setCheckable(true);
        setAutoDefault(false);
        setDefault(false);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setStyleSheet(QStringLiteral(
            "QPushButton{background:transparent;border:0;padding:0;border-radius:50%;}"
            "QPushButton:hover,QPushButton:pressed,QPushButton:checked{background:transparent;border:0;padding:0;border-radius:50%;}"));
        const QPixmap probe = tintedIconPixmap(QStringLiteral(":/icons/toggle_on.png"), QSize(m_height * 3, m_height));
        const int iconW = probe.isNull() ? qRound(m_height * 1.65) : probe.width();
        setIconSize(QSize(iconW, m_height));
        setFixedSize(iconW + 8, m_height + 8);
        connect(this, &QPushButton::toggled, this, [this](bool) { updateVisual(); });
        updateVisual();
    }

private:
    void updateVisual()
    {
        const bool on = isChecked();
        const QString res = on ? QStringLiteral(":/icons/toggle_on.png") : QStringLiteral(":/icons/toggle_off.png");
        setIcon(QIcon(tintedIconPixmap(res, iconSize(), QColor(Qt::white))));
    }

    int m_height = 36;
};

static void showFullscreenGuidePage(QWidget *parent,
                                    const QString &headerIconPath,
                                    const QString &titleText,
                                    const QList<GuideCardEntry> &entries,
                                    bool showVersion = false)
{
    FullscreenAmbientPage guideDlg(parent, headerIconPath, titleText, [&guideDlg] { guideDlg.accept(); });
    const FullscreenMetrics &hm = guideDlg.metrics();
    const int cardSpacing = qMax(12, qRound(hm.screenH * 0.015));
    const int titlePx = qMax(18, qRound(hm.regularTextPx * 0.62));
    const int bodyPx = qMax(14, qRound(hm.regularTextPx * 0.44));
    const int cardRadius = qMax(16, qRound(titlePx * 0.70));

    auto *scroll = new QScrollArea(guideDlg.middleZone());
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
        if (!entry.iconPath.isEmpty()) {
            auto *titleRow = new QHBoxLayout();
            titleRow->setSpacing(14);
            auto *ic = new QLabel(card);
            ic->setFixedSize(titlePx, titlePx);
            ic->setAlignment(Qt::AlignCenter);
            ic->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
            ic->setPixmap(tintedIconPixmap(entry.iconPath, QSize(titlePx, titlePx), QColor(entry.accent)));
            titleRow->addWidget(ic, 0, Qt::AlignVCenter);
            titleRow->addWidget(titleLbl, 1, Qt::AlignVCenter);
            cardLayout->addLayout(titleRow);
        } else {
            cardLayout->addWidget(titleLbl);
        }
        cardLayout->addWidget(bodyLbl);
        layout->addWidget(card);
    }
    layout->addStretch(1);

    scroll->setWidget(host);
    guideDlg.middleLayout()->addWidget(scroll, 0, Qt::AlignHCenter);
    guideDlg.middleLayout()->addStretch(1);
    auto *checkBtn = makeFullscreenIconButton(QStringLiteral(":/icons/ok.png"), hm.buttonIconSize,
                                                QStringLiteral("OK — close help"), guideDlg.bottomZone());
    checkBtn->setDefault(true);
    checkBtn->setAutoDefault(true);
    checkBtn->setFocusPolicy(Qt::StrongFocus);
    checkBtn->setAccessibleName(QStringLiteral("OK — close help"));
    guideDlg.bottomBar()->addStretch(1);
    if (showVersion) {
        auto *versionLabel = new QLabel(QStringLiteral("v") + QString::fromLatin1(KINETIQO_TRAINER_VERSION), guideDlg.bottomZone());
        versionLabel->setObjectName(QStringLiteral("helpVersionLabel"));
        const int versionRightPadPx = qMax(14, qRound(hm.screenH * 0.018));
        versionLabel->setStyleSheet(QStringLiteral("font-family:'Inter';font-size:%1px;font-weight:400;color:rgba(210,218,230,150);background:transparent;border:0;padding-right:%2px;")
                                       .arg(qMax(10, qRound(hm.screenH * 0.0126)))
                                       .arg(versionRightPadPx));
        versionLabel->setAccessibleName(QStringLiteral("Application version"));
        guideDlg.bottomBar()->addWidget(versionLabel, 0, Qt::AlignVCenter);
    }
    guideDlg.bottomBar()->addWidget(checkBtn);
    QObject::connect(checkBtn, &QPushButton::clicked, &guideDlg, &QDialog::accept);
    guideDlg.execFullscreen();
}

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

static QString makeProfileSpinBoxStyle(int inputFontPx, const QString &accentColor, int heightPx,
                                       int radiusPx, int btnWidthPx, int leftPadPx,
                                       const QString &bgCss, const QString &borderCss,
                                       const QString &hoverBgCss)
{
    const int halfBtnH = qMax(12, (heightPx - 2) / 2);
    return QString(
        "QSpinBox{background:%1;color:#ffffff;border:1px solid %2;border-radius:%3px;"
        "padding:0 %4px 0 %5px;font-size:%6px;font-weight:700;}"
        "QSpinBox:hover{background:%7;border:2px solid %8;}"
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
}

void MainWindow::openProfile()
{
    QSettings settings;
    FullscreenAmbientPage page(this, QStringLiteral(":/icons/user.png"), QStringLiteral("User profile"),
                               [&page] { page.accept(); });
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
    // The two-provider Integrations screen benefits from a wider working area;
    // preserve a responsive 3% outer margin while using up to 90% of the screen.
    columnsHost->setFixedWidth(qMin(qRound(m.screenW * 0.90),
                                    m.screenW - qMax(58, qRound(m.screenW * 0.06))));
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
            "QLineEdit:hover{background:rgba(255,255,255,22);border:2px solid %3;}")
            .arg(inputRadius).arg(inputFontPx).arg(accentColor);
    };
    auto makeSpinBoxStyle = [inputFontPx](const QString &accentColor, int heightPx, int radiusPx,
                                         int btnWidthPx, int leftPadPx, const QString &bgCss,
                                         const QString &borderCss, const QString &hoverBgCss) {
        return makeProfileSpinBoxStyle(inputFontPx, accentColor, heightPx, radiusPx, btnWidthPx,
                                       leftPadPx, bgCss, borderCss, hoverBgCss);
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
    maxHr->setValue(settings.value("profile/maxHeartRate", 180).toInt());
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
        {QStringLiteral("Maximum HR"), QStringLiteral(":/icons/heart.png"),     QStringLiteral("#ff647c"), maxHr}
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
        if (spec.editor == name) {
            spec.editor->setMinimumWidth(qMax(170, qRound(m.contentWidth * 0.175)));
        } else {
            spec.editor->setFixedWidth(qMax(155, qRound(m.contentWidth * 0.140)));
        }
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
    zonesIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(sectionIconSize, sectionIconSize), QColor("#ff647c")));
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
        {QStringLiteral("Zone 1 start"), QStringLiteral("Recovery"),  QColor("#38a8ff"), 50},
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
        percent->setFixedSize(qMax(124, qRound(m.contentWidth * 0.108)), zoneInputH);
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
        QStringLiteral("Changes save automatically; BPM values update live when maximum HR or a zone percentage changes."),
        page.bottomZone());
    statusLabel->setWordWrap(true);
    statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(statusFontPx));

    auto *resetBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_reload.png"), m.buttonIconSize, QStringLiteral("Reset heart rate zones to defaults"), page.bottomZone());

    page.bottomBar()->setSpacing(18);
    page.bottomBar()->addWidget(statusLabel, 1);
    page.bottomBar()->addWidget(resetBtn);

    auto isZonesValid = [&] {
        bool valid = percentages.last()->value() == 100;
        for (int i = 1; i < 6; ++i) {
            valid = valid && percentages.at(i)->value() > percentages.at(i - 1)->value();
        }
        return valid;
    };

    auto saveZonePercentages = [&] {
        if (!isZonesValid()) return;
        QVariantList values;
        for (auto *percent : percentages) values.append(percent->value());
        settings.setValue("profile/hrZonePercentages", values);
    };

    auto recalculate = [&] {
        maxHrBadge->setText(QString("Max %1 bpm").arg(maxHr->value()));
        for (int row = 0; row < 6; ++row) {
            const int pct = percentages.at(row)->value();
            const int bpm = qRound(maxHr->value() * pct / 100.0);
            bpmLabels.at(row)->setText(QString("%1 bpm").arg(bpm));
        }
        if (isZonesValid()) {
            statusLabel->setText(QStringLiteral("Changes save automatically; BPM values update live when maximum HR or a zone percentage changes."));
            statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(statusFontPx));
        } else {
            statusLabel->setText(QStringLiteral("Percentages must increase strictly from Zone 1 up to 100% Maximum HR."));
            statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#ff647c;background:transparent;").arg(statusFontPx));
        }
    };

    auto saveAthleteFields = [&] {
        settings.setValue("profile/name", name->text().trimmed());
        settings.setValue("profile/heightCm", height->value());
        settings.setValue("profile/weightKg", weight->value());
        settings.setValue("profile/maxHeartRate", maxHr->value());
    };

    connect(name, &QLineEdit::textChanged, &page, [&](const QString &text) {
        settings.setValue("profile/name", text.trimmed());
    });
    connect(ftp, qOverload<int>(&QSpinBox::valueChanged), &page, [&](int value) {
        QString error;
        if (!m_repository.setFtp(value, &error)) {
            showAppError(&page, QStringLiteral("Could not save FTP"), error);
            return;
        }
    });
    connect(height, qOverload<int>(&QSpinBox::valueChanged), &page, [&](int value) {
        settings.setValue("profile/heightCm", value);
    });
    connect(weight, qOverload<int>(&QSpinBox::valueChanged), &page, [&](int value) {
        settings.setValue("profile/weightKg", value);
    });
    connect(maxHr, qOverload<int>(&QSpinBox::valueChanged), &page, [&](int value) {
        settings.setValue("profile/maxHeartRate", value);
        recalculate();
    });

    for (auto *percent : percentages) {
        connect(percent, qOverload<int>(&QSpinBox::valueChanged), &page, [&] {
            recalculate();
            saveZonePercentages();
        });
    }
    recalculate();

    connect(resetBtn, &QPushButton::clicked, &page, [&] {
        for (int row = 0; row < 6; ++row) {
            const QSignalBlocker blocker(percentages.at(row));
            percentages.at(row)->setValue(zoneMetas.at(row).defaultPct);
        }
        recalculate();
        saveZonePercentages();
    });

    connect(&page, &QDialog::finished, &page, [&](int) {
        ftp->interpretText();
        height->interpretText();
        weight->interpretText();
        maxHr->interpretText();
        for (auto *percent : percentages) percent->interpretText();
        saveAthleteFields();
        QString error;
        m_repository.setFtp(ftp->value(), &error);
        recalculate();
        saveZonePercentages();
    });

    page.execFullscreen();
}

void MainWindow::updateIntegrationsButtonTooltip()
{
    if (!m_integrationsBtn) return;
    QString garminPart = QStringLiteral("Garmin: Not connected");
    if (m_garminSync.isConnected()) {
        const QString name = m_garminSync.displayName();
        garminPart = name.isEmpty()
            ? QStringLiteral("Garmin: Connected")
            : QStringLiteral("Garmin: Connected (%1)").arg(name);
    } else if (m_garminSync.authState() == GarminSyncService::AuthState::ReauthRequired) {
        garminPart = QStringLiteral("Garmin: Session expired");
    }

    QString stravaPart = QStringLiteral("Strava: Not connected");
    if (m_stravaSync.isConnected()) {
        const QString name = m_stravaSync.displayName();
        stravaPart = name.isEmpty()
            ? QStringLiteral("Strava: Connected")
            : QStringLiteral("Strava: Connected (%1)").arg(name);
    } else if (m_stravaSync.authState() == StravaSyncService::AuthState::ReauthRequired) {
        stravaPart = QStringLiteral("Strava: Re-auth required");
    }

    QString intervalsPart = QStringLiteral("Intervals.icu: Not connected");
    if (m_intervalsSync.isConnected()) {
        const QString name = m_intervalsSync.displayName();
        intervalsPart = name.isEmpty()
            ? QStringLiteral("Intervals.icu: Connected")
            : QStringLiteral("Intervals.icu: Connected (%1)").arg(name);
    } else if (m_intervalsSync.authState() == IntervalsIcuSyncService::AuthState::ReauthRequired) {
        intervalsPart = QStringLiteral("Intervals.icu: Re-auth required");
    }

    m_integrationsBtn->setToolTip(QStringLiteral("Integrations — %1 · %2 · %3").arg(garminPart, stravaPart, intervalsPart));
}

void MainWindow::openIntegrations()
{
    FullscreenAmbientPage page(this, QStringLiteral(":/icons/integration.png"), QStringLiteral("Integrations"),
                               [&page, this] {
                                   m_stravaSync.cancelBrowserOAuth();
                                   page.accept();
                               });
    const FullscreenMetrics &m = page.metrics();

    // Give the two provider panels a little more room without losing the
    // fullscreen safe areas: reduce the page's outer horizontal/vertical
    // padding by 20% specifically for Integrations.
    const int originalHorizontalMargin = qMax(18, (m.screenW - m.contentWidth) / 2);
    page.applyCompactDetailSpacing(qMax(18, qRound(originalHorizontalMargin * 0.80)),
                                   qRound(24 * 0.80),
                                   qMax(96, qRound(m.screenH * 0.14)));

    const int colGap = qMax(24, qRound(m.screenH * 0.028));
    const int cardHeight = m.maxMiddleHeight;
    const int cardRadius = qBound(14, qRound(cardHeight * 0.032), 22);
    // Slightly larger type improves readability; the small +1px steps keep
    // the dense provider forms from feeling oversized.
    const int sectionTitlePx = qMax(22, qRound(m.regularTextPx * 0.60));
    const int labelPx = qMax(16, qRound(m.screenH * 0.021) + 1);
    const int bodyPx = qMax(15, qRound(m.screenH * 0.019) + 1);
    const int smallPx = qMax(14, qRound(m.screenH * 0.017) + 1);
    const int inputHeight = qBound(38, qRound(m.screenH * 0.045), 54);
    const int inputRadius = qMax(9, qRound(inputHeight * 0.24));
    const int btnHeight = qBound(40, qRound(m.screenH * 0.047), 56);
    const int btnRadius = qMax(10, qRound(btnHeight * 0.26));
    const int statusFontPx = qMax(17, qRound(m.screenH * 0.024) + 1);
    const int toggleH = qMax(26, qRound(m.screenH * 0.034));
    const int logoH = qMax(36, qRound(m.screenH * 0.052));
    const int boxPadX = qMax(20, qRound(m.screenH * 0.020));
    const int boxPadY = qMax(14, qRound(m.screenH * 0.015));

    auto *tabsHost = new QWidget(page.middleZone());
    tabsHost->setAttribute(Qt::WA_TranslucentBackground);
    tabsHost->setStyleSheet(QStringLiteral("background:transparent;"));
    tabsHost->setFixedWidth(qMin(qRound(m.contentWidth * 0.86), qMax(760, qRound(m.screenW * 0.68))));
    auto *tabsHostLayout = new QVBoxLayout(tabsHost);
    tabsHostLayout->setContentsMargins(0, 0, 0, 0);
    tabsHostLayout->setSpacing(0);

    const int tabIconPx = qMax(26, qRound(m.screenH * 0.036));
    const int tabFontPx = qMax(20, qRound(m.regularTextPx * 0.54));
    auto *providerTabs = new QTabWidget(tabsHost);
    providerTabs->setIconSize(QSize(tabIconPx, tabIconPx));
    providerTabs->setFixedHeight(cardHeight);
    providerTabs->tabBar()->setExpanding(false);
    providerTabs->tabBar()->setDrawBase(false);
    providerTabs->tabBar()->setCursor(Qt::PointingHandCursor);
    providerTabs->tabBar()->setFocusPolicy(Qt::StrongFocus);
    providerTabs->tabBar()->setStyleSheet(QStringLiteral(
        "QTabBar{border:0;background:transparent;}"
        "QTabBar::tab{background:rgba(255,255,255,8);color:#8996a8;padding:12px 26px;margin-right:14px;"
        "border:1px solid rgba(255,255,255,22);border-bottom:4px solid transparent;border-top-left-radius:12px;border-top-right-radius:12px;"
        "font-size:%1px;font-weight:700;}"
        "QTabBar::tab:selected{background:rgba(255,255,255,18);color:#ffffff;font-weight:800;border-color:rgba(255,255,255,48);border-bottom:4px solid #65d8ff;}"
        "QTabBar::tab:hover:!selected{background:rgba(255,255,255,14);color:#dce5f2;border-bottom:4px solid rgba(101,216,255,110);}")
        .arg(tabFontPx));
    providerTabs->setStyleSheet(QStringLiteral("QTabWidget::pane{border:none;background:transparent;padding-top:14px;}"));
    tabsHostLayout->addWidget(providerTabs);

    const QString insetCss = QString(
        "QFrame#insetCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
        .arg(cardRadius);
    const QString garminLineEditCss = QString(
        "QLineEdit{background:rgba(255,255,255,14);color:#ffffff;border:1px solid rgba(255,255,255,45);"
        "border-radius:%1px;padding:0 12px;font-size:%2px;font-weight:600;}"
        "QLineEdit:hover{background:rgba(255,255,255,22);border:2px solid #007CC3;}")
        .arg(inputRadius).arg(labelPx);
    const QString stravaLineEditCss = QString(
        "QLineEdit{background:rgba(255,255,255,14);color:#ffffff;border:1px solid rgba(255,255,255,45);"
        "border-radius:%1px;padding:0 12px;font-size:%2px;font-weight:600;}"
        "QLineEdit:hover{background:rgba(255,255,255,22);border:2px solid #FC4C02;}")
        .arg(inputRadius).arg(labelPx);
    const QString intervalsLineEditCss = QString(
        "QLineEdit{background:rgba(255,255,255,14);color:#ffffff;border:1px solid rgba(255,255,255,45);"
        "border-radius:%1px;padding:0 12px;font-size:%2px;font-weight:600;}"
        "QLineEdit:hover{background:rgba(255,255,255,22);border:2px solid #28B899;}")
        .arg(inputRadius).arg(labelPx);
    const QString comboCss = QString(
        "QComboBox{background:rgba(255,255,255,14);color:#ffffff;border:1px solid rgba(255,255,255,45);"
        "border-radius:%1px;padding:0 12px;font-size:%2px;font-weight:600;min-height:%3px;}"
        "QComboBox:hover{border:2px solid #007CC3;}"
        "QComboBox QAbstractItemView{background:#181e27;color:#ffffff;border:1px solid #3c4b5f;selection-background-color:#007CC3;}")
        .arg(inputRadius).arg(labelPx).arg(inputHeight);
    const QString checkCss = QString(
        "QCheckBox{color:#ffffff;font-size:%1px;font-weight:700;spacing:10px;background:transparent;border:0;}"
        "QCheckBox::indicator{width:20px;height:20px;border-radius:6px;border:2px solid rgba(255,255,255,110);background:rgba(255,255,255,12);}"
        "QCheckBox::indicator:checked{background:#69ff94;border-color:#69ff94;}")
        .arg(bodyPx);

    auto styleActionBtn = [btnHeight, btnRadius, bodyPx](QPushButton *btn, const QString &bg, const QString &hoverBg,
                                                         const QString &fg, const QString &border) {
        btn->setAutoDefault(false);
        btn->setDefault(false);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::StrongFocus);
        btn->setFixedHeight(btnHeight);
        btn->setStyleSheet(QString(
            "QPushButton{background:%1;color:%2;border:1px solid %3;border-radius:%4px;"
            "padding:0 16px;font-size:%5px;font-weight:700;}"
            "QPushButton:hover{background:%6;}"
            "QPushButton:disabled{background:rgba(255,255,255,10);color:#6e7c90;border-color:rgba(255,255,255,20);}")
            .arg(bg, fg, border).arg(btnRadius).arg(bodyPx).arg(hoverBg));
    };

    auto makeProviderHeader = [&](QFrame *card, const QString &logoPath, const QString &fallbackText, QLabel **pillOut) {
        auto *header = new QHBoxLayout();
        header->setSpacing(12);
        auto *logoLbl = new QLabel(card);
        logoLbl->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
        const QPixmap logo(logoPath);
        if (!logo.isNull()) {
            const QPixmap scaled = logo.scaledToHeight(logoH, Qt::SmoothTransformation);
            logoLbl->setPixmap(scaled);
            logoLbl->setFixedSize(scaled.size());
        } else {
            logoLbl->setText(fallbackText);
            logoLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
        }
        auto *pill = new QLabel(card);
        pill->setAlignment(Qt::AlignCenter);
        header->addWidget(logoLbl, 0, Qt::AlignVCenter);
        header->addStretch(1);
        header->addWidget(pill, 0, Qt::AlignVCenter);
        *pillOut = pill;
        return header;
    };

    auto setConnPill = [btnHeight, smallPx](QLabel *pill, const QString &text, const QString &fg,
                                            const QString &bg, const QString &border) {
        pill->setText(text);
        pill->setStyleSheet(QString(
            "background:%1;color:%2;border:1px solid %3;border-radius:%4px;padding:5px 14px;font-size:%5px;font-weight:700;")
            .arg(bg, fg, border).arg(qMax(12, btnHeight / 3)).arg(smallPx));
    };

    auto makeSecretInputRow = [&](QWidget *parentWidget, const QString &placeholder, const QString &initialText,
                                  const QString &editCss, QLineEdit **editOut) {
        auto *row = new QHBoxLayout();
        row->setSpacing(10);
        auto *edit = new QLineEdit(initialText, parentWidget);
        edit->setPlaceholderText(placeholder);
        edit->setEchoMode(QLineEdit::Password);
        edit->setFixedHeight(inputHeight);
        edit->setStyleSheet(editCss);
        auto *showBtn = new QPushButton(QStringLiteral("Show"), parentWidget);
        showBtn->setCheckable(true);
        styleActionBtn(showBtn, QStringLiteral("rgba(255,255,255,14)"), QStringLiteral("rgba(255,255,255,24)"),
                       QStringLiteral("#dce5f2"), QStringLiteral("rgba(255,255,255,36)"));
        showBtn->setFixedHeight(inputHeight);
        connect(showBtn, &QPushButton::toggled, &page, [edit, showBtn](bool checked) {
            edit->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password);
            showBtn->setText(checked ? QStringLiteral("Hide") : QStringLiteral("Show"));
        });
        row->addWidget(edit, 1);
        row->addWidget(showBtn);
        *editOut = edit;
        return row;
    };

    auto setSpacedLabelText = [](QLabel *lbl, const QString &text, int lineHeightPct = 118) {
        if (!lbl) return;
        lbl->setTextFormat(Qt::RichText);
        lbl->setWordWrap(true);
        const QString escaped = text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        lbl->setText(QStringLiteral("<div style=\"line-height:%1%;\">%2</div>").arg(lineHeightPct).arg(escaped));
    };

    auto makeToggleRow = [&](QWidget *parentHost, const QString &titleText, const QString &subText,
                             bool initialValue, ToggleSwitch **toggleOut) {
        auto *row = new QFrame(parentHost);
        row->setObjectName(QStringLiteral("insetCard"));
        row->setStyleSheet(QString(
            "QFrame#insetCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}"
            "QFrame#insetCard:hover{background:rgba(24,24,24,215);border:1px solid rgba(255,255,255,65);}")
            .arg(cardRadius));
        row->setCursor(Qt::PointingHandCursor);
        auto *rl = new QHBoxLayout(row);
        rl->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
        rl->setSpacing(14);

        auto *textCol = new QVBoxLayout();
        textCol->setSpacing(4);
        auto *tLbl = new QLabel(row);
        setSpacedLabelText(tLbl, titleText, 118);
        tLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#ffffff;background:transparent;border:0;").arg(labelPx));
        auto *sLbl = new QLabel(row);
        setSpacedLabelText(sLbl, subText, 122);
        sLbl->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#9ea9ba;background:transparent;border:0;").arg(smallPx));
        textCol->addWidget(tLbl);
        textCol->addWidget(sLbl);

        auto *sw = new ToggleSwitch(toggleH, row);
        sw->setChecked(initialValue);

        rl->addLayout(textCol, 1);
        rl->addWidget(sw, 0, Qt::AlignVCenter);

        class RowClickFilter final : public QObject {
        public:
            RowClickFilter(QWidget *rowWidget, QPushButton *toggleBtn)
                : QObject(rowWidget), m_row(rowWidget), m_toggle(toggleBtn) {}
        protected:
            bool eventFilter(QObject *watched, QEvent *ev) override
            {
                if (watched == m_row && ev->type() == QEvent::MouseButtonRelease) {
                    auto *me = static_cast<QMouseEvent *>(ev);
                    if (me->button() == Qt::LeftButton && m_toggle) {
                        m_toggle->click();
                        return true;
                    }
                }
                return QObject::eventFilter(watched, ev);
            }
        private:
            QWidget *m_row = nullptr;
            QPushButton *m_toggle = nullptr;
        };
        row->installEventFilter(new RowClickFilter(row, sw));
        *toggleOut = sw;
        return row;
    };

    auto syncStackPagePolicies = [](QStackedWidget *stack) {
        if (!stack) return;
        const int cur = stack->currentIndex();
        for (int i = 0; i < stack->count(); ++i) {
            if (QWidget *w = stack->widget(i)) {
                w->setSizePolicy(QSizePolicy::Preferred, i == cur ? QSizePolicy::Preferred : QSizePolicy::Ignored);
            }
        }
        stack->updateGeometry();
    };

    // ---------------- Tab 2: Garmin Connect ----------------
    auto *garminCard = new QFrame(providerTabs);
    garminCard->setAttribute(Qt::WA_TranslucentBackground);
    garminCard->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
    auto *garminOuter = new QVBoxLayout(garminCard);
    garminOuter->setContentsMargins(0, 0, 0, 0);
    garminOuter->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    QLabel *connPill = nullptr;
    garminOuter->addLayout(makeProviderHeader(garminCard, QStringLiteral(":/icons/garmin_logo.png"),
                                              QStringLiteral("GARMIN"), &connPill));

    auto *garminScroll = new QScrollArea(garminCard);
    garminScroll->setWidgetResizable(true);
    garminScroll->setFrameShape(QFrame::NoFrame);
    garminScroll->setAttribute(Qt::WA_TranslucentBackground);
    garminScroll->viewport()->setAutoFillBackground(false);
    garminScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    garminScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *garminBodyHost = new QWidget(garminScroll);
    garminBodyHost->setAttribute(Qt::WA_TranslucentBackground);
    garminBodyHost->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *garminBodyLayout = new QVBoxLayout(garminBodyHost);
    garminBodyLayout->setContentsMargins(0, 0, 4, 0);
    garminBodyLayout->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    auto *accountStack = new QStackedWidget(garminBodyHost);
    accountStack->setStyleSheet(QStringLiteral("background:transparent;"));

    // Garmin Page 0: SSO Login + MFA
    auto *authInputPage = new QWidget(accountStack);
    authInputPage->setStyleSheet(QStringLiteral("background:transparent;"));
    const int stackBottomPad = qMax(10, qRound(m.screenH * 0.012));
    auto *ssoLayout = new QVBoxLayout(authInputPage);
    ssoLayout->setContentsMargins(0, 0, 0, stackBottomPad);
    ssoLayout->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    auto *emailEdit = new QLineEdit(m_garminSync.email(), authInputPage);
    emailEdit->setPlaceholderText(QStringLiteral("Garmin Connect email"));
    emailEdit->setFixedHeight(inputHeight);
    emailEdit->setStyleSheet(garminLineEditCss);

    QLineEdit *passwordEdit = nullptr;
    auto *pwRow = makeSecretInputRow(authInputPage, QStringLiteral("Garmin Connect password (never saved)"),
                                     QString(), garminLineEditCss, &passwordEdit);

    auto *domainRow = new QHBoxLayout();
    domainRow->setSpacing(12);
    auto *domainLbl = new QLabel(QStringLiteral("Region"), authInputPage);
    domainLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#b8c5d6;background:transparent;border:0;").arg(bodyPx));
    auto *domainCombo = new QComboBox(authInputPage);
    domainCombo->addItem(QStringLiteral("garmin.com (Global)"), QStringLiteral("garmin.com"));
    domainCombo->addItem(QStringLiteral("garmin.cn (China)"), QStringLiteral("garmin.cn"));
    domainCombo->setCurrentIndex(m_garminSync.domain() == QStringLiteral("garmin.cn") ? 1 : 0);
    domainCombo->setStyleSheet(comboCss);
    domainRow->addWidget(domainLbl);
    domainRow->addWidget(domainCombo, 1);

    auto *mfaBox = new QFrame(authInputPage);
    mfaBox->setObjectName(QStringLiteral("insetCard"));
    mfaBox->setStyleSheet(QString(
        "QFrame#insetCard{background:rgba(245,189,79,18);border:1px solid rgba(245,189,79,120);border-radius:%1px;}")
        .arg(qMax(10, inputRadius)));
    auto *mfaLayout = new QVBoxLayout(mfaBox);
    mfaLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    mfaLayout->setSpacing(10);
    auto *mfaTitle = new QLabel(mfaBox);
    setSpacedLabelText(mfaTitle, QStringLiteral("Two-step verification required — enter your Garmin MFA code:"), 118);
    mfaTitle->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#f5bd4f;background:transparent;border:0;").arg(bodyPx));
    auto *mfaInputRow = new QHBoxLayout();
    mfaInputRow->setSpacing(10);
    auto *mfaCodeEdit = new QLineEdit(mfaBox);
    mfaCodeEdit->setPlaceholderText(QStringLiteral("6-digit verification code"));
    mfaCodeEdit->setFixedHeight(inputHeight);
    mfaCodeEdit->setStyleSheet(garminLineEditCss);
    auto *verifyMfaBtn = new QPushButton(QStringLiteral("Verify MFA"), mfaBox);
    styleActionBtn(verifyMfaBtn, QStringLiteral("#f5bd4f"), QStringLiteral("#ffd170"), QStringLiteral("#10141c"), QStringLiteral("#ffd170"));
    verifyMfaBtn->setFixedHeight(inputHeight);
    mfaInputRow->addWidget(mfaCodeEdit, 1);
    mfaInputRow->addWidget(verifyMfaBtn);
    mfaLayout->addWidget(mfaTitle);
    mfaLayout->addLayout(mfaInputRow);
    mfaBox->hide();

    auto *ssoBtnRow = new QHBoxLayout();
    auto *connectGarminBtn = new QPushButton(QStringLiteral("Connect Garmin"), authInputPage);
    styleActionBtn(connectGarminBtn, QStringLiteral("#007CC3"), QStringLiteral("#0e8ed6"), QStringLiteral("#ffffff"), QStringLiteral("#3aa7e8"));
    ssoBtnRow->addWidget(connectGarminBtn);
    ssoBtnRow->addStretch(1);

    ssoLayout->addWidget(emailEdit);
    ssoLayout->addLayout(pwRow);
    ssoLayout->addLayout(domainRow);
    ssoLayout->addWidget(mfaBox);
    ssoLayout->addLayout(ssoBtnRow);

    // Garmin Page 1: Connected Summary
    auto *connectedPage = new QWidget(accountStack);
    connectedPage->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *connectedLayout = new QVBoxLayout(connectedPage);
    connectedLayout->setContentsMargins(0, 0, 0, stackBottomPad);
    connectedLayout->setSpacing(10);

    auto *accountSummaryCard = new QFrame(connectedPage);
    accountSummaryCard->setObjectName(QStringLiteral("insetCard"));
    accountSummaryCard->setStyleSheet(insetCss);
    auto *summaryLayout = new QVBoxLayout(accountSummaryCard);
    summaryLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    summaryLayout->setSpacing(7);

    auto *accountNameLbl = new QLabel(accountSummaryCard);
    accountNameLbl->setWordWrap(true);
    accountNameLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    auto *accountMetaLbl = new QLabel(accountSummaryCard);
    accountMetaLbl->setWordWrap(true);
    accountMetaLbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#b8c5d6;background:transparent;border:0;").arg(bodyPx));
    auto *tokenMetaLbl = new QLabel(accountSummaryCard);
    tokenMetaLbl->setWordWrap(true);
    tokenMetaLbl->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#9ea9ba;background:transparent;border:0;").arg(smallPx));
    summaryLayout->addWidget(accountNameLbl);
    summaryLayout->addWidget(accountMetaLbl);
    summaryLayout->addWidget(tokenMetaLbl);

    auto *connectedBtnsRow = new QHBoxLayout();
    connectedBtnsRow->setSpacing(10);
    auto *testConnBtn = new QPushButton(QStringLiteral("Test Connection"), connectedPage);
    auto *disconnectBtn = new QPushButton(QStringLiteral("Disconnect"), connectedPage);
    styleActionBtn(testConnBtn, QStringLiteral("#007CC3"), QStringLiteral("#0e8ed6"), QStringLiteral("#ffffff"), QStringLiteral("#3aa7e8"));
    styleActionBtn(disconnectBtn, QStringLiteral("rgba(255,100,124,28)"), QStringLiteral("rgba(255,100,124,52)"), QStringLiteral("#ff8a9c"), QStringLiteral("rgba(255,100,124,140)"));
    const int connBtnPadH = btnHeight + qMax(10, qRound(m.screenH * 0.012));
    const QString symBtnPad = QStringLiteral("padding:10px 18px;");
    testConnBtn->setMinimumHeight(connBtnPadH);
    disconnectBtn->setMinimumHeight(connBtnPadH);
    testConnBtn->setStyleSheet(testConnBtn->styleSheet() + QStringLiteral("QPushButton{%1}").arg(symBtnPad));
    disconnectBtn->setStyleSheet(disconnectBtn->styleSheet() + QStringLiteral("QPushButton{%1}").arg(symBtnPad));
    connectedBtnsRow->addWidget(testConnBtn);
    connectedBtnsRow->addWidget(disconnectBtn);

    connectedLayout->addWidget(accountSummaryCard);
    connectedLayout->addLayout(connectedBtnsRow);

    accountStack->addWidget(authInputPage);
    accountStack->addWidget(connectedPage);
    garminBodyLayout->addWidget(accountStack);

    // Garmin upload preferences (moved into left column)
    ToggleSwitch *autoUploadToggle = nullptr;
    ToggleSwitch *privateToggle = nullptr;
    garminBodyLayout->addWidget(makeToggleRow(
        garminBodyHost,
        QStringLiteral("Automatically upload to Garmin once activity completes"),
        QStringLiteral("Uploads recorded .FIT rides automatically after saving locally."),
        m_garminSync.autoUpload(),
        &autoUploadToggle));
    garminBodyLayout->addWidget(makeToggleRow(
        garminBodyHost,
        QStringLiteral("Private"),
        QStringLiteral("Mark uploaded Garmin Connect activities as Private (visible only to you)."),
        m_garminSync.uploadPrivate(),
        &privateToggle));

    // Garmin Legal notice card
    auto *legalCard = new QFrame(garminBodyHost);
    legalCard->setObjectName(QStringLiteral("insetCard"));
    legalCard->setStyleSheet(insetCss);
    auto *legalLayout = new QVBoxLayout(legalCard);
    legalLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    legalLayout->setSpacing(9);

    auto *legalCheck = new QCheckBox(
        QStringLiteral("I understand and accept the Garmin Connect upload & data notice"),
        legalCard);
    legalCheck->setChecked(m_garminSync.legalAcceptedAt() > 0);
    legalCheck->setCursor(Qt::PointingHandCursor);
    legalCheck->setFocusPolicy(Qt::StrongFocus);
    legalCheck->setStyleSheet(checkCss);

    auto *legalSummary = new QLabel(legalCard);
    setSpacedLabelText(
        legalSummary,
        QStringLiteral("Unofficial Garmin Connect integration: uploads send .FIT ride telemetry over HTTPS to Garmin Connect, governed by Garmin's Privacy Policy and Terms of Use. Kinetiqo Trainer is independent and not affiliated with Garmin Ltd."),
        122);
    legalSummary->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#9ea9ba;background:transparent;border:0;").arg(smallPx));

    auto *viewTermsBtn = new QPushButton(QStringLiteral("View full legal terms"), legalCard);
    styleActionBtn(viewTermsBtn, QStringLiteral("rgba(255,255,255,12)"), QStringLiteral("rgba(255,255,255,24)"), QStringLiteral("#65d8ff"), QStringLiteral("rgba(101,216,255,80)"));
    viewTermsBtn->setFixedHeight(qMax(30, btnHeight - 8));
    viewTermsBtn->setFocusPolicy(Qt::StrongFocus);

    legalLayout->addWidget(legalCheck);
    legalLayout->addWidget(legalSummary);
    legalLayout->addWidget(viewTermsBtn, 0, Qt::AlignLeft);
    garminBodyLayout->addWidget(legalCard);
    garminBodyLayout->addStretch(1);

    garminScroll->setWidget(garminBodyHost);
    garminOuter->addWidget(garminScroll, 1);

    // ---------------- Tab 1: Strava Integration ----------------
    auto *stravaCard = new QFrame(providerTabs);
    stravaCard->setAttribute(Qt::WA_TranslucentBackground);
    stravaCard->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
    auto *stravaOuter = new QVBoxLayout(stravaCard);
    stravaOuter->setContentsMargins(0, 0, 0, 0);
    stravaOuter->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    QLabel *stravaConnPill = nullptr;
    stravaOuter->addLayout(makeProviderHeader(stravaCard, QStringLiteral(":/icons/strava_logo.png"),
                                              QStringLiteral("STRAVA"), &stravaConnPill));

    auto *stravaScroll = new QScrollArea(stravaCard);
    stravaScroll->setWidgetResizable(true);
    stravaScroll->setFrameShape(QFrame::NoFrame);
    stravaScroll->setAttribute(Qt::WA_TranslucentBackground);
    stravaScroll->viewport()->setAutoFillBackground(false);
    stravaScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    stravaScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *stravaBodyHost = new QWidget(stravaScroll);
    stravaBodyHost->setAttribute(Qt::WA_TranslucentBackground);
    stravaBodyHost->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *stravaBodyLayout = new QVBoxLayout(stravaBodyHost);
    stravaBodyLayout->setContentsMargins(0, 0, 4, 0);
    stravaBodyLayout->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    auto *stravaAccountStack = new QStackedWidget(stravaBodyHost);
    stravaAccountStack->setStyleSheet(QStringLiteral("background:transparent;"));

    // Strava Page 0: API Credentials & OAuth2
    auto *stravaAuthPage = new QWidget(stravaAccountStack);
    stravaAuthPage->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *stravaAuthLayout = new QVBoxLayout(stravaAuthPage);
    stravaAuthLayout->setContentsMargins(0, 0, 0, stackBottomPad);
    stravaAuthLayout->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    auto *stravaClientIdEdit = new QLineEdit(m_stravaSync.clientId(), stravaAuthPage);
    stravaClientIdEdit->setPlaceholderText(QStringLiteral("Strava API Client ID"));
    stravaClientIdEdit->setFixedHeight(inputHeight);
    stravaClientIdEdit->setStyleSheet(stravaLineEditCss);

    QLineEdit *stravaClientSecretEdit = nullptr;
    auto *stravaSecretRow = makeSecretInputRow(stravaAuthPage, QStringLiteral("Strava API Client Secret"),
                                               QString(), stravaLineEditCss, &stravaClientSecretEdit);

    QLineEdit *stravaRefreshTokenEdit = nullptr;
    auto *stravaTokenRow = makeSecretInputRow(stravaAuthPage, QStringLiteral("Advanced: Strava Refresh Token (optional)"),
                                              QString(), stravaLineEditCss, &stravaRefreshTokenEdit);

    auto *stravaBtnRow = new QHBoxLayout();
    stravaBtnRow->setSpacing(10);
    auto *connectStravaBtn = new QPushButton(QStringLiteral("Connect Strava"), stravaAuthPage);
    auto *authorizeStravaBtn = new QPushButton(QStringLiteral("Authorize in Browser"), stravaAuthPage);
    auto *cancelStravaAuthBtn = new QPushButton(QStringLiteral("Cancel"), stravaAuthPage);
    // Browser OAuth is the recommended and least error-prone path. Manual
    // refresh-token entry remains available as a secondary/advanced workflow.
    styleActionBtn(connectStravaBtn, QStringLiteral("rgba(255,255,255,12)"), QStringLiteral("rgba(255,255,255,24)"), QStringLiteral("#dce5f2"), QStringLiteral("rgba(255,255,255,55)"));
    styleActionBtn(authorizeStravaBtn, QStringLiteral("#FC4C02"), QStringLiteral("#ff6422"), QStringLiteral("#ffffff"), QStringLiteral("#ff7e47"));
    styleActionBtn(cancelStravaAuthBtn, QStringLiteral("rgba(255,255,255,14)"), QStringLiteral("rgba(255,255,255,24)"), QStringLiteral("#dce5f2"), QStringLiteral("rgba(255,255,255,40)"));
    cancelStravaAuthBtn->hide();
    stravaBtnRow->addWidget(authorizeStravaBtn);
    stravaBtnRow->addWidget(connectStravaBtn);
    stravaBtnRow->addWidget(cancelStravaAuthBtn);
    stravaBtnRow->addStretch(1);

    stravaAuthLayout->addWidget(stravaClientIdEdit);
    stravaAuthLayout->addLayout(stravaSecretRow);
    stravaAuthLayout->addLayout(stravaTokenRow);
    stravaAuthLayout->addLayout(stravaBtnRow);

    // Strava Page 1: Connected Summary
    auto *stravaConnectedPage = new QWidget(stravaAccountStack);
    stravaConnectedPage->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *stravaConnectedLayout = new QVBoxLayout(stravaConnectedPage);
    stravaConnectedLayout->setContentsMargins(0, 0, 0, stackBottomPad);
    stravaConnectedLayout->setSpacing(10);

    auto *stravaSummaryCard = new QFrame(stravaConnectedPage);
    stravaSummaryCard->setObjectName(QStringLiteral("insetCard"));
    stravaSummaryCard->setStyleSheet(insetCss);
    auto *stravaSummaryLayout = new QVBoxLayout(stravaSummaryCard);
    stravaSummaryLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    stravaSummaryLayout->setSpacing(7);

    auto *stravaAccountNameLbl = new QLabel(stravaSummaryCard);
    stravaAccountNameLbl->setWordWrap(true);
    stravaAccountNameLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    auto *stravaAccountMetaLbl = new QLabel(stravaSummaryCard);
    stravaAccountMetaLbl->setWordWrap(true);
    stravaAccountMetaLbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#b8c5d6;background:transparent;border:0;").arg(bodyPx));
    auto *stravaTokenMetaLbl = new QLabel(stravaSummaryCard);
    stravaTokenMetaLbl->setWordWrap(true);
    stravaTokenMetaLbl->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#9ea9ba;background:transparent;border:0;").arg(smallPx));
    stravaSummaryLayout->addWidget(stravaAccountNameLbl);
    stravaSummaryLayout->addWidget(stravaAccountMetaLbl);
    stravaSummaryLayout->addWidget(stravaTokenMetaLbl);

    auto *stravaConnectedBtnsRow = new QHBoxLayout();
    stravaConnectedBtnsRow->setSpacing(10);
    auto *testStravaBtn = new QPushButton(QStringLiteral("Test Connection"), stravaConnectedPage);
    auto *disconnectStravaBtn = new QPushButton(QStringLiteral("Disconnect"), stravaConnectedPage);
    styleActionBtn(testStravaBtn, QStringLiteral("#FC4C02"), QStringLiteral("#ff6422"), QStringLiteral("#ffffff"), QStringLiteral("#ff7e47"));
    styleActionBtn(disconnectStravaBtn, QStringLiteral("rgba(255,100,124,28)"), QStringLiteral("rgba(255,100,124,52)"), QStringLiteral("#ff8a9c"), QStringLiteral("rgba(255,100,124,140)"));
    const int stravaConnBtnPadH = btnHeight + qMax(10, qRound(m.screenH * 0.012));
    testStravaBtn->setMinimumHeight(stravaConnBtnPadH);
    disconnectStravaBtn->setMinimumHeight(stravaConnBtnPadH);
    testStravaBtn->setStyleSheet(testStravaBtn->styleSheet() + QStringLiteral("QPushButton{%1}").arg(symBtnPad));
    disconnectStravaBtn->setStyleSheet(disconnectStravaBtn->styleSheet() + QStringLiteral("QPushButton{%1}").arg(symBtnPad));
    stravaConnectedBtnsRow->addWidget(testStravaBtn);
    stravaConnectedBtnsRow->addWidget(disconnectStravaBtn);

    stravaConnectedLayout->addWidget(stravaSummaryCard);
    stravaConnectedLayout->addLayout(stravaConnectedBtnsRow);

    stravaAccountStack->addWidget(stravaAuthPage);
    stravaAccountStack->addWidget(stravaConnectedPage);
    stravaBodyLayout->addWidget(stravaAccountStack);

    // Strava upload preferences (mirroring Garmin)
    ToggleSwitch *stravaAutoUploadToggle = nullptr;
    ToggleSwitch *stravaPrivateToggle = nullptr;
    stravaBodyLayout->addWidget(makeToggleRow(
        stravaBodyHost,
        QStringLiteral("Automatically upload to Strava once activity completes"),
        QStringLiteral("Uploads recorded .FIT rides automatically to Strava after saving locally."),
        m_stravaSync.autoUpload(),
        &stravaAutoUploadToggle));
    stravaBodyLayout->addWidget(makeToggleRow(
        stravaBodyHost,
        QStringLiteral("Private"),
        QStringLiteral("Upload Strava activities with Only Me (Private) visibility."),
        m_stravaSync.uploadPrivate(),
        &stravaPrivateToggle));

    // Strava Legal notice card
    auto *stravaLegalCard = new QFrame(stravaBodyHost);
    stravaLegalCard->setObjectName(QStringLiteral("insetCard"));
    stravaLegalCard->setStyleSheet(insetCss);
    auto *stravaLegalLayout = new QVBoxLayout(stravaLegalCard);
    stravaLegalLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    stravaLegalLayout->setSpacing(9);

    auto *stravaLegalCheck = new QCheckBox(
        QStringLiteral("I understand and accept the Strava API upload & data notice"),
        stravaLegalCard);
    stravaLegalCheck->setChecked(m_stravaSync.legalAcceptedAt() > 0);
    stravaLegalCheck->setCursor(Qt::PointingHandCursor);
    stravaLegalCheck->setFocusPolicy(Qt::StrongFocus);
    stravaLegalCheck->setStyleSheet(checkCss);

    auto *stravaLegalSummary = new QLabel(stravaLegalCard);
    setSpacedLabelText(
        stravaLegalSummary,
        QStringLiteral("Strava API v3 integration: uploads send .FIT ride telemetry over HTTPS using your own Strava API app credentials, governed by Strava's Terms of Service and API Agreement. Kinetiqo Trainer is independent and not affiliated with Strava, Inc."),
        122);
    stravaLegalSummary->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#9ea9ba;background:transparent;border:0;").arg(smallPx));

    auto *viewStravaTermsBtn = new QPushButton(QStringLiteral("View full legal terms"), stravaLegalCard);
    styleActionBtn(viewStravaTermsBtn, QStringLiteral("rgba(255,255,255,12)"), QStringLiteral("rgba(255,255,255,24)"), QStringLiteral("#ffa278"), QStringLiteral("rgba(252,76,2,110)"));
    viewStravaTermsBtn->setFixedHeight(qMax(30, btnHeight - 8));
    viewStravaTermsBtn->setFocusPolicy(Qt::StrongFocus);

    stravaLegalLayout->addWidget(stravaLegalCheck);
    stravaLegalLayout->addWidget(stravaLegalSummary);
    stravaLegalLayout->addWidget(viewStravaTermsBtn, 0, Qt::AlignLeft);
    stravaBodyLayout->addWidget(stravaLegalCard);
    stravaBodyLayout->addStretch(1);

    stravaScroll->setWidget(stravaBodyHost);
    stravaOuter->addWidget(stravaScroll, 1);

    // ---------------- Tab 3: Intervals.icu Integration ----------------
    auto *intervalsCard = new QFrame(providerTabs);
    intervalsCard->setAttribute(Qt::WA_TranslucentBackground);
    intervalsCard->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
    auto *intervalsOuter = new QVBoxLayout(intervalsCard);
    intervalsOuter->setContentsMargins(0, 0, 0, 0);
    intervalsOuter->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    QLabel *intervalsConnPill = nullptr;
    intervalsOuter->addLayout(makeProviderHeader(intervalsCard, QStringLiteral(":/icons/intervals_logo.png"),
                                                 QStringLiteral("INTERVALS.ICU"), &intervalsConnPill));

    auto *intervalsScroll = new QScrollArea(intervalsCard);
    intervalsScroll->setWidgetResizable(true);
    intervalsScroll->setFrameShape(QFrame::NoFrame);
    intervalsScroll->setAttribute(Qt::WA_TranslucentBackground);
    intervalsScroll->viewport()->setAutoFillBackground(false);
    intervalsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    intervalsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *intervalsBodyHost = new QWidget(intervalsScroll);
    intervalsBodyHost->setAttribute(Qt::WA_TranslucentBackground);
    intervalsBodyHost->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *intervalsBodyLayout = new QVBoxLayout(intervalsBodyHost);
    intervalsBodyLayout->setContentsMargins(0, 0, 4, 0);
    intervalsBodyLayout->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    auto *intervalsAccountStack = new QStackedWidget(intervalsBodyHost);
    intervalsAccountStack->setStyleSheet(QStringLiteral("background:transparent;"));

    // Intervals.icu Page 0: API Key setup
    auto *intervalsAuthPage = new QWidget(intervalsAccountStack);
    intervalsAuthPage->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *intervalsAuthCard = new QFrame(intervalsAuthPage);
    intervalsAuthCard->setObjectName(QStringLiteral("insetCard"));
    intervalsAuthCard->setStyleSheet(insetCss);
    auto *intervalsAuthLayout = new QVBoxLayout(intervalsAuthCard);
    intervalsAuthLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    intervalsAuthLayout->setSpacing(qMax(9, qRound(m.screenH * 0.010)));

    auto *intervalsAuthTitle = new QLabel(QStringLiteral("Intervals.icu API Key"), intervalsAuthCard);
    intervalsAuthTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(labelPx));
    auto *intervalsAuthHint = new QLabel(
        QStringLiteral("Find your API Key in Intervals.icu -> Settings -> Developer Settings. Kinetiqo uses HTTP Basic auth (API_KEY) over HTTPS."),
        intervalsAuthCard);
    intervalsAuthHint->setWordWrap(true);
    intervalsAuthHint->setStyleSheet(QString("font-size:%1px;color:#b8c5d6;background:transparent;border:0;").arg(smallPx));

    QLineEdit *intervalsApiKeyEdit = nullptr;
    auto *intervalsApiKeyRow = makeSecretInputRow(intervalsAuthCard, QStringLiteral("Paste your Intervals.icu API Key"),
                                                  QString(), intervalsLineEditCss, &intervalsApiKeyEdit);
    auto *intervalsAthleteIdEdit = new QLineEdit(m_intervalsSync.athleteId(), intervalsAuthCard);
    intervalsAthleteIdEdit->setPlaceholderText(QStringLiteral("Athlete ID (optional — leave blank for auto-detect)"));
    intervalsAthleteIdEdit->setFixedHeight(inputHeight);
    intervalsAthleteIdEdit->setStyleSheet(intervalsLineEditCss);

    auto *connectIntervalsBtn = new QPushButton(QStringLiteral("Connect Intervals.icu"), intervalsAuthCard);
    styleActionBtn(connectIntervalsBtn, QStringLiteral("#28B899"), QStringLiteral("#3ed3b2"),
                   QStringLiteral("#081614"), QStringLiteral("#28B899"));

    intervalsAuthLayout->addWidget(intervalsAuthTitle);
    intervalsAuthLayout->addWidget(intervalsAuthHint);
    intervalsAuthLayout->addLayout(intervalsApiKeyRow);
    intervalsAuthLayout->addWidget(intervalsAthleteIdEdit);
    intervalsAuthLayout->addWidget(connectIntervalsBtn);
    auto *intervalsAuthPageLayout = new QVBoxLayout(intervalsAuthPage);
    intervalsAuthPageLayout->setContentsMargins(0, 0, 0, 0);
    intervalsAuthPageLayout->addWidget(intervalsAuthCard);
    intervalsAccountStack->addWidget(intervalsAuthPage);

    // Intervals.icu Page 1: Connected Session
    auto *intervalsSessionPage = new QWidget(intervalsAccountStack);
    intervalsSessionPage->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *intervalsSessionCard = new QFrame(intervalsSessionPage);
    intervalsSessionCard->setObjectName(QStringLiteral("insetCard"));
    intervalsSessionCard->setStyleSheet(insetCss);
    auto *intervalsSessionLayout = new QVBoxLayout(intervalsSessionCard);
    intervalsSessionLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    intervalsSessionLayout->setSpacing(qMax(10, qRound(m.screenH * 0.012)));

    auto *intervalsAccountNameLbl = new QLabel(intervalsSessionCard);
    intervalsAccountNameLbl->setWordWrap(true);
    intervalsAccountNameLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    auto *intervalsAccountMetaLbl = new QLabel(intervalsSessionCard);
    intervalsAccountMetaLbl->setWordWrap(true);
    intervalsAccountMetaLbl->setStyleSheet(QString("font-size:%1px;color:#b8c5d6;background:transparent;border:0;").arg(bodyPx));
    auto *intervalsTokenMetaLbl = new QLabel(QStringLiteral("API Key stored encrypted with AES-256-GCM"), intervalsSessionCard);
    intervalsTokenMetaLbl->setWordWrap(true);
    intervalsTokenMetaLbl->setStyleSheet(QString("font-size:%1px;color:#8ee8d4;background:transparent;border:0;").arg(smallPx));

    auto *intervalsSessionBtnRow = new QHBoxLayout();
    intervalsSessionBtnRow->setSpacing(12);
    auto *testIntervalsBtn = new QPushButton(QStringLiteral("Test"), intervalsSessionCard);
    styleActionBtn(testIntervalsBtn, QStringLiteral("rgba(40,184,153,36)"), QStringLiteral("rgba(40,184,153,64)"),
                   QStringLiteral("#ffffff"), QStringLiteral("rgba(40,184,153,150)"));
    auto *disconnectIntervalsBtn = new QPushButton(QStringLiteral("Disconnect"), intervalsSessionCard);
    styleActionBtn(disconnectIntervalsBtn, QStringLiteral("rgba(255,100,124,28)"), QStringLiteral("rgba(255,100,124,52)"),
                   QStringLiteral("#ff9aa9"), QStringLiteral("rgba(255,100,124,120)"));
    intervalsSessionBtnRow->addWidget(testIntervalsBtn);
    intervalsSessionBtnRow->addWidget(disconnectIntervalsBtn);
    intervalsSessionBtnRow->addStretch(1);

    intervalsSessionLayout->addWidget(intervalsAccountNameLbl);
    intervalsSessionLayout->addWidget(intervalsAccountMetaLbl);
    intervalsSessionLayout->addWidget(intervalsTokenMetaLbl);
    intervalsSessionLayout->addLayout(intervalsSessionBtnRow);
    auto *intervalsSessionPageLayout = new QVBoxLayout(intervalsSessionPage);
    intervalsSessionPageLayout->setContentsMargins(0, 0, 0, 0);
    intervalsSessionPageLayout->addWidget(intervalsSessionCard);
    intervalsAccountStack->addWidget(intervalsSessionPage);
    intervalsBodyLayout->addWidget(intervalsAccountStack);

    // Intervals.icu Sync Preferences
    auto *intervalsPrefsCard = new QFrame(intervalsBodyHost);
    intervalsPrefsCard->setObjectName(QStringLiteral("insetCard"));
    intervalsPrefsCard->setStyleSheet(insetCss);
    auto *intervalsPrefsLayout = new QVBoxLayout(intervalsPrefsCard);
    intervalsPrefsLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    intervalsPrefsLayout->setSpacing(qMax(10, qRound(m.screenH * 0.012)));
    auto *intervalsPrefsTitle = new QLabel(QStringLiteral("Sync Preferences"), intervalsPrefsCard);
    intervalsPrefsTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(labelPx));
    intervalsPrefsLayout->addWidget(intervalsPrefsTitle);

    ToggleSwitch *intervalsAutoUploadToggle = nullptr;
    intervalsPrefsLayout->addWidget(makeToggleRow(
        intervalsPrefsCard,
        QStringLiteral("Automatically upload to Intervals.icu once activity completes"),
        QStringLiteral("Queue and upload finished rides automatically in the background."),
        m_intervalsSync.autoUpload(),
        &intervalsAutoUploadToggle));
    intervalsBodyLayout->addWidget(intervalsPrefsCard);

    // Intervals.icu Legal / Data Notice
    auto *intervalsLegalCard = new QFrame(intervalsBodyHost);
    intervalsLegalCard->setObjectName(QStringLiteral("insetCard"));
    intervalsLegalCard->setStyleSheet(insetCss);
    auto *intervalsLegalLayout = new QVBoxLayout(intervalsLegalCard);
    intervalsLegalLayout->setContentsMargins(boxPadX, boxPadY, boxPadX, boxPadY);
    intervalsLegalLayout->setSpacing(qMax(8, qRound(m.screenH * 0.010)));

    auto *intervalsLegalCheck = new QCheckBox(QStringLiteral("I understand and accept the Intervals.icu API data notice"), intervalsLegalCard);
    intervalsLegalCheck->setChecked(m_intervalsSync.legalAcceptedAt() > 0);
    intervalsLegalCheck->setFocusPolicy(Qt::StrongFocus);
    intervalsLegalCheck->setStyleSheet(checkCss);

    auto *intervalsLegalSummary = new QLabel(
        QStringLiteral("Uses your personal Intervals.icu API Key over HTTPS to upload .FIT activities to intervals.icu. Local copies remain in your SQLite library."),
        intervalsLegalCard);
    intervalsLegalSummary->setWordWrap(true);
    intervalsLegalSummary->setStyleSheet(QString("font-size:%1px;color:#b8c5d6;background:transparent;border:0;").arg(smallPx));

    auto *viewIntervalsTermsBtn = new QPushButton(QStringLiteral("View full legal terms"), intervalsLegalCard);
    styleActionBtn(viewIntervalsTermsBtn, QStringLiteral("rgba(255,255,255,12)"), QStringLiteral("rgba(255,255,255,24)"),
                   QStringLiteral("#8ee8d4"), QStringLiteral("rgba(40,184,153,130)"));
    viewIntervalsTermsBtn->setFixedHeight(qMax(30, btnHeight - 8));
    viewIntervalsTermsBtn->setFocusPolicy(Qt::StrongFocus);

    intervalsLegalLayout->addWidget(intervalsLegalCheck);
    intervalsLegalLayout->addWidget(intervalsLegalSummary);
    intervalsLegalLayout->addWidget(viewIntervalsTermsBtn, 0, Qt::AlignLeft);
    intervalsBodyLayout->addWidget(intervalsLegalCard);
    intervalsBodyLayout->addStretch(1);

    intervalsScroll->setWidget(intervalsBodyHost);
    intervalsOuter->addWidget(intervalsScroll, 1);

    providerTabs->addTab(stravaCard, QIcon(QStringLiteral(":/icons/strava_logo.png")), QStringLiteral("Strava"));
    providerTabs->addTab(garminCard, QIcon(QStringLiteral(":/icons/garmin_logo.png")), QStringLiteral("Garmin"));
    providerTabs->addTab(intervalsCard, QIcon(QStringLiteral(":/icons/intervals_logo.png")), QStringLiteral("Intervals.icu"));
    page.middleLayout()->addWidget(tabsHost, 0, Qt::AlignHCenter);
    page.middleLayout()->addStretch(1);

    // Bottom bar: live status text on the left, Refresh + Help on the right.
    auto *statusLabel = new QLabel(page.bottomZone());
    statusLabel->setWordWrap(true);
    statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(statusFontPx));
    auto *refreshBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_reload.png"), m.buttonIconSize, QStringLiteral("Verify / refresh connected sessions"), page.bottomZone());
    auto *helpBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_question.png"), m.buttonIconSize, QStringLiteral("Garmin Connect & Strava integration guide"), page.bottomZone());
    page.bottomBar()->setSpacing(18);
    page.bottomBar()->addWidget(statusLabel, 1);
    page.bottomBar()->addWidget(refreshBtn);
    page.bottomBar()->addWidget(helpBtn);

    auto setBottomStatus = [&](const QString &msg, bool isError, bool isSuccess = false) {
        const QString color = isError ? QStringLiteral("#ff647c")
            : (isSuccess ? QStringLiteral("#69ff94") : QStringLiteral("#dce5f2"));
        setSpacedLabelText(statusLabel, msg, 118);
        statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:%2;color:%3;background:transparent;")
                                       .arg(statusFontPx)
                                       .arg(isError ? 700 : 500)
                                       .arg(color));
    };

    auto syncGarminUiState = [&] {
        const auto st = m_garminSync.authState();
        const bool busy = m_garminSync.isBusy();
        const bool connected = (st == GarminSyncService::AuthState::Connected);

        QString pillText = QStringLiteral("Not connected");
        QString pillColor = QStringLiteral("#9ea9ba");
        QString pillBg = QStringLiteral("rgba(158,169,186,26)");
        QString pillBorder = QStringLiteral("rgba(158,169,186,85)");
        switch (st) {
        case GarminSyncService::AuthState::SigningIn:
            pillText = QStringLiteral("Signing in…");
            pillColor = QStringLiteral("#65d8ff");
            pillBg = QStringLiteral("rgba(101,216,255,28)");
            pillBorder = QStringLiteral("rgba(101,216,255,120)");
            break;
        case GarminSyncService::AuthState::MfaRequired:
            pillText = QStringLiteral("MFA required");
            pillColor = QStringLiteral("#f5bd4f");
            pillBg = QStringLiteral("rgba(245,189,79,28)");
            pillBorder = QStringLiteral("rgba(245,189,79,130)");
            break;
        case GarminSyncService::AuthState::Connected:
            pillText = QStringLiteral("Connected");
            pillColor = QStringLiteral("#69ff94");
            pillBg = QStringLiteral("rgba(105,255,148,26)");
            pillBorder = QStringLiteral("rgba(105,255,148,125)");
            break;
        case GarminSyncService::AuthState::ReauthRequired:
            pillText = QStringLiteral("Re-auth required");
            pillColor = QStringLiteral("#ff647c");
            pillBg = QStringLiteral("rgba(255,100,124,28)");
            pillBorder = QStringLiteral("rgba(255,100,124,130)");
            break;
        case GarminSyncService::AuthState::Error:
            pillText = QStringLiteral("Error");
            pillColor = QStringLiteral("#ff647c");
            pillBg = QStringLiteral("rgba(255,100,124,28)");
            pillBorder = QStringLiteral("rgba(255,100,124,130)");
            break;
        case GarminSyncService::AuthState::Disconnected:
            break;
        }
        setConnPill(connPill, pillText, pillColor, pillBg, pillBorder);

        if (connected) {
            accountStack->setCurrentIndex(1);
            const QString dName = m_garminSync.displayName();
            setSpacedLabelText(accountNameLbl, dName.isEmpty()
                ? QStringLiteral("Garmin Connect session active")
                : QStringLiteral("Connected as %1").arg(dName), 118);
            QStringList metaParts;
            if (!m_garminSync.userId().isEmpty()) metaParts << QStringLiteral("Profile ID: %1").arg(m_garminSync.userId());
            metaParts << QStringLiteral("Region: %1").arg(m_garminSync.domain());
            setSpacedLabelText(accountMetaLbl, metaParts.join(QStringLiteral("  ·  ")), 118);

            const qint64 exp = m_garminSync.tokenExpiresAt();
            if (m_garminSync.hasRefreshCredentials()) {
                const QString expText = exp > 0
                    ? QDateTime::fromSecsSinceEpoch(exp).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                    : QStringLiteral("auto-refresh ready");
                setSpacedLabelText(tokenMetaLbl, QStringLiteral("OAuth1 + OAuth2 tokens stored (bearer valid until %1)").arg(expText), 118);
            } else {
                setSpacedLabelText(tokenMetaLbl, exp > 0
                    ? QStringLiteral("OAuth2 bearer token stored (expires %1)").arg(QDateTime::fromSecsSinceEpoch(exp).toString(QStringLiteral("yyyy-MM-dd HH:mm")))
                    : QStringLiteral("OAuth2 bearer token stored"), 118);
            }
        } else {
            accountStack->setCurrentIndex(0);
            mfaBox->setVisible(st == GarminSyncService::AuthState::MfaRequired);
        }
        syncStackPagePolicies(accountStack);

        connectGarminBtn->setEnabled(!busy);
        verifyMfaBtn->setEnabled(!busy);
        testConnBtn->setEnabled(!busy);
        disconnectBtn->setEnabled(!busy);
    };

    auto syncStravaUiState = [&] {
        const auto st = m_stravaSync.authState();
        const bool busy = m_stravaSync.isBusy();
        const bool connected = (st == StravaSyncService::AuthState::Connected);
        const bool awaitingBrowser = (st == StravaSyncService::AuthState::AwaitingBrowserOAuth);

        QString pillText = QStringLiteral("Not connected");
        QString pillColor = QStringLiteral("#9ea9ba");
        QString pillBg = QStringLiteral("rgba(158,169,186,26)");
        QString pillBorder = QStringLiteral("rgba(158,169,186,85)");
        switch (st) {
        case StravaSyncService::AuthState::SigningIn:
            pillText = QStringLiteral("Connecting…");
            pillColor = QStringLiteral("#65d8ff");
            pillBg = QStringLiteral("rgba(101,216,255,28)");
            pillBorder = QStringLiteral("rgba(101,216,255,120)");
            break;
        case StravaSyncService::AuthState::AwaitingBrowserOAuth:
            pillText = QStringLiteral("Authorizing…");
            pillColor = QStringLiteral("#f5bd4f");
            pillBg = QStringLiteral("rgba(245,189,79,28)");
            pillBorder = QStringLiteral("rgba(245,189,79,130)");
            break;
        case StravaSyncService::AuthState::Connected:
            pillText = QStringLiteral("Connected");
            pillColor = QStringLiteral("#69ff94");
            pillBg = QStringLiteral("rgba(105,255,148,26)");
            pillBorder = QStringLiteral("rgba(105,255,148,125)");
            break;
        case StravaSyncService::AuthState::ReauthRequired:
            pillText = QStringLiteral("Re-auth required");
            pillColor = QStringLiteral("#ff647c");
            pillBg = QStringLiteral("rgba(255,100,124,28)");
            pillBorder = QStringLiteral("rgba(255,100,124,130)");
            break;
        case StravaSyncService::AuthState::Error:
            pillText = QStringLiteral("Error");
            pillColor = QStringLiteral("#ff647c");
            pillBg = QStringLiteral("rgba(255,100,124,28)");
            pillBorder = QStringLiteral("rgba(255,100,124,130)");
            break;
        case StravaSyncService::AuthState::Disconnected:
            break;
        }
        setConnPill(stravaConnPill, pillText, pillColor, pillBg, pillBorder);

        if (connected) {
            stravaAccountStack->setCurrentIndex(1);
            const QString dName = m_stravaSync.displayName();
            setSpacedLabelText(stravaAccountNameLbl, dName.isEmpty()
                ? QStringLiteral("Strava session active")
                : QStringLiteral("Connected as %1").arg(dName), 118);
            QStringList metaParts;
            if (!m_stravaSync.athleteId().isEmpty()) metaParts << QStringLiteral("Athlete ID: %1").arg(m_stravaSync.athleteId());
            if (!m_stravaSync.clientId().isEmpty()) metaParts << QStringLiteral("Client ID: %1").arg(m_stravaSync.clientId());
            setSpacedLabelText(stravaAccountMetaLbl, metaParts.join(QStringLiteral("  ·  ")), 118);

            const qint64 exp = m_stravaSync.tokenExpiresAt();
            if (m_stravaSync.hasRefreshCredentials()) {
                const QString expText = exp > 0
                    ? QDateTime::fromSecsSinceEpoch(exp).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                    : QStringLiteral("auto-refresh ready");
                setSpacedLabelText(stravaTokenMetaLbl, QStringLiteral("OAuth2 refresh + access token stored (access valid until %1)").arg(expText), 118);
            } else {
                setSpacedLabelText(stravaTokenMetaLbl, QStringLiteral("OAuth2 token stored"), 118);
            }
        } else {
            stravaAccountStack->setCurrentIndex(0);
            cancelStravaAuthBtn->setVisible(awaitingBrowser);
        }
        syncStackPagePolicies(stravaAccountStack);

        connectStravaBtn->setEnabled(!busy);
        authorizeStravaBtn->setEnabled(!busy);
        cancelStravaAuthBtn->setEnabled(awaitingBrowser);
        testStravaBtn->setEnabled(!busy);
        disconnectStravaBtn->setEnabled(!busy);
        refreshBtn->setEnabled(!m_garminSync.isBusy() && !m_stravaSync.isBusy() && !m_intervalsSync.isBusy());
    };

    auto syncIntervalsUiState = [&] {
        const auto st = m_intervalsSync.authState();
        const bool busy = m_intervalsSync.isBusy();
        const bool connected = (st == IntervalsIcuSyncService::AuthState::Connected);

        QString pillText = QStringLiteral("Not connected");
        QString pillColor = QStringLiteral("#9ea9ba");
        QString pillBg = QStringLiteral("rgba(158,169,186,26)");
        QString pillBorder = QStringLiteral("rgba(158,169,186,85)");
        switch (st) {
        case IntervalsIcuSyncService::AuthState::SigningIn:
            pillText = QStringLiteral("Verifying…");
            pillColor = QStringLiteral("#65d8ff");
            pillBg = QStringLiteral("rgba(101,216,255,28)");
            pillBorder = QStringLiteral("rgba(101,216,255,120)");
            break;
        case IntervalsIcuSyncService::AuthState::Connected:
            pillText = QStringLiteral("Connected");
            pillColor = QStringLiteral("#69ff94");
            pillBg = QStringLiteral("rgba(105,255,148,26)");
            pillBorder = QStringLiteral("rgba(105,255,148,125)");
            break;
        case IntervalsIcuSyncService::AuthState::ReauthRequired:
            pillText = QStringLiteral("Re-auth required");
            pillColor = QStringLiteral("#ff647c");
            pillBg = QStringLiteral("rgba(255,100,124,28)");
            pillBorder = QStringLiteral("rgba(255,100,124,130)");
            break;
        case IntervalsIcuSyncService::AuthState::Error:
            pillText = QStringLiteral("Error");
            pillColor = QStringLiteral("#ff647c");
            pillBg = QStringLiteral("rgba(255,100,124,28)");
            pillBorder = QStringLiteral("rgba(255,100,124,130)");
            break;
        case IntervalsIcuSyncService::AuthState::Disconnected:
            break;
        }
        setConnPill(intervalsConnPill, pillText, pillColor, pillBg, pillBorder);

        if (connected) {
            intervalsAccountStack->setCurrentIndex(1);
            const QString dName = m_intervalsSync.displayName();
            setSpacedLabelText(intervalsAccountNameLbl, dName.isEmpty()
                ? QStringLiteral("Intervals.icu session active")
                : QStringLiteral("Connected as %1").arg(dName), 118);
            const QString aId = m_intervalsSync.athleteId();
            setSpacedLabelText(intervalsAccountMetaLbl, aId.isEmpty()
                ? QStringLiteral("Authenticated via Intervals.icu API Key")
                : QStringLiteral("Athlete ID: %1").arg(aId), 118);
        } else {
            intervalsAccountStack->setCurrentIndex(0);
        }
        syncStackPagePolicies(intervalsAccountStack);

        connectIntervalsBtn->setEnabled(!busy);
        testIntervalsBtn->setEnabled(!busy);
        disconnectIntervalsBtn->setEnabled(!busy);
        refreshBtn->setEnabled(!m_garminSync.isBusy() && !m_stravaSync.isBusy() && !m_intervalsSync.isBusy());
    };

    auto saveGarminPreferencesNow = [&] {
        const qint64 legalTs = legalCheck->isChecked()
            ? (m_garminSync.legalAcceptedAt() > 0 ? m_garminSync.legalAcceptedAt() : QDateTime::currentSecsSinceEpoch())
            : 0;
        QString err;
        if (!m_garminSync.setPreferences(autoUploadToggle->isChecked(), privateToggle->isChecked(), legalTs, &err)) {
            showAppError(&page, QStringLiteral("Database error"), err);
        }
    };

    auto saveStravaPreferencesNow = [&] {
        const qint64 legalTs = stravaLegalCheck->isChecked()
            ? (m_stravaSync.legalAcceptedAt() > 0 ? m_stravaSync.legalAcceptedAt() : QDateTime::currentSecsSinceEpoch())
            : 0;
        QString err;
        if (!m_stravaSync.setPreferences(stravaAutoUploadToggle->isChecked(), stravaPrivateToggle->isChecked(), legalTs, &err)) {
            showAppError(&page, QStringLiteral("Database error"), err);
        }
    };

    auto saveIntervalsPreferencesNow = [&] {
        const qint64 legalTs = intervalsLegalCheck->isChecked()
            ? (m_intervalsSync.legalAcceptedAt() > 0 ? m_intervalsSync.legalAcceptedAt() : QDateTime::currentSecsSinceEpoch())
            : 0;
        QString err;
        if (!m_intervalsSync.setPreferences(intervalsAutoUploadToggle->isChecked(), false, legalTs, &err)) {
            showAppError(&page, QStringLiteral("Database error"), err);
        }
    };

    connect(autoUploadToggle, &QPushButton::toggled, &page, [&](bool) { saveGarminPreferencesNow(); });
    connect(privateToggle, &QPushButton::toggled, &page, [&](bool) { saveGarminPreferencesNow(); });
    connect(legalCheck, &QCheckBox::toggled, &page, [&](bool checked) {
        saveGarminPreferencesNow();
        if (checked) {
            setBottomStatus(QStringLiteral("Garmin terms accepted. Enter your Garmin Connect credentials to sign in."), false, true);
        }
    });

    connect(stravaAutoUploadToggle, &QPushButton::toggled, &page, [&](bool) { saveStravaPreferencesNow(); });
    connect(stravaPrivateToggle, &QPushButton::toggled, &page, [&](bool) { saveStravaPreferencesNow(); });
    connect(stravaLegalCheck, &QCheckBox::toggled, &page, [&](bool checked) {
        saveStravaPreferencesNow();
        if (checked) {
            setBottomStatus(QStringLiteral("Strava terms accepted. Enter your Client ID, Client Secret, and Refresh Token or authorize in browser."), false, true);
        }
    });

    connect(intervalsAutoUploadToggle, &QPushButton::toggled, &page, [&](bool) { saveIntervalsPreferencesNow(); });
    connect(intervalsLegalCheck, &QCheckBox::toggled, &page, [&](bool checked) {
        saveIntervalsPreferencesNow();
        if (checked) {
            setBottomStatus(QStringLiteral("Intervals.icu terms accepted. Paste your API Key to connect."), false, true);
        }
    });

    auto triggerSsoLogin = [&] {
        if (!legalCheck->isChecked()) {
            setBottomStatus(QStringLiteral("Accept the Garmin Connect upload & data notice before connecting."), true);
            return;
        }
        m_garminSync.setDomain(domainCombo->currentData().toString());
        m_garminSync.beginLogin(emailEdit->text(), passwordEdit->text());
    };
    connect(connectGarminBtn, &QPushButton::clicked, &page, triggerSsoLogin);
    connect(passwordEdit, &QLineEdit::returnPressed, &page, triggerSsoLogin);

    auto triggerMfaSubmit = [&] {
        m_garminSync.submitMfa(mfaCodeEdit->text());
    };
    connect(verifyMfaBtn, &QPushButton::clicked, &page, triggerMfaSubmit);
    connect(mfaCodeEdit, &QLineEdit::returnPressed, &page, triggerMfaSubmit);

    connect(testConnBtn, &QPushButton::clicked, &page, [&] {
        m_garminSync.testConnection();
    });

    connect(disconnectBtn, &QPushButton::clicked, &page, [&] {
        if (!showAppConfirm(&page, QStringLiteral("Disconnect your Garmin Connect account? Saved local activities will remain on this device."))) {
            return;
        }
        passwordEdit->clear();
        mfaCodeEdit->clear();
        m_garminSync.disconnectAccount();
    });

    auto triggerStravaTokenConnect = [&] {
        if (!stravaLegalCheck->isChecked()) {
            setBottomStatus(QStringLiteral("Accept the Strava API upload & data notice before connecting."), true);
            return;
        }
        m_stravaSync.connectWithTokens(stravaClientIdEdit->text(), stravaClientSecretEdit->text(), stravaRefreshTokenEdit->text());
    };
    connect(connectStravaBtn, &QPushButton::clicked, &page, triggerStravaTokenConnect);
    connect(stravaRefreshTokenEdit, &QLineEdit::returnPressed, &page, triggerStravaTokenConnect);

    connect(authorizeStravaBtn, &QPushButton::clicked, &page, [&] {
        if (!stravaLegalCheck->isChecked()) {
            setBottomStatus(QStringLiteral("Accept the Strava API upload & data notice before authorizing."), true);
            return;
        }
        m_stravaSync.beginBrowserOAuth(stravaClientIdEdit->text(), stravaClientSecretEdit->text());
    });
    connect(cancelStravaAuthBtn, &QPushButton::clicked, &page, [&] {
        m_stravaSync.cancelBrowserOAuth();
    });
    connect(testStravaBtn, &QPushButton::clicked, &page, [&] {
        m_stravaSync.testConnection();
    });
    connect(disconnectStravaBtn, &QPushButton::clicked, &page, [&] {
        if (!showAppConfirm(&page, QStringLiteral("Disconnect your Strava account? Saved local activities will remain on this device."))) {
            return;
        }
        stravaClientSecretEdit->clear();
        stravaRefreshTokenEdit->clear();
        m_stravaSync.disconnectAccount();
    });

    auto triggerIntervalsConnect = [&] {
        if (!intervalsLegalCheck->isChecked()) {
            setBottomStatus(QStringLiteral("Accept the Intervals.icu API data notice before connecting."), true);
            return;
        }
        m_intervalsSync.connectWithApiKey(intervalsApiKeyEdit->text(), intervalsAthleteIdEdit->text());
    };
    connect(connectIntervalsBtn, &QPushButton::clicked, &page, triggerIntervalsConnect);
    connect(intervalsApiKeyEdit, &QLineEdit::returnPressed, &page, triggerIntervalsConnect);
    connect(testIntervalsBtn, &QPushButton::clicked, &page, [&] {
        m_intervalsSync.testConnection();
    });
    connect(disconnectIntervalsBtn, &QPushButton::clicked, &page, [&] {
        if (!showAppConfirm(&page, QStringLiteral("Disconnect your Intervals.icu account? Saved local activities will remain on this device."))) {
            return;
        }
        intervalsApiKeyEdit->clear();
        m_intervalsSync.disconnectAccount();
    });

    connect(refreshBtn, &QPushButton::clicked, &page, [&] {
        bool anyChecked = false;
        if (m_garminSync.hasCredentials()) {
            anyChecked = true;
            m_garminSync.testConnection();
        }
        if (m_stravaSync.hasCredentials()) {
            anyChecked = true;
            m_stravaSync.testConnection();
        }
        if (m_intervalsSync.hasCredentials()) {
            anyChecked = true;
            m_intervalsSync.testConnection();
        }
        if (!anyChecked) {
            setBottomStatus(QStringLiteral("No Garmin Connect, Strava, or Intervals.icu session stored yet."), false);
        }
    });

    connect(viewTermsBtn, &QPushButton::clicked, &page, [&page] {
        const QList<GuideCardEntry> terms = {
            {
                QStringLiteral("#007CC3"),
                QStringLiteral("Unofficial Garmin Connect integration"),
                QStringLiteral("Kinetiqo Trainer uses an unofficial Garmin Connect client flow (SSO/MFA and private FIT import endpoint) rather than the official Garmin Partner API. Garmin may change or restrict these endpoints at any time without notice.")
            },
            {
                QStringLiteral("#69ff94"),
                QStringLiteral("Data transmitted & privacy"),
                QStringLiteral("When automatic upload is enabled or you click Upload to Garmin, Kinetiqo Trainer encodes your recorded ride as a .FIT file (power, heart rate, cadence, speed, distance, timestamps, and workout name) and transmits it over HTTPS to Garmin Connect. Uploaded activities are governed by Garmin's Privacy Policy and Terms of Use. Local copies remain stored in your Kinetiqo Trainer SQLite database, and you can disconnect at any time.")
            },
            {
                QStringLiteral("#f5bd4f"),
                QStringLiteral("Credential handling"),
                QStringLiteral("Your Garmin Connect password is never persisted to disk or logged. OAuth tokens are encrypted with AES-256-GCM before being saved in your local SQLite database. Do not share your database or paste tokens into public issues or logs.")
            },
            {
                QStringLiteral("#b8c5d6"),
                QStringLiteral("Trademarks & non-affiliation"),
                QStringLiteral("GARMIN® and the Garmin logo are registered trademarks of Garmin Ltd. or its subsidiaries. Kinetiqo Trainer is an independent application and is not affiliated with, sponsored by, or endorsed by Garmin Ltd. Training metrics are for informational fitness tracking only and are not medical advice.")
            }
        };
        showAppLegalTermsOverlay(&page, QStringLiteral("Garmin Connect Legal & Data Terms"), terms);
    });

    connect(viewStravaTermsBtn, &QPushButton::clicked, &page, [&page] {
        const QList<GuideCardEntry> terms = {
            {
                QStringLiteral("#FC4C02"),
                QStringLiteral("Strava API v3 integration & developer credentials"),
                QStringLiteral("Kinetiqo Trainer connects directly to the official Strava API v3 (strava.com/oauth/token and strava.com/api/v3/uploads) using your own Strava API Client ID, Client Secret, and OAuth2 tokens. Your use of the integration is governed by Strava's Terms of Service, Privacy Policy, and Strava API Agreement.")
            },
            {
                QStringLiteral("#69ff94"),
                QStringLiteral("Data transmitted & visibility"),
                QStringLiteral("When automatic upload is enabled or you upload manually, Kinetiqo Trainer encodes your recorded workout as a .FIT file (power, heart rate, cadence, speed, distance, timestamps, and workout name) and uploads it over HTTPS to your Strava account. When Private is enabled, Kinetiqo Trainer requests visibility=only_me during upload and verifies the resulting activity's privacy state. Local copies always stay on your device.")
            },
            {
                QStringLiteral("#f5bd4f"),
                QStringLiteral("OAuth2 token rotation & security"),
                QStringLiteral("Strava issues a new refresh token on every OAuth2 token exchange and permanently invalidates the previous one. Kinetiqo Trainer automatically persists rotated refresh tokens encrypted with AES-256-GCM in your local SQLite database. Never share your SQLite database, Client Secret, or OAuth tokens publicly.")
            },
            {
                QStringLiteral("#b8c5d6"),
                QStringLiteral("Trademarks & non-affiliation"),
                QStringLiteral("STRAVA and the Strava logo are trademarks of Strava, Inc. Kinetiqo Trainer is an independent application and is not affiliated with, sponsored by, or endorsed by Strava, Inc. Rate limits (15-minute and daily Strava API quotas) apply to your Strava developer application.")
            }
        };
        showAppLegalTermsOverlay(&page, QStringLiteral("Strava API Legal & Data Terms"), terms);
    });

    connect(viewIntervalsTermsBtn, &QPushButton::clicked, &page, [&page] {
        const QList<GuideCardEntry> terms = {
            {
                QStringLiteral("#28B899"),
                QStringLiteral("Intervals.icu API integration & personal API key"),
                QStringLiteral("Kinetiqo Trainer connects directly to the Intervals.icu REST API (intervals.icu/api/v1) using your personal API Key via HTTPS Basic authentication (username API_KEY). Your use of the integration is governed by Intervals.icu's Terms of Service and Privacy Policy.")
            },
            {
                QStringLiteral("#69ff94"),
                QStringLiteral("Data transmitted & local storage"),
                QStringLiteral("When automatic upload is enabled or you upload manually, Kinetiqo Trainer encodes your recorded workout as a .FIT file (power, heart rate, cadence, speed, distance, timestamps, and workout name) and uploads it over HTTPS to your Intervals.icu athlete calendar. Local copies always stay on your device.")
            },
            {
                QStringLiteral("#f5bd4f"),
                QStringLiteral("Credential security"),
                QStringLiteral("Your Intervals.icu API Key is encrypted with AES-256-GCM before being saved in your local SQLite database. Never share your SQLite database or API Key publicly.")
            }
        };
        showAppLegalTermsOverlay(&page, QStringLiteral("Intervals.icu API Legal & Data Terms"), terms);
    });

    connect(helpBtn, &QPushButton::clicked, &page, [&page] {
        const QList<GuideCardEntry> guide = {
            {
                QStringLiteral("#007CC3"),
                QStringLiteral("Garmin Connect — Sign In & Upload Preferences"),
                QStringLiteral("Accept the Garmin Connect data notice, enter your Garmin email and password, choose garmin.com or garmin.cn, and click Connect Garmin. Enter your MFA code if prompted. Toggle Automatically upload to Garmin once activity completes and Private directly inside the Garmin column.")
            },
            {
                QStringLiteral("#FC4C02"),
                QStringLiteral("Strava — Creating an API App & Connecting (same setup as Kinetiqo)"),
                QStringLiteral("1. Visit developers.strava.com and create/view your API Application.\n2. Set Authorization Callback Domain to localhost.\n3. Copy your Client ID and Client Secret into the Strava column.\n4. Either paste an existing Refresh Token (authorized with activity:write) and click Connect Strava, OR leave Refresh Token blank and click Authorize in Browser to complete OAuth automatically via localhost callback.\n5. Kinetiqo Trainer automatically saves and rotates Strava refresh tokens encrypted in SQLite.")
            },
            {
                QStringLiteral("#69ff94"),
                QStringLiteral("Auto-upload, Private rides & manual retries"),
                QStringLiteral("Each provider independently remembers its Auto-upload and Private switches. You can also upload, retry failed uploads, or re-upload any ride to Garmin Connect or Strava from the Activities tab or Activity result screen.")
            }
        };
        showFullscreenGuidePage(&page, QStringLiteral(":/icons/button_question.png"), QStringLiteral("Integrations Setup Guide"), guide);
    });

    connect(&m_garminSync, &GarminSyncService::authStateChanged, &page, [&] {
        if (m_garminSync.authState() == GarminSyncService::AuthState::Connected) {
            passwordEdit->clear();
            mfaCodeEdit->clear();
        }
        syncGarminUiState();
        if (m_garminSync.authState() == GarminSyncService::AuthState::MfaRequired) {
            mfaCodeEdit->setFocus();
        }
    });
    connect(&m_garminSync, &GarminSyncService::statusMessageChanged, &page,
            [&](const QString &msg, bool isError) {
        setBottomStatus(QStringLiteral("Garmin: %1").arg(msg), isError, !isError && m_garminSync.isConnected());
    });

    connect(&m_stravaSync, &StravaSyncService::authStateChanged, &page, [&] {
        if (m_stravaSync.authState() == StravaSyncService::AuthState::Connected) {
            stravaClientSecretEdit->clear();
            stravaRefreshTokenEdit->clear();
        }
        syncStravaUiState();
    });
    connect(&m_stravaSync, &StravaSyncService::statusMessageChanged, &page,
            [&](const QString &msg, bool isError) {
        setBottomStatus(QStringLiteral("Strava: %1").arg(msg), isError, !isError && m_stravaSync.isConnected());
    });

    connect(&m_intervalsSync, &IntervalsIcuSyncService::authStateChanged, &page, [&] {
        if (m_intervalsSync.authState() == IntervalsIcuSyncService::AuthState::Connected) {
            intervalsApiKeyEdit->clear();
        }
        syncIntervalsUiState();
    });
    connect(&m_intervalsSync, &IntervalsIcuSyncService::statusMessageChanged, &page,
            [&](const QString &msg, bool isError) {
        setBottomStatus(QStringLiteral("Intervals.icu: %1").arg(msg), isError, !isError && m_intervalsSync.isConnected());
    });

    syncGarminUiState();
    syncStravaUiState();
    syncIntervalsUiState();
    const QString initialStatus = QStringLiteral("Strava: %1  ·  Garmin: %2  ·  Intervals.icu: %3")
        .arg(m_stravaSync.statusText(), m_garminSync.statusText(), m_intervalsSync.statusText());
    const bool initialErr = m_garminSync.authState() == GarminSyncService::AuthState::Error
        || m_garminSync.authState() == GarminSyncService::AuthState::ReauthRequired
        || m_stravaSync.authState() == StravaSyncService::AuthState::Error
        || m_stravaSync.authState() == StravaSyncService::AuthState::ReauthRequired
        || m_intervalsSync.authState() == IntervalsIcuSyncService::AuthState::Error
        || m_intervalsSync.authState() == IntervalsIcuSyncService::AuthState::ReauthRequired;
    setBottomStatus(initialStatus, initialErr,
                    !initialErr && (m_garminSync.isConnected() || m_stravaSync.isConnected() || m_intervalsSync.isConnected()));

    page.execFullscreen();
}

void MainWindow::openHelp()
{
    const QList<GuideCardEntry> entries = {
        {
            QStringLiteral("#65d8ff"),
            QStringLiteral("How Kinetiqo Trainer works"),
            QStringLiteral("Kinetiqo Trainer is a local-first indoor cycling companion for structured workouts. It stores your workout library in a local SQLite database, keeps your Rider profile and heart-rate zones in local application settings, reads live power, cadence, and heart rate from Bluetooth Low Energy (BLE) and ANT+ sensors, and runs timed workout intervals scaled to your FTP.")
        },
        {
            QStringLiteral("#7ee0aa"),
            QStringLiteral("Main screen navigation"),
            QStringLiteral("Home cards: select Workouts to browse training plans or Activities to browse recorded rides. Each card shows its local library count. Back or Esc from either library returns Home. Quit is available only on Home; Esc on Home also opens the exit confirmation.\n\nTop-left area: displays your live connected device status — pulsing heart rate (bpm), glowing power (W), glowing cadence (rpm), and trainer connection indicator (grayed out when disconnected).\n\nTop-right buttons: Device setup opens sensor and adapter management; Setup opens activity presentation settings, including the data-smoothing interval; Integrations configures Garmin Connect and Strava; User profile opens rider settings and heart-rate zones.\n\nBottom-right buttons: Upload in Workouts imports a .fit or .zwo training plan, and Help opens this guide. Click a workout row or press Enter to open its details; the Play action opens the ready-to-start activity screen.")
        },
        {
            QStringLiteral("#007CC3"),
            QStringLiteral("Garmin Connect & Strava integrations"),
            QStringLiteral("Open Integrations from the top bar to connect Garmin Connect (SSO + MFA) on the left and Strava (Client ID, Client Secret & OAuth2 refresh token or browser authorization) on the right. Enable per-provider automatic upload and Private visibility as preferred.\n\nActivities list and Activity result pages display upload status for both providers and let you upload, retry failed uploads, or re-upload anytime. GARMIN® and STRAVA® are trademarks of their respective owners; Kinetiqo Trainer is an independent application.")
        },
        {
            QStringLiteral("#ff647c"),
            QStringLiteral("User profile & heart-rate zones"),
            QStringLiteral("Set your Name, FTP (watts), Height, Weight, and Maximum HR (180 bpm by default), plus five HR zone thresholds and your 100% ceiling (50%, 60%, 70%, 80%, 90%, 100% by default). All valid changes save automatically; use the reload button at the bottom right to reset HR zones back to defaults and recompute BPM ranges.")
        },
        {
            QStringLiteral("#f5c451"),
            QStringLiteral("Bluetooth & ANT+ sensors"),
            QStringLiteral("Open Device setup to toggle Bluetooth and ANT+ discovery (green glow = active). Click Heart rate, Cadence, Power meter, or Trainer to pair a sensor; remembered sensors reconnect automatically.\n\nBLE supports FTMS Indoor Bike Data, Cycling Speed & Cadence (CSC), and Heart Rate Service (HRS). ANT+ supports heart rate, bicycle power, and FE-C fitness equipment via a compatible USB stick (0FCF:1008) and your 16-character ANT+ network key.")
        },
        {
            QStringLiteral("#b8c5d6"),
            QStringLiteral("Uploading & running .fit or .zwo training plans"),
            QStringLiteral("Open Workouts from Home and use the Upload button to import either a Garmin/ANT+ FIT workout file (.fit) or a Zwift workout file (.zwo). Once uploaded, the plan is saved in your local library and shown immediately at the top of the workout list.\n\nZWO plans support SteadyState, Warmup, Cooldown, Ramp, and IntervalsT blocks. FIT plans support timed workout_step intervals, % FTP or absolute watt targets, cadence targets, and repeat blocks. On the workout screen, target watts are scaled from your FTP; use Start workout, Pause/Resume, and Stop to control the interval timer.")
        },
        {
            QStringLiteral("#e879f9"),
            QStringLiteral("How to generate a FIT training plan file & how it works"),
            QStringLiteral("A .fit (Flexible and Interoperable Data Transfer) workout file stores structured intervals in Garmin's compact binary format.\n\nHow to generate a .fit training plan:\n• Export from Garmin Connect, Intervals.icu, or TrainingPeaks as a Workout (.fit) file.\n• Or generate/convert one using the Garmin FIT SDK or Python/CLI tools (for example fit-tool) with:\n  1. 14-byte .FIT header + file_id message (type = 5 for workout).\n  2. workout message (wkt_name and num_valid_steps).\n  3. workout_step messages: duration_type = time (0) with duration_value in milliseconds; target_type = power (4) where custom_target_value_low/high values 0..1000 encode % FTP and values > 1000 encode watts + 1000; plus optional repeat_until_steps_cmplt (6) loop steps.\n  4. Trailing 2-byte FIT CRC-16 checksum.\n\nNote: Activity recordings (.fit files with file type 4) are ride logs rather than training plans and cannot be imported as intervals. Planned future .fit activity export is documented in concepts/fit-file-export.md.")
        },
        {
            QStringLiteral("#9ea9ba"),
            QStringLiteral("Local data & command-line diagnostics"),
            QStringLiteral("Your workouts and FTP are stored in a local SQLite database; profile and sensor settings stay on your computer. Launch 'kinetiqo-trainer --info' from a terminal to print exact database and log file paths, or '--log-level INFO|WARN|DEBUG' to adjust log detail.")
        }
    };
    showFullscreenGuidePage(this, QStringLiteral(":/icons/button_question.png"), QStringLiteral("Kinetiqo Trainer Help"), entries, true);
}

// Custom C++ HSV color picker matching Kinetiqo's translucent dark UI.
class ColorPickerDialog final : public QDialog {
public:
    explicit ColorPickerDialog(const QColor &initial, const QString &title, QWidget *parent = nullptr)
        : QDialog(parent, Qt::FramelessWindowHint | Qt::Dialog)
    {
        setAttribute(Qt::WA_TranslucentBackground, true);
        setModal(true);
        const QColor startColor = initial.isValid() ? initial : QColor("#65d8ff");
        startColor.getHsvF(&m_hue, &m_sat, &m_val);
        if (m_hue < 0.0f) m_hue = 0.0f;

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        auto *card = new QFrame(this);
        card->setObjectName(QStringLiteral("colorPickerCard"));
        card->setStyleSheet(QStringLiteral(
            "QFrame#colorPickerCard{background:rgba(16,16,16,235);border:1px solid rgba(255,255,255,48);border-radius:18px;}"));
        root->addWidget(card);

        auto *lay = new QVBoxLayout(card);
        lay->setContentsMargins(20, 16, 20, 16);
        lay->setSpacing(12);

        auto *titleLbl = new QLabel(title, card);
        titleLbl->setStyleSheet(QStringLiteral("font-size:16.2px;font-weight:700;color:white;background:transparent;border:none;"));
        lay->addWidget(titleLbl);

        auto *pickerRow = new QHBoxLayout();
        pickerRow->setSpacing(12);

        m_svBox = new SvSquare(this, card);
        m_svBox->setFixedSize(300, 240);
        m_svBox->setFocusPolicy(Qt::StrongFocus);
        m_svBox->setProperty("tvDirectionalControl", true);
        m_svBox->setProperty("tvSuppressFocusStyle", true);
        m_svBox->setToolTip(QStringLiteral("Color field: arrows adjust saturation and brightness"));
        pickerRow->addWidget(m_svBox);

        m_hueBar = new HueBar(this, card);
        m_hueBar->setFixedSize(32, 240);
        m_hueBar->setFocusPolicy(Qt::StrongFocus);
        m_hueBar->setProperty("tvDirectionalControl", true);
        m_hueBar->setProperty("tvSuppressFocusStyle", true);
        m_hueBar->setToolTip(QStringLiteral("Hue: use up and down arrows"));
        pickerRow->addWidget(m_hueBar);
        lay->addLayout(pickerRow);

        // Quick preset swatches
        auto *swatchRow = new QHBoxLayout();
        swatchRow->setSpacing(8);
        const QStringList presets = {
            QStringLiteral("#ff5d7a"), QStringLiteral("#65d8ff"), QStringLiteral("#69ff94"),
            QStringLiteral("#ffd166"), QStringLiteral("#c77dff"), QStringLiteral("#ff9f43"),
            QStringLiteral("#ffffff")
        };
        for (const QString &hex : presets) {
            auto *sw = new QPushButton(card);
            sw->setFixedSize(32, 32);
            sw->setCursor(Qt::PointingHandCursor);
            sw->setToolTip(QStringLiteral("Choose color %1").arg(hex));
            sw->setStyleSheet(QStringLiteral(
                "QPushButton{background:%1;border:1px solid rgba(255,255,255,90);border-radius:12px;}"
                "QPushButton:hover{border:2px solid white;}").arg(hex));
            connect(sw, &QPushButton::clicked, this, [this, hex] {
                QColor c(hex);
                c.getHsvF(&m_hue, &m_sat, &m_val);
                if (m_hue < 0.0f) m_hue = 0.0f;
                syncFromHsv();
            });
            swatchRow->addWidget(sw);
        }
        swatchRow->addStretch(1);
        lay->addLayout(swatchRow);

        // Preview + Hex + OK/Cancel
        auto *bottomRow = new QHBoxLayout();
        bottomRow->setSpacing(10);
        m_preview = new QFrame(card);
        m_preview->setFixedSize(46, 46);
        bottomRow->addWidget(m_preview);

        m_hexEdit = new QLineEdit(card);
        m_hexEdit->setMaxLength(7);
        m_hexEdit->setToolTip(QStringLiteral("Edit color as hexadecimal #RRGGBB"));
        m_hexEdit->setFixedWidth(144);
        m_hexEdit->setStyleSheet(QStringLiteral(
            "QLineEdit{background:rgba(255,255,255,14);color:white;border:1px solid rgba(255,255,255,45);"
            "border-radius:8px;padding:4px 8px;font-size:12.6px;font-weight:700;}"));
        connect(m_hexEdit, &QLineEdit::editingFinished, this, [this] {
            const QColor c(m_hexEdit->text().trimmed());
            if (c.isValid()) {
                c.getHsvF(&m_hue, &m_sat, &m_val);
                if (m_hue < 0.0f) m_hue = 0.0f;
                syncFromHsv(false);
            }
        });
        bottomRow->addWidget(m_hexEdit);
        bottomRow->addStretch(1);

        auto *cancelBtn = new QPushButton(card);
        cancelBtn->setIcon(QIcon(QStringLiteral(":/icons/cancel.png")));
        cancelBtn->setIconSize(QSize(28, 28));
        cancelBtn->setCursor(Qt::PointingHandCursor);
        cancelBtn->setStyleSheet(QStringLiteral("QPushButton{background:transparent;border:none;}"));
        cancelBtn->setFixedSize(48, 48);
        cancelBtn->setToolTip(QStringLiteral("Cancel"));
        connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
        bottomRow->addWidget(cancelBtn);

        auto *okBtn = new QPushButton(card);
        okBtn->setIcon(QIcon(QStringLiteral(":/icons/ok.png")));
        okBtn->setIconSize(QSize(28, 28));
        okBtn->setCursor(Qt::PointingHandCursor);
        okBtn->setStyleSheet(QStringLiteral("QPushButton{background:transparent;border:none;}"));
        okBtn->setFixedSize(48, 48);
        okBtn->setToolTip(QStringLiteral("Confirm"));
        connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
        bottomRow->addWidget(okBtn);

        lay->addLayout(bottomRow);
        syncFromHsv();
        adjustSize();
    }

    QColor selectedColor() const { return QColor::fromHsvF(m_hue, m_sat, m_val); }

private:
    class SvSquare final : public QWidget {
    public:
        SvSquare(ColorPickerDialog *owner, QWidget *parent) : QWidget(parent), m_owner(owner) { setCursor(Qt::CrossCursor); }
    protected:
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            QLinearGradient satGrad(0, 0, width(), 0);
            satGrad.setColorAt(0.0, Qt::white);
            satGrad.setColorAt(1.0, QColor::fromHsvF(m_owner->m_hue, 1.0f, 1.0f));
            p.fillRect(rect(), satGrad);
            QLinearGradient valGrad(0, 0, 0, height());
            valGrad.setColorAt(0.0, QColor(0, 0, 0, 0));
            valGrad.setColorAt(1.0, QColor(0, 0, 0, 255));
            p.fillRect(rect(), valGrad);
            const int cx = qRound(m_owner->m_sat * (width() - 1));
            const int cy = qRound((1.0f - m_owner->m_val) * (height() - 1));
            p.setPen(QPen(Qt::white, 2));
            p.drawEllipse(QPoint(cx, cy), 6, 6);
            p.setPen(QPen(Qt::black, 1));
            p.drawEllipse(QPoint(cx, cy), 7, 7);
            if (hasFocus()) {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(QColor("#65d8ff"), 3));
                p.drawRect(rect().adjusted(1, 1, -2, -2));
            }
        }
        void mousePressEvent(QMouseEvent *e) override { pick(e->pos()); }
        void mouseMoveEvent(QMouseEvent *e) override { if (e->buttons() & Qt::LeftButton) pick(e->pos()); }
        void keyPressEvent(QKeyEvent *e) override {
            const float step = (e->modifiers() & Qt::ShiftModifier) ? 0.15f : 0.05f;
            switch (e->key()) {
            case Qt::Key_Left:  m_owner->m_sat = qBound(0.0f, m_owner->m_sat - step, 1.0f); break;
            case Qt::Key_Right: m_owner->m_sat = qBound(0.0f, m_owner->m_sat + step, 1.0f); break;
            case Qt::Key_Up:    m_owner->m_val = qBound(0.0f, m_owner->m_val + step, 1.0f); break;
            case Qt::Key_Down:  m_owner->m_val = qBound(0.0f, m_owner->m_val - step, 1.0f); break;
            default: QWidget::keyPressEvent(e); return;
            }
            m_owner->syncFromHsv();
            e->accept();
        }
    private:
        void pick(const QPoint &pt) {
            m_owner->m_sat = qBound(0.0f, static_cast<float>(pt.x()) / qMax(1, width() - 1), 1.0f);
            m_owner->m_val = qBound(0.0f, 1.0f - static_cast<float>(pt.y()) / qMax(1, height() - 1), 1.0f);
            m_owner->syncFromHsv();
        }
        ColorPickerDialog *m_owner;
    };

    class HueBar final : public QWidget {
    public:
        HueBar(ColorPickerDialog *owner, QWidget *parent) : QWidget(parent), m_owner(owner) { setCursor(Qt::SizeVerCursor); }
    protected:
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);
            QLinearGradient grad(0, 0, 0, height());
            for (int i = 0; i <= 6; ++i) {
                const float h = static_cast<float>(i) / 6.0f;
                grad.setColorAt(h, QColor::fromHsvF(h >= 1.0f ? 0.999f : h, 1.0f, 1.0f));
            }
            p.fillRect(rect(), grad);
            const int y = qRound(m_owner->m_hue * (height() - 1));
            p.setPen(QPen(Qt::white, 2));
            p.drawRect(0, qBound(1, y - 2, height() - 5), width() - 1, 4);
            if (hasFocus()) {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(QColor("#65d8ff"), 3));
                p.drawRect(rect().adjusted(1, 1, -2, -2));
            }
        }
        void mousePressEvent(QMouseEvent *e) override { pick(e->pos()); }
        void mouseMoveEvent(QMouseEvent *e) override { if (e->buttons() & Qt::LeftButton) pick(e->pos()); }
        void keyPressEvent(QKeyEvent *e) override {
            const float step = (e->modifiers() & Qt::ShiftModifier) ? 0.06f : 0.02f;
            if (e->key() == Qt::Key_Up || e->key() == Qt::Key_Left)
                m_owner->m_hue = std::fmod(m_owner->m_hue - step + 1.0f, 1.0f);
            else if (e->key() == Qt::Key_Down || e->key() == Qt::Key_Right)
                m_owner->m_hue = std::fmod(m_owner->m_hue + step, 1.0f);
            else { QWidget::keyPressEvent(e); return; }
            m_owner->syncFromHsv();
            e->accept();
        }
    private:
        void pick(const QPoint &pt) {
            m_owner->m_hue = qBound(0.0f, static_cast<float>(pt.y()) / qMax(1, height() - 1), 0.999f);
            m_owner->syncFromHsv();
        }
        ColorPickerDialog *m_owner;
    };

    void syncFromHsv(bool updateText = true) {
        const QColor c = selectedColor();
        m_preview->setStyleSheet(QStringLiteral("background:%1;border:1px solid rgba(255,255,255,80);border-radius:8px;").arg(c.name()));
        if (updateText) m_hexEdit->setText(c.name(QColor::HexRgb).toUpper());
        m_svBox->update();
        m_hueBar->update();
    }

    float m_hue = 0.55f;
    float m_sat = 0.6f;
    float m_val = 1.0f;
    SvSquare *m_svBox = nullptr;
    HueBar *m_hueBar = nullptr;
    QFrame *m_preview = nullptr;
    QLineEdit *m_hexEdit = nullptr;
};

void MainWindow::reloadVoicePhrases(const QString &locale)
{
    const QLocale activeLocale(locale);
    const QString bcp47 = activeLocale.bcp47Name();
    const QString language = bcp47.section(QLatin1Char('-'), 0, 0).toLower();
    const QString territory = bcp47.section(QLatin1Char('-'), 1, 1).toUpper();
    QString catalogLocale = QStringLiteral("en_US");
    if (language == QStringLiteral("en")) {
        catalogLocale = territory == QStringLiteral("GB") ? QStringLiteral("en_GB") : QStringLiteral("en_US");
    } else if (language == QStringLiteral("de")) {
        catalogLocale = territory == QStringLiteral("CH") ? QStringLiteral("de_CH")
            : territory == QStringLiteral("AT") ? QStringLiteral("de_AT") : QStringLiteral("de_DE");
    } else if (language == QStringLiteral("fr")) {
        catalogLocale = territory == QStringLiteral("CH") ? QStringLiteral("fr_CH") : QStringLiteral("fr_FR");
    } else if (language == QStringLiteral("it")) {
        catalogLocale = territory == QStringLiteral("CH") ? QStringLiteral("it_CH") : QStringLiteral("it_IT");
    } else {
        static const QHash<QString, QString> regions{
            {QStringLiteral("cs"),QStringLiteral("CZ")},{QStringLiteral("sk"),QStringLiteral("SK")},
            {QStringLiteral("pl"),QStringLiteral("PL")},{QStringLiteral("hu"),QStringLiteral("HU")},
            {QStringLiteral("nl"),QStringLiteral("NL")},{QStringLiteral("es"),QStringLiteral("ES")},
            {QStringLiteral("pt"),QStringLiteral("PT")},{QStringLiteral("ro"),QStringLiteral("RO")},
            {QStringLiteral("bg"),QStringLiteral("BG")},{QStringLiteral("el"),QStringLiteral("GR")},
            {QStringLiteral("hr"),QStringLiteral("HR")},{QStringLiteral("sr"),QStringLiteral("RS")},
            {QStringLiteral("sl"),QStringLiteral("SI")},{QStringLiteral("uk"),QStringLiteral("UA")},
            {QStringLiteral("ru"),QStringLiteral("RU")},{QStringLiteral("da"),QStringLiteral("DK")},
            {QStringLiteral("sv"),QStringLiteral("SE")},{QStringLiteral("nb"),QStringLiteral("NO")},
            {QStringLiteral("no"),QStringLiteral("NO")},{QStringLiteral("fi"),QStringLiteral("FI")},
            {QStringLiteral("et"),QStringLiteral("EE")},{QStringLiteral("lv"),QStringLiteral("LV")},
            {QStringLiteral("lt"),QStringLiteral("LT")},{QStringLiteral("tr"),QStringLiteral("TR")}
        };
        if (regions.contains(language))
            catalogLocale = language + QLatin1Char('_') + regions.value(language);
    }
    if (m_voiceCatalogLocale == catalogLocale)
        return;

    QFile voicePhrases(QStringLiteral(":/voice/coaching_%1.yaml").arg(catalogLocale));

    QString voiceError;
    if (!voicePhrases.open(QIODevice::ReadOnly) ||
        !m_voiceCoach.loadPhrases(voicePhrases.readAll(), &voiceError)) {
        qCritical() << "[TTS] Cannot load" << catalogLocale
                    << "coaching phrases:" << voiceError << voicePhrases.errorString();
        return;
    }
    m_voiceCatalogLocale = catalogLocale;
    qInfo() << "[TTS] Loaded coaching phrase catalog:" << catalogLocale;
}

void MainWindow::openSetup()
{
    QSettings settings;
    m_speech.start();
    FullscreenAmbientPage page(this, QStringLiteral(":/icons/button_settings.png"), QStringLiteral("Setup"), [&page] { page.accept(); });
    {
        const FullscreenMetrics &pm = page.metrics();
        const int baseMargin = qMax(12, qRound(((pm.screenW - pm.contentWidth) / 2) * 0.5));
        page.applyCompactDetailSpacing(baseMargin, qRound(24 * 0.80), qMax(92, qRound(pm.screenH * 0.14)));
    }
    auto *card = new QWidget(page.middleZone());
    card->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *columns = new QHBoxLayout(card);
    const int screenH = page.metrics().screenH;
    const int pad = qMax(6, qRound(screenH * 0.006));
    const int padX = qMax(4, qRound(pad * 0.5));
    columns->setContentsMargins(padX, pad, padX, pad);
    columns->setSpacing(qMax(18, qRound(screenH * 0.028)));
    columns->setAlignment(Qt::AlignTop);

    // Keep typography proportional to the active display, with a +10% scale on Setup.
    const int headingPx = qMax(22, qRound(screenH * 0.032 * 1.10));
    const int controlPx = qMax(18, qRound(screenH * 0.026 * 1.10));
    const int hintPx = qMax(15, qRound(screenH * 0.020 * 1.10));
    const int tabIconPx = qMax(20, qRound(screenH * 0.030));

    auto makeSectionHeader = [&](const QString &iconPath, const QString &text, QWidget *parentWidget) {
        auto *row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(qMax(14, qRound(headingPx * 0.45)));
        auto *iconLbl = new QLabel(parentWidget);
        iconLbl->setFixedSize(headingPx, headingPx);
        iconLbl->setAlignment(Qt::AlignCenter);
        iconLbl->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
        iconLbl->setPixmap(tintedIconPixmap(iconPath, QSize(headingPx, headingPx)));
        auto *textLbl = new QLabel(text, parentWidget);
        textLbl->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:700;color:white;background:transparent;").arg(headingPx));
        row->addWidget(iconLbl, 0, Qt::AlignVCenter);
        row->addWidget(textLbl, 1, Qt::AlignVCenter);
        return row;
    };

    const int setupControlHeight = qBound(42, qRound(screenH * 0.052), 58);
    const int comboItemHeight = qMax(36, qRound(screenH * 0.044));
    const QString comboStyle = QStringLiteral(
        "QComboBox{combobox-popup:0;background:#0b0d10;color:white;border:1px solid rgba(255,255,255,55);border-radius:10px;padding:6px 12px;font-size:%1px;}"
        "QComboBox::drop-down{border:none;width:32px;}"
        "QComboBox QAbstractItemView{background:#0b0d10;color:white;selection-background-color:#185a80;selection-color:#ffffff;border:2px solid #65d8ff;border-radius:10px;padding:4px;outline:0;}"
        "QComboBox QAbstractItemView::item{min-height:%2px;padding:6px 12px;border-radius:6px;color:#dce5f2;}"
        "QComboBox QAbstractItemView::item:selected,QComboBox QAbstractItemView::item:hover{background:#185a80;color:#ffffff;border:2px solid #65d8ff;}")
        .arg(controlPx).arg(comboItemHeight);

    QList<QWidget *> col1TabOrder;
    QList<QWidget *> col2TabOrder;
    QList<QWidget *> col3TabOrder;

    // Left column (equal width): Data Smoothing Interval + Audio Controls
    auto *leftCol = new QWidget(card);
    leftCol->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *leftLayout = new QVBoxLayout(leftCol);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(qMax(8, qRound(screenH * 0.011)));

    leftLayout->addLayout(makeSectionHeader(QStringLiteral(":/icons/options_data_smoothing.png"),
                                            QStringLiteral("Data Smoothing Interval"), leftCol));

    auto *smoothingCombo = new QComboBox(leftCol);
    smoothingCombo->addItem(QStringLiteral("Disable"), 0);
    for (int seconds : {2, 3, 4, 5}) {
        smoothingCombo->addItem(QStringLiteral("%1 seconds").arg(seconds), seconds);
    }
    const int savedSmoothing = settings.value(QStringLiteral("presentation/dataSmoothingSeconds"), 3).toInt();
    smoothingCombo->setCurrentIndex(qMax(0, smoothingCombo->findData(savedSmoothing)));
    smoothingCombo->setStyleSheet(comboStyle);
    smoothingCombo->setFixedHeight(setupControlHeight);
    smoothingCombo->setFocusPolicy(Qt::StrongFocus);
    smoothingCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    smoothingCombo->setFixedWidth(smoothingCombo->sizeHint().width() + qMax(8, qRound(screenH * 0.010)));
    leftLayout->addWidget(smoothingCombo, 0, Qt::AlignLeft | Qt::AlignTop);
    col1TabOrder << smoothingCombo;

    connect(smoothingCombo, qOverload<int>(&QComboBox::currentIndexChanged), &page, [smoothingCombo, &settings](int) {
        settings.setValue(QStringLiteral("presentation/dataSmoothingSeconds"), smoothingCombo->currentData().toInt());
    });

    leftLayout->addSpacing(qMax(14, qRound(screenH * 0.022)));
    leftLayout->addLayout(makeSectionHeader(QStringLiteral(":/icons/options_audio.png"),
                                            QStringLiteral("Audio Controls"), leftCol));

    auto *audioCoachRow = new QWidget(leftCol);
    audioCoachRow->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *audioCoachLayout = new QHBoxLayout(audioCoachRow);
    audioCoachLayout->setContentsMargins(0, 0, 0, 0);
    audioCoachLayout->setSpacing(18);
    auto *audioCoachLabel = new QLabel(QStringLiteral("Audio coach"), audioCoachRow);
    audioCoachLabel->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:600;color:#e8edf5;background:transparent;").arg(controlPx));
    auto *audioCoachToggle = new ToggleSwitch(qMax(30, qRound(screenH * 0.038)), audioCoachRow);
    audioCoachToggle->setToolTip(QStringLiteral("Audio coach — press Space or OK to toggle"));
    audioCoachToggle->setChecked(m_repository.settingValue(QStringLiteral("workout/audio_coaching"), QStringLiteral("1")) == QStringLiteral("1"));
    audioCoachLayout->addWidget(audioCoachLabel);
    audioCoachLayout->addWidget(audioCoachToggle);
    audioCoachLayout->addStretch(1);
    leftLayout->addWidget(audioCoachRow);
    col1TabOrder << audioCoachToggle;
    connect(audioCoachToggle, &QPushButton::toggled, &page, [this, audioCoachToggle](bool enabled) {
        QString error;
        if (!m_repository.setSettingValue(QStringLiteral("workout/audio_coaching"), enabled ? QStringLiteral("1") : QStringLiteral("0"), &error)) {
            const QSignalBlocker blocker(audioCoachToggle);
            audioCoachToggle->setChecked(!enabled);
            showAppError(this, QStringLiteral("Could not save audio coach setting"), error);
            return;
        }
        m_audioCoachEnabled = enabled;
        if (!enabled) m_voiceCoach.cancel();
        else if (m_voiceCoachEnabled) m_speech.start();
        if (m_activityPage) m_activityPage->setAudioCoachEnabled(enabled);
    });

    auto *voiceRow = new QWidget(leftCol);
    auto *voiceRowLayout = new QHBoxLayout(voiceRow);
    voiceRowLayout->setContentsMargins(0, 0, 0, 0);
    voiceRowLayout->setSpacing(18);
    auto *voiceLabel = new QLabel(QStringLiteral("Voice coaching"), voiceRow);
    voiceLabel->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:600;color:#e8edf5;background:transparent;").arg(controlPx));
    auto *voiceToggle = new ToggleSwitch(qMax(30, qRound(screenH * 0.038)), voiceRow);
    voiceToggle->setAccessibleName(QStringLiteral("Voice coaching"));
    voiceToggle->setToolTip(QStringLiteral("Voice coaching requires Audio coach"));
    voiceToggle->setChecked(m_voiceCoachEnabled);
    voiceToggle->setEnabled(m_audioCoachEnabled);
    voiceRowLayout->addWidget(voiceLabel);
    voiceRowLayout->addWidget(voiceToggle);
    voiceRowLayout->addStretch(1);
    leftLayout->addWidget(voiceRow);
    col1TabOrder << voiceToggle;
    connect(audioCoachToggle, &QPushButton::toggled, &page, [this, voiceToggle](bool) {
        voiceToggle->setEnabled(m_audioCoachEnabled);
    });
    connect(voiceToggle, &QPushButton::toggled, &page, [this, voiceToggle](bool enabled) {
        QString error;
        if (!m_repository.setSettingValue(QStringLiteral("speech/enabled"), enabled ? QStringLiteral("1") : QStringLiteral("0"), &error)) {
            const QSignalBlocker blocker(voiceToggle);
            voiceToggle->setChecked(!enabled);
            showAppError(this, QStringLiteral("Could not save voice coaching setting"), error);
            return;
        }
        m_voiceCoachEnabled = enabled;
        if (!enabled) m_voiceCoach.cancel();
        else if (m_audioCoachEnabled) m_speech.start();
    });

    const int voiceComboWidth = qMax(234, qRound(page.metrics().screenW * 0.19 * 1.30));
    auto *languageCombo = new QComboBox(leftCol);
    languageCombo->setAccessibleName(QStringLiteral("Voice language"));
    languageCombo->setToolTip(QStringLiteral("Use the system language when supported, or choose an installed supported European-language voice"));
    languageCombo->setStyleSheet(comboStyle);
    languageCombo->setMaxVisibleItems(6);
    languageCombo->setMinimumHeight(setupControlHeight);
    languageCombo->setFixedWidth(voiceComboWidth);
    languageCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    languageCombo->setMinimumContentsLength(14);
    languageCombo->setFocusPolicy(Qt::StrongFocus);
    leftLayout->addWidget(languageCombo, 0, Qt::AlignLeft);
    col1TabOrder << languageCombo;

    auto *speechVoiceCombo = new QComboBox(leftCol);
    speechVoiceCombo->setAccessibleName(QStringLiteral("Speech voice"));
    speechVoiceCombo->setToolTip(QStringLiteral("Choose an installed voice; gender is shown when reported by the engine"));
    speechVoiceCombo->setStyleSheet(comboStyle);
    speechVoiceCombo->setMaxVisibleItems(6);
    speechVoiceCombo->setMinimumHeight(setupControlHeight);
    speechVoiceCombo->setFixedWidth(voiceComboWidth);
    speechVoiceCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    speechVoiceCombo->setMinimumContentsLength(14);
    speechVoiceCombo->setFocusPolicy(Qt::StrongFocus);
    leftLayout->addWidget(speechVoiceCombo, 0, Qt::AlignLeft);
    col1TabOrder << speechVoiceCombo;

    auto *speechStatus = new QLabel(leftCol);
    speechStatus->setWordWrap(true);
    speechStatus->setStyleSheet(QStringLiteral("font-size:%1px;color:#b9c3d0;background:transparent;").arg(hintPx));
    leftLayout->addWidget(speechStatus);
    auto *speechHelp = new QLabel(leftCol);
    speechHelp->setWordWrap(true);
    speechHelp->setTextInteractionFlags(Qt::TextSelectableByMouse);
    speechHelp->setStyleSheet(QStringLiteral("font-size:%1px;color:#8fa4ba;background:transparent;").arg(hintPx));
    leftLayout->addWidget(speechHelp);
    auto *speechActions = new QHBoxLayout();
    auto *speechPreview = new QPushButton(QStringLiteral("Preview voice"), leftCol);
    speechPreview->setFocusPolicy(Qt::StrongFocus);
    speechPreview->setMinimumHeight(setupControlHeight);
    speechPreview->setStyleSheet(QStringLiteral("QPushButton{background:#171b20;color:white;border:1px solid rgba(255,255,255,80);border-radius:10px;padding:6px 12px;font-size:%1px;}").arg(controlPx));
    speechPreview->setToolTip(QStringLiteral("Speak a sample using the selected voice"));
    speechActions->addWidget(speechPreview);
    speechActions->addStretch(1);
    leftLayout->addLayout(speechActions);
    col1TabOrder << speechPreview;
    auto *previewSubtitle = new SubtitleLabel(controlPx, leftCol, 1000);
    leftLayout->addWidget(previewSubtitle);

    // Third column (equal width): Training & Sensors (PowerMatch & starter workouts)
    auto *thirdCol = new QWidget(card);
    thirdCol->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *thirdLayout = new QVBoxLayout(thirdCol);
    thirdLayout->setContentsMargins(0, 0, 0, 0);
    thirdLayout->setSpacing(qMax(10, qRound(screenH * 0.016)));

    thirdLayout->addLayout(makeSectionHeader(QStringLiteral(":/icons/options_sensor.png"),
                                             QStringLiteral("Training & Sensors"), thirdCol));

    auto *powerMatchRow = new QWidget(thirdCol);
    powerMatchRow->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *powerMatchLayout = new QHBoxLayout(powerMatchRow);
    powerMatchLayout->setContentsMargins(0, 0, 0, 0);
    powerMatchLayout->setSpacing(14);
    auto *powerMatchLabel = new QLabel(QStringLiteral("PowerMatch\n(Power Meter + Trainer)"), powerMatchRow);
    powerMatchLabel->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:600;color:#e8edf5;background:transparent;").arg(controlPx));
    auto *powerMatchToggle = new ToggleSwitch(qMax(30, qRound(screenH * 0.038)), powerMatchRow);
    powerMatchToggle->setAccessibleName(QStringLiteral("PowerMatch"));
    powerMatchToggle->setToolTip(QStringLiteral("Trim trainer ERG target using dedicated power meter"));
    powerMatchToggle->setChecked(m_repository.settingValue(QStringLiteral("workout/powermatch_enabled"), QStringLiteral("0")) == QStringLiteral("1"));
    powerMatchLayout->addWidget(powerMatchLabel);
    powerMatchLayout->addWidget(powerMatchToggle);
    powerMatchLayout->addStretch(1);
    thirdLayout->addWidget(powerMatchRow);
    col3TabOrder << powerMatchToggle;
    connect(powerMatchToggle, &QPushButton::toggled, &page, [this, powerMatchToggle](bool enabled) {
        QString error;
        if (!m_repository.setSettingValue(QStringLiteral("workout/powermatch_enabled"), enabled ? QStringLiteral("1") : QStringLiteral("0"), &error)) {
            const QSignalBlocker blocker(powerMatchToggle);
            powerMatchToggle->setChecked(!enabled);
            showAppError(this, QStringLiteral("Could not save PowerMatch setting"), error);
        }
    });

    auto *restoreStarterBtn = new QPushButton(QStringLiteral("Restore starter workouts"), thirdCol);
    restoreStarterBtn->setFocusPolicy(Qt::StrongFocus);
    restoreStarterBtn->setMinimumHeight(setupControlHeight);
    restoreStarterBtn->setStyleSheet(QStringLiteral("QPushButton{background:#171b20;color:white;border:1px solid rgba(255,255,255,80);border-radius:10px;padding:6px 14px;font-size:%1px;}").arg(controlPx));
    restoreStarterBtn->setToolTip(QStringLiteral("Re-add any missing built-in starter workouts"));
    auto *starterStatusLbl = new QLabel(thirdCol);
    starterStatusLbl->setWordWrap(true);
    starterStatusLbl->setStyleSheet(QStringLiteral("font-size:%1px;color:#69ff94;background:transparent;").arg(hintPx));
    thirdLayout->addWidget(restoreStarterBtn, 0, Qt::AlignLeft);
    col3TabOrder << restoreStarterBtn;
    thirdLayout->addWidget(starterStatusLbl);
    thirdLayout->addStretch(1);
    connect(restoreStarterBtn, &QPushButton::clicked, &page, [this, starterStatusLbl] {
        QString err;
        const int added = m_repository.restoreStarterWorkouts(&err);
        if (added < 0) {
            showAppError(this, QStringLiteral("Could not restore starter workouts"), err);
            return;
        }
        refreshWorkouts();
        starterStatusLbl->setText(added > 0
            ? QStringLiteral("Added %1 starter workout(s).").arg(added)
            : QStringLiteral("All starter workouts already present."));
    });
    auto refreshSpeech = [this, languageCombo, speechVoiceCombo, speechStatus, speechHelp, speechPreview] {
        const QSignalBlocker languageBlocker(languageCombo);
        const QSignalBlocker voiceBlocker(speechVoiceCombo);
        const QString savedLocale = m_repository.settingValue(QStringLiteral("speech/locale"));
        const QString savedVoice = m_repository.settingValue(QStringLiteral("speech/voice"));
        languageCombo->clear();
        languageCombo->addItem(QStringLiteral("System default (preferred)"), QString());
        for (const auto &locale : m_speech.locales())
            languageCombo->addItem(locale.nativeLanguageName() + QStringLiteral(" — ") + locale.bcp47Name(), locale.bcp47Name());
        int languageIndex = languageCombo->findData(savedLocale);
        if (languageIndex < 0) {
            languageCombo->addItem(QStringLiteral("Unavailable: %1").arg(savedLocale), savedLocale);
            languageIndex = languageCombo->count() - 1;
        }
        languageCombo->setCurrentIndex(languageIndex);
        speechVoiceCombo->clear();
        speechVoiceCombo->addItem(QStringLiteral("System default voice"), QString());
        for (const auto &voice : m_speech.voices())
            speechVoiceCombo->addItem(voice.label, voice.descriptor);
        int voiceIndex = speechVoiceCombo->findData(savedVoice);
        if (voiceIndex < 0) {
            speechVoiceCombo->addItem(QStringLiteral("Selected voice unavailable"), savedVoice);
            voiceIndex = speechVoiceCombo->count() - 1;
        }
        speechVoiceCombo->setCurrentIndex(voiceIndex);
        speechStatus->setText(m_speech.status());
        speechHelp->setText((!m_speech.isUsable() || m_speech.usingFallbackLanguage()) ? m_speech.setupGuidance() : QString());
        speechPreview->setEnabled(m_engine.snapshot().state != WorkoutSnapshot::State::Running);
    };
    connect(&m_speech, &SpeechService::changed, &page, refreshSpeech);
    connect(&m_speech, &SpeechService::changed, &page, [this, previewSubtitle] {
        if (!m_speech.isUsable())
            previewSubtitle->clearText();
    });
    connect(&m_speech, &SpeechService::wordSpoken, &page, [previewSubtitle](int start, int length) {
        previewSubtitle->setWord(start, length);
    });
    connect(&m_speech, &SpeechService::utteranceFinished, &page, [previewSubtitle] {
        previewSubtitle->finishText();
    });
    connect(&m_engine, &WorkoutEngine::updated, &page, [speechPreview](const WorkoutSnapshot &snapshot) {
        speechPreview->setEnabled(snapshot.state != WorkoutSnapshot::State::Running);
    });
    connect(languageCombo, qOverload<int>(&QComboBox::activated), &page, [this, languageCombo, refreshSpeech](int) {
        QString error;
        if (!m_repository.setSettingValue(QStringLiteral("speech/locale"), languageCombo->currentData().toString(), &error)) {
            refreshSpeech();
            showAppError(this, QStringLiteral("Could not save voice language"), error);
            return;
        }
        m_speech.setPreferences(m_repository.settingValue(QStringLiteral("speech/locale")),
                                m_repository.settingValue(QStringLiteral("speech/voice")));
        refreshSpeech();
    });
    connect(speechVoiceCombo, qOverload<int>(&QComboBox::activated), &page, [this, speechVoiceCombo, refreshSpeech](int) {
        QString error;
        if (!m_repository.setSettingValue(QStringLiteral("speech/voice"), speechVoiceCombo->currentData().toString(), &error)) {
            refreshSpeech();
            showAppError(this, QStringLiteral("Could not save voice selection"), error);
            return;
        }
        m_speech.setPreferences(m_repository.settingValue(QStringLiteral("speech/locale")),
                                m_repository.settingValue(QStringLiteral("speech/voice")));
        refreshSpeech();
    });
    connect(speechPreview, &QPushButton::clicked, &page, [this, previewSubtitle] {
        m_speech.stop();
        if (!m_speech.isReady()) {
            qWarning() << "[TTS] Voice preview unavailable:" << m_speech.status();
            return;
        }
        if (!m_speech.activeLocale().isEmpty())
            reloadVoicePhrases(m_speech.activeLocale());
        const QString sample = m_voiceCoach.previewText();
        const QString text = sample.isEmpty() ? m_speech.defaultPreviewText() : sample;
        if (m_speech.speak(text))
            previewSubtitle->showText(text);
        else
            qWarning() << "[TTS] Voice preview unavailable:" << m_speech.status();
    });
    refreshSpeech();

    // Middle column (equal width): Telemetry Options (Power, HR, HRV tabs)
    auto *rightCol = new QWidget(card);
    rightCol->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *rightLayout = new QVBoxLayout(rightCol);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(qMax(10, qRound(screenH * 0.016)));

    rightLayout->addLayout(makeSectionHeader(QStringLiteral(":/icons/options_telemetry.png"),
                                             QStringLiteral("Telemetry Options"), rightCol));

    auto *tabs = new QTabWidget(rightCol);
    tabs->setIconSize(QSize(tabIconPx, tabIconPx));
    tabs->tabBar()->setExpanding(false);
    tabs->tabBar()->setDrawBase(false);
    tabs->tabBar()->setFocusPolicy(Qt::StrongFocus);
    tabs->tabBar()->setStyleSheet(QStringLiteral(
        "QTabBar{border:0;background:transparent;}"
        "QTabBar::tab{background:transparent;color:#8996a8;padding:10px 18px 12px 18px;margin-right:14px;border:0;border-bottom:3px solid transparent;font-size:%1px;font-weight:600;}"
        "QTabBar::tab:selected{color:#ffffff;font-weight:750;border-bottom:3px solid #65d8ff;}"
        "QTabBar::tab:hover:!selected{color:#dce5f2;border-bottom:3px solid rgba(101,216,255,90);}")
        .arg(controlPx));
    tabs->setStyleSheet(QStringLiteral("QTabWidget::pane{border:none;background:transparent;padding-top:12px;}"));
    col2TabOrder << tabs->tabBar();

    auto addTelemetryTab = [&](const QString &tabTitle, const QString &switchText,
                               const QString &extraHint,
                               const TelemetryLineStyle &initialStyle, auto saveStyle) {
        auto *tab = new QWidget(tabs);
        tab->setStyleSheet(QStringLiteral("background:transparent;"));
        // Keep identical page geometry across Power, HR and HRV tabs to avoid jumps.
        tab->setMinimumHeight(qMax(220, qRound(screenH * 0.30)));
        auto *tabLayout = new QVBoxLayout(tab);
        tabLayout->setAlignment(Qt::AlignTop);
        tabLayout->setContentsMargins(4, 8, 4, 4);
        tabLayout->setSpacing(qMax(10, qRound(screenH * 0.014)));

        auto *toggleRow = new QWidget(tab);
        toggleRow->setStyleSheet(QStringLiteral("background:transparent;"));
        auto *toggleLayout = new QHBoxLayout(toggleRow);
        toggleLayout->setContentsMargins(0, 0, 0, 0);
        toggleLayout->setSpacing(18);
        auto *toggleLabel = new QLabel(switchText, toggleRow);
        toggleLabel->setStyleSheet(QStringLiteral("font-size:%1px;color:#e8edf5;background:transparent;").arg(controlPx));
        auto *toggle = new ToggleSwitch(qMax(30, qRound(screenH * 0.038)), toggleRow);
        toggle->setToolTip(switchText + QStringLiteral(" — press OK to toggle"));
        toggle->setChecked(initialStyle.enabled);
        toggleLayout->addWidget(toggleLabel);
        toggleLayout->addWidget(toggle);
        toggleLayout->addStretch(1);
        tabLayout->addWidget(toggleRow);

        auto *controls = new QWidget(tab);
        controls->setStyleSheet(QStringLiteral("background:transparent;"));
        auto *controlsLayout = new QVBoxLayout(controls);
        controlsLayout->setContentsMargins(0, 0, 0, 0);
        controlsLayout->setSpacing(qMax(10, qRound(screenH * 0.012)));
        auto addRow = [&](const QString &labelText, QWidget *control) {
            auto *row = new QHBoxLayout();
            auto *label = new QLabel(labelText, controls);
            label->setMinimumWidth(qMax(72, qRound(controlPx * 3.5)));
            label->setStyleSheet(QStringLiteral("font-size:%1px;color:#b9c3d0;background:transparent;").arg(controlPx));
            row->addWidget(label, 0, Qt::AlignLeft | Qt::AlignVCenter);
            row->addWidget(control, 0, Qt::AlignLeft | Qt::AlignVCenter);
            row->addStretch(1);
            controlsLayout->addLayout(row);
        };

        auto *style = new TelemetryLineStyle(initialStyle);
        auto *colorEditor = new QWidget(controls);
        colorEditor->setStyleSheet(QStringLiteral("background:transparent;"));
        auto *colorEditorLayout = new QHBoxLayout(colorEditor);
        colorEditorLayout->setContentsMargins(0, 0, 0, 0);
        colorEditorLayout->setSpacing(8);
        auto *colorHexEdit = new QLineEdit(colorEditor);
        colorHexEdit->setMaxLength(7);
        colorHexEdit->setToolTip(QStringLiteral("Enter a hexadecimal color value such as #65D8FF"));
        colorHexEdit->setPlaceholderText(QStringLiteral("#RRGGBB"));
        colorHexEdit->setFixedHeight(setupControlHeight);
        colorHexEdit->setFocusPolicy(Qt::StrongFocus);
        colorHexEdit->setFixedWidth(qMax(qRound(screenH * 0.14), qRound(controlPx * 7.5)));
        colorHexEdit->setStyleSheet(QStringLiteral(
            "QLineEdit{background:#0b0d10;color:white;border:1px solid rgba(255,255,255,55);border-radius:10px;padding:6px 12px;font-size:%1px;font-weight:700;}")
            .arg(controlPx));
        const int paletteIconSize = qMax(28, qRound(controlPx * 1.25));
        auto *paletteButton = makeFullscreenIconButton(QString(), paletteIconSize,
            QStringLiteral("Open color palette"), colorEditor);
        paletteButton->setIcon(QIcon(paletteIconPixmap(QSize(paletteIconSize, paletteIconSize))));
        paletteButton->setFixedSize(setupControlHeight, setupControlHeight);
        paletteButton->setFocusPolicy(Qt::StrongFocus);
        paletteButton->setAccessibleName(QStringLiteral("Open color palette"));
        paletteButton->setAccessibleDescription(QStringLiteral("Open the color picker for this telemetry chart"));
        colorEditorLayout->addWidget(colorHexEdit);
        colorEditorLayout->addWidget(paletteButton);
        auto updateColor = [colorHexEdit, paletteButton](const QString &hex) {
            const QColor color(hex);
            colorHexEdit->setText(color.name(QColor::HexRgb).toUpper());
            paletteButton->setStyleSheet(QStringLiteral(
                "QPushButton{background:%1;border:1px solid rgba(255,255,255,90);border-radius:12px;padding:0;}"
                "QPushButton:hover{border:2px solid white;}").arg(color.name()));
        };
        updateColor(style->color);
        auto saveColor = [this, style, colorHexEdit, updateColor, saveStyle] {
            const QColor chosen(colorHexEdit->text().trimmed());
            if (!chosen.isValid()) {
                colorHexEdit->setText(style->color.toUpper());
                return;
            }
            style->color = chosen.name(QColor::HexRgb);
            updateColor(style->color);
            QString error;
            if (!saveStyle(*style, &error))
                showAppError(this, QStringLiteral("Could not save chart settings"), error);
        };
        connect(colorHexEdit, &QLineEdit::editingFinished, &page, saveColor);
        connect(colorHexEdit, &QLineEdit::returnPressed, &page, [saveColor]() {
            saveColor();  // Commit the color field when Return/Enter is pressed
        });
        connect(paletteButton, &QPushButton::clicked, &page, [&, style, updateColor, saveStyle, colorHexEdit, tabTitle] {
            ColorPickerDialog picker(QColor(style->color), tabTitle + QStringLiteral(" color"), &page);
            if (picker.exec() != QDialog::Accepted) return;
            const QColor chosen = picker.selectedColor();
            if (!chosen.isValid()) return;
            style->color = chosen.name(QColor::HexRgb);
            updateColor(style->color);
            QString error;
            if (!saveStyle(*style, &error))
                showAppError(this, QStringLiteral("Could not save chart settings"), error);
        });
        addRow(QStringLiteral("Color"), colorEditor);

        auto *styleCombo = new QComboBox(controls);
        styleCombo->addItem(QStringLiteral("Solid"), QStringLiteral("solid"));
        styleCombo->addItem(QStringLiteral("Dotted"), QStringLiteral("dotted"));
        styleCombo->addItem(QStringLiteral("Dashed"), QStringLiteral("dashed"));
        styleCombo->setCurrentIndex(qMax(0, styleCombo->findData(style->style)));
        styleCombo->setFixedHeight(setupControlHeight);
        styleCombo->setFocusPolicy(Qt::StrongFocus);
        styleCombo->setStyleSheet(comboStyle);
        styleCombo->setToolTip(QStringLiteral("Choose the chart line style"));
        styleCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        styleCombo->setFixedWidth(styleCombo->sizeHint().width() + qMax(8, qRound(screenH * 0.010)));
        addRow(QStringLiteral("Style"), styleCombo);

        auto *sizeCombo = new QComboBox(controls);
        sizeCombo->addItem(QStringLiteral("Thin"), QStringLiteral("thin"));
        sizeCombo->addItem(QStringLiteral("Medium"), QStringLiteral("medium"));
        sizeCombo->addItem(QStringLiteral("Thick"), QStringLiteral("thick"));
        sizeCombo->setCurrentIndex(qMax(0, sizeCombo->findData(style->size)));
        sizeCombo->setFixedHeight(setupControlHeight);
        sizeCombo->setFocusPolicy(Qt::StrongFocus);
        sizeCombo->setStyleSheet(comboStyle);
        sizeCombo->setToolTip(QStringLiteral("Choose the chart line thickness"));
        sizeCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        sizeCombo->setFixedWidth(sizeCombo->sizeHint().width() + qMax(8, qRound(screenH * 0.010)));
        addRow(QStringLiteral("Size"), sizeCombo);

        tabLayout->addWidget(controls, 0, Qt::AlignLeft | Qt::AlignTop);
        if (!extraHint.isEmpty()) {
            auto *note = new QLabel(extraHint, tab);
            note->setWordWrap(true);
            note->setStyleSheet(QStringLiteral("font-size:%1px;color:#8fa0b5;background:transparent;").arg(hintPx));
            tabLayout->addWidget(note);
        }
        tabLayout->addStretch(1);
        controls->setEnabled(style->enabled);
        connect(toggle, &QPushButton::toggled, &page, [this, style, controls, saveStyle](bool enabled) {
            style->enabled = enabled;
            controls->setEnabled(enabled);
            QString error;
            if (!saveStyle(*style, &error)) showAppError(this, QStringLiteral("Could not save chart settings"), error);
        });
        connect(styleCombo, qOverload<int>(&QComboBox::currentIndexChanged), &page, [this, style, styleCombo, saveStyle] {
            style->style = styleCombo->currentData().toString();
            QString error;
            if (!saveStyle(*style, &error)) showAppError(this, QStringLiteral("Could not save chart settings"), error);
        });
        connect(sizeCombo, qOverload<int>(&QComboBox::currentIndexChanged), &page, [this, style, sizeCombo, saveStyle] {
            style->size = sizeCombo->currentData().toString();
            QString error;
            if (!saveStyle(*style, &error)) showAppError(this, QStringLiteral("Could not save chart settings"), error);
        });
        QString iconPath = QStringLiteral(":/icons/chart.png");
        if (tabTitle == QStringLiteral("Power")) iconPath = QStringLiteral(":/icons/power.png");
        else if (tabTitle == QStringLiteral("HR")) iconPath = QStringLiteral(":/icons/heart.png");
        else if (tabTitle == QStringLiteral("HRV")) iconPath = QStringLiteral(":/icons/hrv.png");
        tabs->addTab(tab, QIcon(iconPath), tabTitle);
        col2TabOrder << toggle << colorHexEdit << paletteButton << styleCombo << sizeCombo;
    };

    addTelemetryTab(QStringLiteral("Power"), QStringLiteral("Show Watts"), QString(),
                    m_repository.powerLineStyle(),
                    [this](const TelemetryLineStyle &style, QString *error) {
                        return m_repository.setPowerLineStyle(style, error);
                    });
    addTelemetryTab(QStringLiteral("HR"), QStringLiteral("Show HR"), QString(),
                    m_repository.heartRateLineStyle(),
                    [this](const TelemetryLineStyle &style, QString *error) {
                        return m_repository.setHeartRateLineStyle(style, error);
                    });
    addTelemetryTab(QStringLiteral("HRV"), QStringLiteral("Show HRV"),
                    QStringLiteral("RR intervals are supported via BLE Heart Rate Service and compatible ANT+ Heart Rate Monitor profiles (data pages 0 and 4)."),
                    m_repository.hrvLineStyle(),
                    [this](const TelemetryLineStyle &style, QString *error) {
                        return m_repository.setHrvLineStyle(style, error);
                    });

    rightLayout->addWidget(tabs, 0, Qt::AlignTop);

    columns->addWidget(leftCol, 1, Qt::AlignTop);
    columns->addWidget(rightCol, 1, Qt::AlignTop);
    columns->addWidget(thirdCol, 1, Qt::AlignTop);
    // The shared fullscreen page starts with a stretch spacer; insert before it so
    // Setup content is top-aligned and fits cleanly on one page without scrolling.
    page.middleLayout()->insertWidget(0, card, 1);
    page.middleLayout()->setStretch(1, 0);

    auto *setup3dBtn = new QPushButton(QStringLiteral("3D Setup"), page.bottomZone());
    setup3dBtn->setIcon(QIcon(tintedIconPixmap(QStringLiteral(":/icons/button_3d_ready.png"), QSize(tabIconPx, tabIconPx))));
    setup3dBtn->setIconSize(QSize(tabIconPx, tabIconPx));
    setup3dBtn->setFixedHeight(setupControlHeight);
    setup3dBtn->setFocusPolicy(Qt::StrongFocus);
    setup3dBtn->setStyleSheet(QStringLiteral(
        "QPushButton{background:#0b0d10;color:white;border:1px solid rgba(101,216,255,110);border-radius:10px;padding:6px 18px;font-size:%1px;font-weight:700;}"
        "QPushButton:hover,QPushButton:focus{background:#185a80;border:2px solid #65d8ff;}")
        .arg(controlPx));
    connect(setup3dBtn, &QPushButton::clicked, &page, [this] { open3DSetup(); });

    auto *setupHelpBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_question.png"), page.metrics().buttonIconSize,
                                                  QStringLiteral("Setup help"), page.bottomZone());
    setupHelpBtn->setFocusPolicy(Qt::StrongFocus);
    setupHelpBtn->setAccessibleName(QStringLiteral("Setup help"));
    page.bottomBar()->addWidget(setup3dBtn);
    page.bottomBar()->addStretch(1);
    page.bottomBar()->addWidget(setupHelpBtn);

    QList<QWidget *> fullTabOrder;
    fullTabOrder << col1TabOrder << col2TabOrder << col3TabOrder << setup3dBtn << setupHelpBtn;
    if (auto *backBtn = page.topZone() ? page.topZone()->findChild<QPushButton *>() : nullptr) {
        fullTabOrder << backBtn;
    }
    for (int i = 1; i < fullTabOrder.size(); ++i) {
        QWidget::setTabOrder(fullTabOrder.at(i - 1), fullTabOrder.at(i));
    }
    page.setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(smoothingCombo));
    connect(setupHelpBtn, &QPushButton::clicked, &page, [&page] {
        const QList<GuideCardEntry> entries = {
            {
                QStringLiteral("#65d8ff"),
                QStringLiteral("Data Smoothing Interval"),
                QStringLiteral("Controls the trailing moving-average window (Disable, or 2–5 seconds; default 3 seconds) applied to live and historical Power, Heart Rate, and HRV chart traces. Smoothing affects visual presentation only — recorded 1 Hz samples, compliance calculations, and FIT exports always use raw telemetry."),
                QStringLiteral(":/icons/options_data_smoothing.png")
            },
            {
                QStringLiteral("#7ee0aa"),
                QStringLiteral("Audio Controls & Voice Coaching"),
                QStringLiteral("Audio coach toggles audible alerts when power or cadence deviates from target for 3 seconds. Voice coaching (requires Audio coach) speaks interval starts, 10-second warnings, 3-2-1 countdowns, hourly milestones, and power corrections using your selected language and installed system voice. Use Preview voice outside an activity to test."),
                QStringLiteral(":/icons/options_audio.png")
            },
            {
                QStringLiteral("#f5bd4f"),
                QStringLiteral("Telemetry Options (Power, HR, HRV)"),
                QStringLiteral("Configure whether Watts, Heart Rate, and HRV (RMSSD from RR intervals) traces are drawn on the workout chart, along with each trace's color, line style (Solid, Dotted, Dashed), and thickness (Thin, Medium, Thick). HRV requires a BLE HRS or ANT+ HR strap that broadcasts RR intervals."),
                QStringLiteral(":/icons/options_telemetry.png")
            },
            {
                QStringLiteral("#ff647c"),
                QStringLiteral("Training & Sensors (PowerMatch & Starter Workouts)"),
                QStringLiteral("PowerMatch uses a connected dedicated power meter (3s smoothed) to dynamically trim your smart trainer's ERG target at 1 Hz (±80 W max offset, ±3 W deadband, 5s freeze on target steps >10 W, and freeze when coasting), eliminating drivetrain loss and trainer drift.\n\nRestore starter workouts re-adds any missing built-in 'Kinetiqo:' training plans (FTP Ramp Test, 20-Minute FTP Test, Active Recovery, Zone 2, Sweet Spot, Threshold, and VO2max) without duplicating existing ones."),
                QStringLiteral(":/icons/options_sensor.png")
            }
        };
        showFullscreenGuidePage(&page, QStringLiteral(":/icons/button_question.png"), QStringLiteral("Setup Help"), entries);
    });

    page.execFullscreen();
    if (m_engine.snapshot().state != WorkoutSnapshot::State::Running) m_speech.stop();
}

void MainWindow::open3DSetup()
{
    QSettings settings;
    FullscreenAmbientPage page(this, QStringLiteral(":/icons/button_3d_ready.png"),
                               QStringLiteral("3D Setup"), [&page] { page.accept(); });
    const int screenH = page.metrics().screenH;
    const int controlPx = qMax(18, qRound(screenH * 0.025));
    const int labelPx = qMax(17, qRound(screenH * 0.023));
    const int hintPx = qMax(14, qRound(screenH * 0.018));
    const int controlH = qBound(42, qRound(screenH * 0.052), 56);
    const int comboItemH = qMax(36, qRound(screenH * 0.044));

    const QString comboStyle = QStringLiteral(
        "QComboBox{combobox-popup:0;background:#0b0d10;color:white;border:1px solid rgba(255,255,255,55);border-radius:10px;padding:6px 12px;font-size:%1px;}"
        "QComboBox::drop-down{border:none;width:32px;}"
        "QComboBox QAbstractItemView{background:#0b0d10;color:white;selection-background-color:#185a80;selection-color:#ffffff;border:2px solid #65d8ff;border-radius:10px;padding:4px;outline:0;}"
        "QComboBox QAbstractItemView::item{min-height:%2px;padding:6px 12px;border-radius:6px;color:#dce5f2;}"
        "QComboBox QAbstractItemView::item:selected,QComboBox QAbstractItemView::item:hover{background:#185a80;color:#ffffff;border:2px solid #65d8ff;}")
        .arg(controlPx).arg(comboItemH);

    auto *card = new QFrame(page.middleZone());
    card->setObjectName(QStringLiteral("setup3dCard"));
    card->setStyleSheet(QStringLiteral(
        "QFrame#setup3dCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
        .arg(qMax(12, qRound(screenH * 0.016))));
    auto *outer = new QVBoxLayout(card);
    outer->setContentsMargins(qMax(20, qRound(screenH * 0.032)), qMax(18, qRound(screenH * 0.026)),
                              qMax(20, qRound(screenH * 0.032)), qMax(18, qRound(screenH * 0.026)));
    outer->setSpacing(qMax(12, qRound(screenH * 0.016)));

    auto addComboRow = [&](const QString &title, QComboBox *combo) {
        auto *row = new QHBoxLayout();
        row->setSpacing(16);
        auto *lbl = new QLabel(title, card);
        lbl->setMinimumWidth(qMax(220, qRound(screenH * 0.30)));
        lbl->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:600;color:#e8edf5;background:transparent;").arg(labelPx));
        combo->setStyleSheet(comboStyle);
        combo->setFixedHeight(controlH);
        combo->setFocusPolicy(Qt::StrongFocus);
        combo->setMinimumWidth(qMax(240, qRound(screenH * 0.32)));
        row->addWidget(lbl, 0, Qt::AlignVCenter);
        row->addWidget(combo, 0, Qt::AlignVCenter);
        row->addStretch(1);
        outer->addLayout(row);
    };

    auto addToggleRow = [&](const QString &title, ToggleSwitch *toggle) {
        auto *row = new QHBoxLayout();
        row->setSpacing(16);
        auto *lbl = new QLabel(title, card);
        lbl->setMinimumWidth(qMax(220, qRound(screenH * 0.30)));
        lbl->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:600;color:#e8edf5;background:transparent;").arg(labelPx));
        row->addWidget(lbl, 0, Qt::AlignVCenter);
        row->addWidget(toggle, 0, Qt::AlignVCenter);
        row->addStretch(1);
        outer->addLayout(row);
    };

    auto *rendererCombo = new QComboBox(card);
    rendererCombo->addItem(QStringLiteral("Auto (Platform GPU Default)"), QStringLiteral("auto"));
    rendererCombo->addItem(QStringLiteral("Force GPU"), QStringLiteral("gpu"));
    rendererCombo->addItem(QStringLiteral("CPU Software Fallback"), QStringLiteral("cpu"));
    const QString savedRenderer = settings.value(QStringLiteral("terrain3d/renderer"), QStringLiteral("auto")).toString();
    rendererCombo->setCurrentIndex(qMax(0, rendererCombo->findData(savedRenderer)));
    addComboRow(QStringLiteral("Renderer Backend"), rendererCombo);
    connect(rendererCombo, qOverload<int>(&QComboBox::currentIndexChanged), &page, [rendererCombo](int) {
        QSettings s;
        s.setValue(QStringLiteral("terrain3d/renderer"), rendererCombo->currentData().toString());
    });

    auto *qualityCombo = new QComboBox(card);
    qualityCombo->addItem(QStringLiteral("Low (512 px, fast / TV)"), QStringLiteral("low"));
    qualityCombo->addItem(QStringLiteral("Balanced (1024 px)"), QStringLiteral("balanced"));
    qualityCombo->addItem(QStringLiteral("High (2048 px cap)"), QStringLiteral("high"));
    const QString savedQuality = settings.value(QStringLiteral("terrain3d/qualityPreset"), QStringLiteral("balanced")).toString();
    qualityCombo->setCurrentIndex(qMax(0, qualityCombo->findData(savedQuality)));
    addComboRow(QStringLiteral("Texture & Detail Quality"), qualityCombo);
    connect(qualityCombo, qOverload<int>(&QComboBox::currentIndexChanged), &page, [this, qualityCombo](int) {
        const QString val = qualityCombo->currentData().toString();
        QSettings s;
        s.setValue(QStringLiteral("terrain3d/qualityPreset"), val);
        if (m_activityPage && m_activityPage->terrainView()) m_activityPage->terrainView()->setQualityPreset(val);
    });

    auto *msaaCombo = new QComboBox(card);
    msaaCombo->addItem(QStringLiteral("Off (1× — fastest)"), 1);
    msaaCombo->addItem(QStringLiteral("2× MSAA"), 2);
    msaaCombo->addItem(QStringLiteral("4× MSAA (smooth edges)"), 4);
#if defined(Q_OS_ANDROID)
    const int defaultMsaa = 1;
#else
    const int defaultMsaa = 4;
#endif
    const int savedMsaa = settings.value(QStringLiteral("terrain3d/msaaSamples"), defaultMsaa).toInt();
    msaaCombo->setCurrentIndex(qMax(0, msaaCombo->findData(savedMsaa)));
    addComboRow(QStringLiteral("Anti-Aliasing (MSAA)"), msaaCombo);
    connect(msaaCombo, qOverload<int>(&QComboBox::currentIndexChanged), &page, [msaaCombo](int) {
        QSettings s;
        s.setValue(QStringLiteral("terrain3d/msaaSamples"), msaaCombo->currentData().toInt());
    });

    auto *normalCombo = new QComboBox(card);
    normalCombo->addItem(QStringLiteral("Auto (Off on TV / Low)"), QStringLiteral("auto"));
    normalCombo->addItem(QStringLiteral("On (Surface Relief)"), QStringLiteral("on"));
    normalCombo->addItem(QStringLiteral("Off (Lower GPU Load)"), QStringLiteral("off"));
    const QString savedNormal = settings.value(QStringLiteral("terrain3d/normalMaps"), QStringLiteral("auto")).toString();
    normalCombo->setCurrentIndex(qMax(0, normalCombo->findData(savedNormal)));
    addComboRow(QStringLiteral("Normal Mapping"), normalCombo);
    connect(normalCombo, qOverload<int>(&QComboBox::currentIndexChanged), &page, [this, normalCombo](int) {
        QSettings s;
        s.setValue(QStringLiteral("terrain3d/normalMaps"), normalCombo->currentData().toString());
        if (m_activityPage && m_activityPage->terrainView()) {
            m_activityPage->terrainView()->setQualityPreset(m_activityPage->terrainView()->qualityPreset());
        }
    });

    const int toggleSize = qMax(30, qRound(screenH * 0.036));
    auto *texturesToggle = new ToggleSwitch(toggleSize, card);
    texturesToggle->setChecked(settings.value(QStringLiteral("terrain3d/texturesEnabled"), true).toBool());
    addToggleRow(QStringLiteral("CC0 Photographic Textures"), texturesToggle);
    connect(texturesToggle, &ToggleSwitch::toggled, &page, [this](bool on) {
        QSettings s;
        s.setValue(QStringLiteral("terrain3d/texturesEnabled"), on);
        if (m_activityPage && m_activityPage->terrainView()) m_activityPage->terrainView()->setTexturesEnabled(on);
    });

    auto *atmoToggle = new ToggleSwitch(toggleSize, card);
    atmoToggle->setChecked(settings.value(QStringLiteral("terrain3d/atmosphereEnabled"), true).toBool());
    addToggleRow(QStringLiteral("Sky, Sun Glow & Haze"), atmoToggle);
    connect(atmoToggle, &ToggleSwitch::toggled, &page, [this](bool on) {
        QSettings s;
        s.setValue(QStringLiteral("terrain3d/atmosphereEnabled"), on);
        if (m_activityPage && m_activityPage->terrainView()) m_activityPage->terrainView()->setAtmosphereEnabled(on);
    });

    auto *hudToggle = new ToggleSwitch(toggleSize, card);
    hudToggle->setChecked(settings.value(QStringLiteral("terrain3d/showDiagnostics"), false).toBool());
    addToggleRow(QStringLiteral("Live GPU Diagnostics HUD"), hudToggle);
    connect(hudToggle, &ToggleSwitch::toggled, &page, [this](bool on) {
        QSettings s;
        s.setValue(QStringLiteral("terrain3d/showDiagnostics"), on);
        if (m_activityPage && m_activityPage->terrainView()) m_activityPage->terrainView()->setDiagnosticsEnabled(on);
    });

    const QString guard = settings.value(QStringLiteral("terrain3d/gpuBlockedByCrashGuard")).toString();
    auto *statusNote = new QLabel(
        guard.isEmpty()
            ? QStringLiteral("Renderer backend and MSAA changes apply next time a route 3D view opens.")
            : QStringLiteral("GPU crash guard active (%1) — clear below to retry GPU rendering.").arg(guard),
        card);
    statusNote->setWordWrap(true);
    statusNote->setStyleSheet(QStringLiteral("font-size:%1px;color:%2;background:transparent;")
        .arg(hintPx).arg(guard.isEmpty() ? QStringLiteral("#9fb3c8") : QStringLiteral("#f5bd4f")));
    outer->addWidget(statusNote);

    auto *resetGuardBtn = new QPushButton(QStringLiteral("Clear GPU Crash Guard"), card);
    resetGuardBtn->setFixedHeight(controlH);
    resetGuardBtn->setFocusPolicy(Qt::StrongFocus);
    resetGuardBtn->setVisible(!guard.isEmpty());
    resetGuardBtn->setStyleSheet(QStringLiteral(
        "QPushButton{background:#0b0d10;color:white;border:1px solid rgba(245,189,79,140);border-radius:10px;padding:6px 16px;font-size:%1px;font-weight:700;}"
        "QPushButton:hover,QPushButton:focus{background:#5a4518;border:2px solid #f5bd4f;}")
        .arg(labelPx));
    connect(resetGuardBtn, &QPushButton::clicked, &page, [statusNote, resetGuardBtn] {
        QSettings s;
        s.remove(QStringLiteral("terrain3d/gpuBlockedByCrashGuard"));
        s.remove(QStringLiteral("terrain3d/initPendingBackend"));
        statusNote->setText(QStringLiteral("GPU crash guard cleared. GPU rendering will retry next time a route opens."));
        statusNote->setStyleSheet(statusNote->styleSheet().replace(QStringLiteral("#f5bd4f"), QStringLiteral("#7ee0aa")));
        resetGuardBtn->setVisible(false);
    });
    outer->addWidget(resetGuardBtn, 0, Qt::AlignLeft);

    page.middleLayout()->addWidget(card, 0, Qt::AlignCenter);

    QList<QWidget *> order{rendererCombo, qualityCombo, msaaCombo, normalCombo,
                           texturesToggle, atmoToggle, hudToggle, resetGuardBtn};
    for (int i = 1; i < order.size(); ++i) QWidget::setTabOrder(order.at(i - 1), order.at(i));
    page.setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(rendererCombo));
    page.execFullscreen();
}

void MainWindow::openAppearance()
{
    FullscreenAmbientPage page(this, QStringLiteral(":/icons/button_appearance.png"),
                               QStringLiteral("Appearance"), [&page] { page.accept(); });
    {
        const FullscreenMetrics &pm = page.metrics();
        const int origMargin = qMax(18, (pm.screenW - pm.contentWidth) / 2);
        page.applyCompactDetailSpacing(qMax(18, qRound(origMargin * 0.85)), 24, qMax(92, qRound(pm.screenH * 0.14)));
    }
    const FullscreenMetrics &m = page.metrics();
    const int screenH = m.screenH;

    AmbientMorphSettings currentSettings = loadMorphingSettings();

    const int cardWidth = qMin(qRound(m.screenW * 0.82), qMax(820, m.contentWidth));
    const int cardRadius = qBound(24, qRound(m.maxMiddleHeight * 0.065), 40);
    const int cardPadX = qMax(24, qRound(screenH * 0.030));
    const int cardPadY = qMax(12, qRound(screenH * 0.016));
    const int sectionTitlePx = qMax(20, qRound(m.regularTextPx * 0.54));
    const int controlPx = qMax(16, qRound(screenH * 0.024));
    const int hintPx = qMax(14, qRound(screenH * 0.018));
    const int blobRowH = qBound(44, qRound((m.maxMiddleHeight - 280) / 3.2), 70);
    const int blobRowRadius = qMax(12, qRound(blobRowH * 0.22));
    const int controlH = qBound(34, blobRowH - 12, 50);
    const int controlRadius = qMax(10, qRound(controlH * 0.24));

    auto *card = new QFrame(page.middleZone());
    card->setObjectName(QStringLiteral("appearanceCard"));
    card->setFixedWidth(cardWidth);
    card->setStyleSheet(QString(
        "QFrame#appearanceCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
        .arg(cardRadius));

    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(cardPadX, cardPadY, cardPadX, cardPadY);
    cardLayout->setSpacing(qMax(8, qRound(screenH * 0.012)));

    // --- Section 0: Ambient Background Mode Switches ---
    auto *modeRow = new QHBoxLayout();
    modeRow->setSpacing(qMax(24, qRound(screenH * 0.032)));

    const int switchSize = qMax(28, qRound(screenH * 0.034));
    auto *ambientBgRow = new QVBoxLayout();
    ambientBgRow->setSpacing(2);
    auto *ambientBgTop = new QHBoxLayout();
    ambientBgTop->setSpacing(14);
    auto *ambientBgLbl = new QLabel(QStringLiteral("Ambient background"), card);
    ambientBgLbl->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:700;color:#ffffff;background:transparent;border:0;").arg(controlPx));
    auto *ambientBgToggle = new ToggleSwitch(switchSize, card);
    ambientBgToggle->setAccessibleName(QStringLiteral("Ambient background"));
    ambientBgToggle->setToolTip(QStringLiteral("Enable soft ambient clouds behind pages (disable for a solid black background on low-power devices)"));
    ambientBgToggle->setChecked(currentSettings.ambientEnabled);
    ambientBgTop->addWidget(ambientBgLbl);
    ambientBgTop->addWidget(ambientBgToggle);
    ambientBgTop->addStretch(1);
    auto *ambientBgDesc = new QLabel(QStringLiteral("Render soft clouds behind pages; disable for a pure black background on low-power devices."), card);
    ambientBgDesc->setWordWrap(true);
    ambientBgDesc->setStyleSheet(QStringLiteral("font-size:%1px;color:#8fa4ba;background:transparent;border:0;").arg(hintPx));
    ambientBgRow->addLayout(ambientBgTop);
    ambientBgRow->addWidget(ambientBgDesc);

    auto *animatedBgRow = new QVBoxLayout();
    animatedBgRow->setSpacing(2);
    auto *animatedBgTop = new QHBoxLayout();
    animatedBgTop->setSpacing(14);
    auto *animatedBgLbl = new QLabel(QStringLiteral("Animated ambient background"), card);
    animatedBgLbl->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:700;color:#ffffff;background:transparent;border:0;").arg(controlPx));
    auto *animatedBgToggle = new ToggleSwitch(switchSize, card);
    animatedBgToggle->setAccessibleName(QStringLiteral("Animated ambient background"));
    animatedBgToggle->setToolTip(QStringLiteral("Continuously drift and morph ambient clouds; when disabled, clouds remain static per page"));
    animatedBgToggle->setChecked(currentSettings.animatedEnabled);
    animatedBgToggle->setEnabled(currentSettings.ambientEnabled);
    animatedBgTop->addWidget(animatedBgLbl);
    animatedBgTop->addWidget(animatedBgToggle);
    animatedBgTop->addStretch(1);
    auto *animatedBgDesc = new QLabel(QStringLiteral("Continuously drift and morph clouds; when off, static clouds are placed per page."), card);
    animatedBgDesc->setWordWrap(true);
    animatedBgDesc->setStyleSheet(QStringLiteral("font-size:%1px;color:#8fa4ba;background:transparent;border:0;").arg(hintPx));
    animatedBgRow->addLayout(animatedBgTop);
    animatedBgRow->addWidget(animatedBgDesc);

    modeRow->addLayout(ambientBgRow, 1);
    modeRow->addLayout(animatedBgRow, 1);
    cardLayout->addLayout(modeRow);

    auto *modeDivider = new QFrame(card);
    modeDivider->setFixedHeight(1);
    modeDivider->setStyleSheet(QStringLiteral("background:rgba(255,255,255,24);border:0;"));
    cardLayout->addWidget(modeDivider);

    // --- Section 1: Background Darkness (Main Black Opacity) ---
    auto *darkHeader = new QVBoxLayout();
    darkHeader->setSpacing(4);
    auto *darkTitle = new QLabel(QStringLiteral("Background Darkness"), card);
    darkTitle->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    auto *darkDesc = new QLabel(QStringLiteral("Main black opacity over the morphing clouds (80% default, 100% total black)."), card);
    darkDesc->setWordWrap(true);
    darkDesc->setStyleSheet(QStringLiteral("font-size:%1px;color:#8fa4ba;background:transparent;border:0;").arg(hintPx));
    darkHeader->addWidget(darkTitle);
    darkHeader->addWidget(darkDesc);
    cardLayout->addLayout(darkHeader);

    auto *darkRow = new QHBoxLayout();
    darkRow->setSpacing(qMax(16, qRound(screenH * 0.020)));

    auto *blackOpacitySlider = new QSlider(Qt::Horizontal, card);
    blackOpacitySlider->setRange(0, 100);
    blackOpacitySlider->setValue(currentSettings.blackOpacityPct);
    blackOpacitySlider->setFocusPolicy(Qt::StrongFocus);
    blackOpacitySlider->setAccessibleName(QStringLiteral("Background darkness"));
    blackOpacitySlider->setToolTip(QStringLiteral("Adjust main black opacity (0% brightest, 100% total black)"));
    blackOpacitySlider->setFixedHeight(qMax(30, qRound(screenH * 0.036)));
    blackOpacitySlider->setStyleSheet(QStringLiteral(
        "QSlider{background:transparent;}"
        "QSlider::groove:horizontal{background:#0b0d10;border:1px solid rgba(255,255,255,55);border-radius:6px;height:10px;}"
        "QSlider::handle:horizontal{background:#65d8ff;border:1px solid rgba(255,255,255,100);border-radius:10px;width:20px;margin:-6px 0;}"
        "QSlider::sub-page:horizontal{background:#185a80;border-radius:6px;}"));

    auto *blackOpacitySpin = new ProfileSpinBox(card);
    blackOpacitySpin->setRange(0, 100);
    blackOpacitySpin->setSuffix(QStringLiteral(" %"));
    blackOpacitySpin->setValue(currentSettings.blackOpacityPct);
    blackOpacitySpin->setFocusPolicy(Qt::StrongFocus);
    blackOpacitySpin->setAccessibleName(QStringLiteral("Background darkness percent"));
    blackOpacitySpin->setToolTip(QStringLiteral("Enter main black opacity percentage (0–100%)"));
    blackOpacitySpin->setFixedSize(qMax(130, qRound(cardWidth * 0.14)), controlH);
    blackOpacitySpin->setStyleSheet(makeProfileSpinBoxStyle(
        controlPx, QStringLiteral("#65d8ff"), controlH, controlRadius, 26, 12,
        QStringLiteral("rgba(12,15,20,190)"),
        QStringLiteral("rgba(255,255,255,48)"),
        QStringLiteral("rgba(18,22,30,220)")));

    darkRow->addWidget(blackOpacitySlider, 1);
    darkRow->addWidget(blackOpacitySpin);
    cardLayout->addLayout(darkRow);

    // Subtle divider
    auto *divider = new QFrame(card);
    divider->setFixedHeight(1);
    divider->setStyleSheet(QStringLiteral("background:rgba(255,255,255,24);border:0;"));
    cardLayout->addWidget(divider);

    // --- Section 2: Morphing Clouds (3 Blobs, one row per blob) ---
    auto *blobsHeader = new QVBoxLayout();
    blobsHeader->setSpacing(4);
    auto *blobsTitle = new QLabel(QStringLiteral("Morphing Clouds"), card);
    blobsTitle->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    auto *blobsDesc = new QLabel(QStringLiteral("Configure the color and intensity of each drifting background cloud."), card);
    blobsDesc->setWordWrap(true);
    blobsDesc->setStyleSheet(QStringLiteral("font-size:%1px;color:#8fa4ba;background:transparent;border:0;").arg(hintPx));
    blobsHeader->addWidget(blobsTitle);
    blobsHeader->addWidget(blobsDesc);
    cardLayout->addLayout(blobsHeader);

    struct BlobUiRefs {
        QFrame *rowFrame = nullptr;
        QFrame *stripe = nullptr;
        QLabel *tagLabel = nullptr;
        QLineEdit *hexEdit = nullptr;
        QPushButton *paletteBtn = nullptr;
        ProfileSpinBox *intensitySpin = nullptr;
    };
    std::array<BlobUiRefs, 3> blobUi{};
    const QStringList blobNames = {
        QStringLiteral("Blob 1"),
        QStringLiteral("Blob 2"),
        QStringLiteral("Blob 3")
    };
    const QStringList blobRoles = {
        QStringLiteral("Primary"),
        QStringLiteral("Secondary"),
        QStringLiteral("Tertiary")
    };

    auto *statusLabel = new QLabel(QStringLiteral("Changes apply immediately and are saved automatically."), page.bottomZone());
    statusLabel->setStyleSheet(QStringLiteral("font-size:%1px;color:#8fa4ba;background:transparent;").arg(hintPx));

    auto applyAndSave = [this, &currentSettings, statusLabel](const QString &statusMsg = QStringLiteral("Saved")) {
        QString error;
        if (!saveMorphingSettings(currentSettings, &error)) {
            showAppError(this, QStringLiteral("Could not save appearance settings"), error);
            return false;
        }
        statusLabel->setText(statusMsg);
        return true;
    };

    auto updateBlobRowVisuals = [&](int index, const QString &hex) {
        QColor c(hex);
        if (!c.isValid()) c = QColor(AmbientMorphSettings().blobs[index].colorHex);
        const QString normalizedHex = c.name(QColor::HexRgb).toUpper();
        auto &ui = blobUi[index];

        ui.rowFrame->setStyleSheet(QString(
            "QFrame#blobRow{background:rgba(%1,%2,%3,20);border:1px solid rgba(%1,%2,%3,82);border-radius:%4px;}"
            "QFrame#blobRow:hover{background:rgba(%1,%2,%3,34);border:1px solid rgba(%1,%2,%3,175);}")
            .arg(c.red()).arg(c.green()).arg(c.blue()).arg(blobRowRadius));
        ui.stripe->setStyleSheet(QStringLiteral("background:%1;border-radius:3px;border:0;").arg(normalizedHex));
        ui.tagLabel->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:600;color:%2;background:transparent;border:0;")
                                       .arg(hintPx).arg(normalizedHex));
        ui.paletteBtn->setStyleSheet(QStringLiteral(
            "QPushButton{background:%1;border:1px solid rgba(255,255,255,95);border-radius:%2px;padding:0;}"
            "QPushButton:hover{border:2px solid white;}")
            .arg(normalizedHex).arg(controlRadius));
        ui.intensitySpin->setStyleSheet(makeProfileSpinBoxStyle(
            controlPx, normalizedHex, controlH, controlRadius, 24, 10,
            QStringLiteral("rgba(12,15,20,190)"),
            QString("rgba(%1,%2,%3,115)").arg(c.red()).arg(c.green()).arg(c.blue()),
            QStringLiteral("rgba(18,22,30,220)")));
    };

    QList<QWidget *> tabOrder;
    tabOrder << ambientBgToggle << animatedBgToggle << blackOpacitySlider << blackOpacitySpin;

    const int paletteIconSize = qMax(24, qRound(controlPx * 1.2));
    const int hexEditWidth = qMax(124, qRound(cardWidth * 0.14));
    const int spinWidth = qMax(124, qRound(cardWidth * 0.135));

    for (int i = 0; i < 3; ++i) {
        auto *rowFrame = new QFrame(card);
        rowFrame->setObjectName(QStringLiteral("blobRow"));
        rowFrame->setFixedHeight(blobRowH);
        auto *rl = new QHBoxLayout(rowFrame);
        rl->setContentsMargins(14, 6, 14, 6);
        rl->setSpacing(qMax(12, qRound(screenH * 0.014)));

        auto *stripe = new QFrame(rowFrame);
        stripe->setFixedSize(6, qMax(24, blobRowH - 22));

        auto *nameLbl = new QLabel(blobNames[i], rowFrame);
        nameLbl->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:700;color:#f3f6fc;background:transparent;border:0;").arg(controlPx));

        auto *tagLbl = new QLabel(blobRoles[i], rowFrame);

        auto *hexEdit = new QLineEdit(currentSettings.blobs[i].colorHex.toUpper(), rowFrame);
        hexEdit->setMaxLength(7);
        hexEdit->setFixedSize(hexEditWidth, controlH);
        hexEdit->setFocusPolicy(Qt::StrongFocus);
        hexEdit->setAccessibleName(QStringLiteral("%1 hex color").arg(blobNames[i]));
        hexEdit->setToolTip(QStringLiteral("Enter a hexadecimal color such as #124DA5"));
        hexEdit->setPlaceholderText(QStringLiteral("#RRGGBB"));
        hexEdit->setStyleSheet(QStringLiteral(
            "QLineEdit{background:#0b0d10;color:white;border:1px solid rgba(255,255,255,55);border-radius:%1px;padding:0 12px;font-size:%2px;font-weight:700;}")
            .arg(controlRadius).arg(controlPx));

        auto *paletteBtn = makeFullscreenIconButton(QString(), paletteIconSize,
                                                    QStringLiteral("Pick %1 color").arg(blobNames[i]), rowFrame);
        paletteBtn->setIcon(QIcon(paletteIconPixmap(QSize(paletteIconSize, paletteIconSize))));
        paletteBtn->setFixedSize(controlH, controlH);
        paletteBtn->setFocusPolicy(Qt::StrongFocus);
        paletteBtn->setAccessibleName(QStringLiteral("Open %1 color picker").arg(blobNames[i]));

        auto *intensityLbl = new QLabel(QStringLiteral("Intensity"), rowFrame);
        intensityLbl->setStyleSheet(QStringLiteral("font-size:%1px;font-weight:600;color:#b9c3d0;background:transparent;border:0;").arg(hintPx));

        auto *intensitySpin = new ProfileSpinBox(rowFrame);
        intensitySpin->setRange(0, 100);
        intensitySpin->setSuffix(QStringLiteral(" %"));
        intensitySpin->setValue(currentSettings.blobs[i].intensityPct);
        intensitySpin->setFixedSize(spinWidth, controlH);
        intensitySpin->setFocusPolicy(Qt::StrongFocus);
        intensitySpin->setAccessibleName(QStringLiteral("%1 intensity percent").arg(blobNames[i]));
        intensitySpin->setToolTip(QStringLiteral("Adjust %1 intensity (0–100%)").arg(blobNames[i]));

        rl->addWidget(stripe);
        rl->addWidget(nameLbl);
        rl->addWidget(tagLbl);
        rl->addStretch(1);
        rl->addWidget(hexEdit);
        rl->addWidget(paletteBtn);
        rl->addSpacing(qMax(8, qRound(screenH * 0.012)));
        rl->addWidget(intensityLbl);
        rl->addWidget(intensitySpin);

        cardLayout->addWidget(rowFrame);

        blobUi[i] = {rowFrame, stripe, tagLbl, hexEdit, paletteBtn, intensitySpin};
        updateBlobRowVisuals(i, currentSettings.blobs[i].colorHex);
        tabOrder << hexEdit << paletteBtn << intensitySpin;

        auto commitColor = [&, i](const QColor &chosen) {
            if (!chosen.isValid()) {
                blobUi[i].hexEdit->setText(currentSettings.blobs[i].colorHex.toUpper());
                return;
            }
            const QString normalized = chosen.name(QColor::HexRgb).toUpper();
            currentSettings.blobs[i].colorHex = normalized;
            {
                const QSignalBlocker blocker(blobUi[i].hexEdit);
                blobUi[i].hexEdit->setText(normalized);
            }
            updateBlobRowVisuals(i, normalized);
            applyAndSave(QStringLiteral("%1 color updated.").arg(blobNames[i]));
        };

        connect(hexEdit, &QLineEdit::editingFinished, &page, [&, i, commitColor] {
            commitColor(QColor(blobUi[i].hexEdit->text().trimmed()));
        });
        connect(hexEdit, &QLineEdit::returnPressed, &page, [&, i, commitColor] {
            commitColor(QColor(blobUi[i].hexEdit->text().trimmed()));
        });
        connect(paletteBtn, &QPushButton::clicked, &page, [&, i, commitColor] {
            ColorPickerDialog picker(QColor(currentSettings.blobs[i].colorHex),
                                     QStringLiteral("%1 color").arg(blobNames[i]), &page);
            if (picker.exec() == QDialog::Accepted) {
                commitColor(picker.selectedColor());
            }
        });
        connect(intensitySpin, qOverload<int>(&QSpinBox::valueChanged), &page, [&, i](int value) {
            currentSettings.blobs[i].intensityPct = value;
            applyAndSave(QStringLiteral("%1 intensity set to %2%.").arg(blobNames[i]).arg(value));
        });
    }

    // Connect Black Opacity Slider <-> SpinBox bidirectionally
    connect(blackOpacitySlider, &QSlider::valueChanged, &page, [&](int value) {
        {
            const QSignalBlocker blocker(blackOpacitySpin);
            blackOpacitySpin->setValue(value);
        }
        currentSettings.blackOpacityPct = value;
        applyAndSave(QStringLiteral("Background darkness set to %1%.").arg(value));
    });
    connect(blackOpacitySpin, qOverload<int>(&QSpinBox::valueChanged), &page, [&](int value) {
        {
            const QSignalBlocker blocker(blackOpacitySlider);
            blackOpacitySlider->setValue(value);
        }
        currentSettings.blackOpacityPct = value;
        applyAndSave(QStringLiteral("Background darkness set to %1%.").arg(value));
    });

    page.middleLayout()->addWidget(card, 0, Qt::AlignHCenter);
    page.middleLayout()->addStretch(1);

    // Bottom bar: status on the left, Reset + Help on the right
    auto *resetBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_reload.png"),
                                              m.buttonIconSize,
                                              QStringLiteral("Reset appearance to defaults"),
                                              page.bottomZone());
    resetBtn->setFocusPolicy(Qt::StrongFocus);
    resetBtn->setAccessibleName(QStringLiteral("Reset appearance to defaults"));

    auto *helpBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_question.png"),
                                             m.buttonIconSize,
                                             QStringLiteral("Appearance help"),
                                             page.bottomZone());
    helpBtn->setFocusPolicy(Qt::StrongFocus);
    helpBtn->setAccessibleName(QStringLiteral("Appearance help"));

    page.bottomBar()->addWidget(statusLabel, 1, Qt::AlignLeft | Qt::AlignVCenter);
    page.bottomBar()->addWidget(resetBtn);
    page.bottomBar()->addWidget(helpBtn);

    connect(ambientBgToggle, &QPushButton::toggled, &page, [&](bool enabled) {
        currentSettings.ambientEnabled = enabled;
        animatedBgToggle->setEnabled(enabled);
        applyAndSave(enabled ? QStringLiteral("Ambient background enabled.")
                             : QStringLiteral("Ambient background disabled (solid black)."));
    });
    connect(animatedBgToggle, &QPushButton::toggled, &page, [&](bool enabled) {
        currentSettings.animatedEnabled = enabled;
        applyAndSave(enabled ? QStringLiteral("Animated ambient background enabled.")
                             : QStringLiteral("Static ambient clouds enabled."));
    });

    connect(resetBtn, &QPushButton::clicked, &page, [&] {
        currentSettings = AmbientMorphSettings{};
        {
            const QSignalBlocker bAmb(ambientBgToggle);
            const QSignalBlocker bAnim(animatedBgToggle);
            ambientBgToggle->setChecked(currentSettings.ambientEnabled);
            animatedBgToggle->setChecked(currentSettings.animatedEnabled);
            animatedBgToggle->setEnabled(currentSettings.ambientEnabled);
        }
        {
            const QSignalBlocker b1(blackOpacitySlider);
            const QSignalBlocker b2(blackOpacitySpin);
            blackOpacitySlider->setValue(currentSettings.blackOpacityPct);
            blackOpacitySpin->setValue(currentSettings.blackOpacityPct);
        }
        for (int i = 0; i < 3; ++i) {
            const QSignalBlocker bHex(blobUi[i].hexEdit);
            const QSignalBlocker bInt(blobUi[i].intensitySpin);
            blobUi[i].hexEdit->setText(currentSettings.blobs[i].colorHex.toUpper());
            blobUi[i].intensitySpin->setValue(currentSettings.blobs[i].intensityPct);
            updateBlobRowVisuals(i, currentSettings.blobs[i].colorHex);
        }
        applyAndSave(QStringLiteral("Default appearance restored."));
    });

    connect(helpBtn, &QPushButton::clicked, &page, [&page] {
        const QList<GuideCardEntry> entries = {
            {
                QStringLiteral("#65d8ff"),
                QStringLiteral("Background Darkness"),
                QStringLiteral("Main black opacity controls how dark the ambient background appears across all screens. 80% is the default Kinetiqo look, 0% shows the clouds at maximum brightness, and 100% makes the background pure black."),
                QStringLiteral(":/icons/button_appearance.png")
            },
            {
                QStringLiteral("#7ee0aa"),
                QStringLiteral("Morphing Clouds (3 Blobs)"),
                QStringLiteral("Each row controls one drifting ambient cloud. Enter a #RRGGBB hex color or open the color picker, and set its intensity from 0% to 100%. All changes apply live and are saved to the database."),
                QStringLiteral(":/icons/smooth_small.png")
            },
            {
                QStringLiteral("#f5c451"),
                QStringLiteral("Reset to Defaults"),
                QStringLiteral("Use the Reset button in the bottom-right corner to restore the default 80% darkness and original three cloud colors at 100% intensity."),
                QStringLiteral(":/icons/button_reload.png")
            }
        };
        showFullscreenGuidePage(&page, QStringLiteral(":/icons/button_question.png"),
                                QStringLiteral("Appearance Help"), entries);
    });

    tabOrder << resetBtn << helpBtn;
    if (auto *backBtn = page.topZone() ? page.topZone()->findChild<QPushButton *>() : nullptr) {
        tabOrder << backBtn;
    }
    for (int i = 1; i < tabOrder.size(); ++i) {
        QWidget::setTabOrder(tabOrder.at(i - 1), tabOrder.at(i));
    }
    page.setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(blackOpacitySlider));

    page.execFullscreen();
}

void MainWindow::openDeviceSetup()
{
    FullscreenAmbientPage dialog(this, QStringLiteral(":/icons/button_device_setup.png"), QStringLiteral("Device setup"),
                                 [&dialog] { dialog.accept(); });
    const FullscreenMetrics &m = dialog.metrics();

    const QString roles[] = {"Heart rate", "Cadence", "Power meter", "Trainer"};
    const QString roleIcons[] = {":/icons/heart.png", ":/icons/cadence.png", ":/icons/power.png", ":/icons/trainer.png"};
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
        card->setToolTip(QString("%1 — press OK to choose a device").arg(roles[i]));
        card->setAccessibleName(roles[i]);
        card->setAccessibleDescription(QString("Open the device list for %1").arg(roles[i]));
        card->setFocusPolicy(Qt::StrongFocus);
        card->setStyleSheet(cardStyle(QStringLiteral("1px solid rgba(255,255,255,38)"), accents[i]));
        card->setProperty("tvFocusRadius", cardRadius);
        if (i == 0)
            dialog.setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(card));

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
        stateLabels[i] = new QLabel("Not connected\nPress OK to choose a device", card);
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
    status->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    status->setMaximumHeight(qMax(44, m.bottomSafeHeight - 28));
    status->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(statusFontPx));
    auto setStatusText = [status, &m](const QString &rawText) {
        const QString clean = rawText.simplified();
        status->setToolTip(clean);
        QFont f = status->font();
        f.setPixelSize(qMax(18, qRound(m.screenH * 0.028)));
        const int fallbackW = qMax(260, m.contentWidth - (m.buttonIconSize * 4 + 18 * 5 + 80));
        const int availW = qMax(220, status->width() > 100 ? status->width() - 8 : fallbackW);
        QTextLayout layout(clean, f);
        layout.beginLayout();
        QTextLine line1 = layout.createLine();
        if (!line1.isValid()) {
            layout.endLayout();
            status->setText(clean);
            return;
        }
        line1.setLineWidth(availW);
        const int line1End = line1.textStart() + line1.textLength();
        if (line1End >= clean.size()) {
            layout.endLayout();
            status->setText(clean);
            return;
        }
        QTextLine line2 = layout.createLine();
        layout.endLayout();
        const QString rest = clean.mid(line1End).trimmed();
        const QFontMetrics fm(f);
        const QString elidedLine2 = fm.elidedText(rest, Qt::ElideRight, availW);
        status->setText(clean.left(line1End).trimmed() + QLatin1Char('\n') + elidedLine2);
    };
    auto *cancel = new QPushButton("Cancel connection", dialog.bottomZone());
    cancel->setStyleSheet("QPushButton{background:rgba(28,28,28,210);color:#f3f6fc;border:1px solid rgba(255,255,255,50);border-radius:14px;padding:10px 18px;font-weight:700;} QPushButton:hover{border-color:#ff647c;}");
    cancel->hide();

    auto *btBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_bluetooth.png"), m.buttonIconSize, QString(), dialog.bottomZone());
    auto *antBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_ant.png"), m.buttonIconSize, QString(), dialog.bottomZone());
    auto *adaptersBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_settings.png"), m.buttonIconSize, QStringLiteral("Show Bluetooth & ANT+ adapters"), dialog.bottomZone());
    auto *helpBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_question.png"), m.buttonIconSize, QStringLiteral("Connectivity help & troubleshooting"), dialog.bottomZone());

    auto refreshProtocolButtons = [&] {
        applyProtocolButtonState(
            btBtn, QStringLiteral(":/icons/button_bluetooth.png"), m.buttonIconSize,
            m_sensors.bluetoothState(), QStringLiteral("Bluetooth"),
            QStringLiteral("Bluetooth is not supported or turned off on this system"));
        const QString antUnavailableReason = m_sensors.antPlusUnsupportedReason().isEmpty()
            ? QStringLiteral("ANT+ is not supported (no ANT+ USB receiver detected)")
            : m_sensors.antPlusUnsupportedReason();
        applyProtocolButtonState(
            antBtn, QStringLiteral(":/icons/button_ant.png"), m.buttonIconSize,
            m_sensors.antPlusState(), QStringLiteral("ANT+"),
            antUnavailableReason);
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
            cardIconLabels[0]->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(cardIconSize, cardIconSize), QColor("#ff4f6d")));
            auto *glow = new QGraphicsDropShadowEffect(cardIconLabels[0]);
            glow->setBlurRadius(24);
            glow->setOffset(0, 0);
            glow->setColor(QColor(255, 79, 109, 230));
            cardIconLabels[0]->setGraphicsEffect(glow);
        } else {
            const QColor restColor = (currentHrBpm > 0) ? QColor("#8f4452") : QColor("#ffffff");
            cardIconLabels[0]->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/heart.png"), QSize(cardIconSize, cardIconSize), restColor));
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

    auto hrSamples = std::make_shared<QList<QPair<qint64, int>>>();
    auto refreshValues = [&, hrSamples](const WorkoutTelemetry &t) {
        int displayedHrBpm = 0;
        if (t.heartRateAvailable && t.heartRateBpm > 0) {
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            hrSamples->append(qMakePair(nowMs, t.heartRateBpm));
            while (!hrSamples->isEmpty() && nowMs - hrSamples->first().first > 2000)
                hrSamples->removeFirst();
            int total = 0;
            for (const auto &sample : *hrSamples) total += sample.second;
            displayedHrBpm = hrSamples->isEmpty() ? t.heartRateBpm : qRound(double(total) / hrSamples->size());
        } else {
            hrSamples->clear();
        }
        const bool connected[] = {
            m_sensors.hasConnectedRole(keys[0]) || t.heartRateAvailable,
            m_sensors.hasConnectedRole(keys[1]) || t.cadenceAvailable,
            m_sensors.hasConnectedRole(keys[2]) || t.powerAvailable,
            m_sensors.hasConnectedRole(keys[3])
        };
        const QString numbers[] = {
            t.heartRateAvailable ? QString::number(displayedHrBpm) : (connected[0] ? QStringLiteral("0") : QString()),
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
                stateLabels[i]->setText(hint.isEmpty() ? QStringLiteral("Not connected\nPress OK to choose a device") : hint);
                stateLabels[i]->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;border:0;").arg(stateFontPx));
            }
            cards[i]->setStyleSheet(cardStyle(
                connected[i] ? QString("2px solid %1").arg(accents[i]) : QStringLiteral("1px solid rgba(255,255,255,38)"),
                accents[i]));
        }
        cancel->setVisible(anyConnecting);

        if (t.heartRateAvailable && displayedHrBpm > 0) {
            currentHrBpm = qBound(30, displayedHrBpm, 220);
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
    connect(&m_sensors, &SensorManager::statusChanged, &dialog, [setStatusText](const QString &s) {
        setStatusText(s);
    });
    connect(cancel, &QPushButton::clicked, &dialog, [this, setStatusText] {
        m_sensors.disconnectAll();
        setStatusText(QStringLiteral("Connection cancelled"));
    });
    connect(btBtn, &QPushButton::clicked, &dialog, [this, setStatusText] {
        ProtocolState state = m_sensors.bluetoothState();
        if (state == ProtocolState::Unsupported) {
            m_sensors.refreshProtocolSupport();
            state = m_sensors.bluetoothState();
            if (state == ProtocolState::Unsupported) {
                setStatusText(QStringLiteral("Bluetooth is not supported or turned off on this system"));
                return;
            }
        }
        if (state == ProtocolState::Disabled) {
            m_sensors.setBluetoothEnabled(true);
        } else {
            m_sensors.setBluetoothEnabled(false);
        }
    });

    connect(antBtn, &QPushButton::clicked, &dialog, [this, setStatusText] {
        const ProtocolState state = m_sensors.antPlusState();
        if (state == ProtocolState::Unsupported) {
            m_sensors.refreshProtocolSupport();
            setStatusText(m_sensors.antPlusUnsupportedReason().isEmpty()
                ? QStringLiteral("ANT+ is not supported (no ANT+ USB receiver detected)")
                : m_sensors.antPlusUnsupportedReason());
            return;
        }
        if (state == ProtocolState::Disabled) {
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
        const QList<GuideCardEntry> entries = {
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
        showFullscreenGuidePage(&dialog, QStringLiteral(":/icons/settings.png"), QStringLiteral("Connectivity help"), entries);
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
        rescanBtn->setFocusPolicy(Qt::StrongFocus);
        rescanBtn->setAccessibleName(QStringLiteral("Rescan devices"));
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

        QString lastRenderSignature;
        auto rebuildRows=[&]{
            const auto sensors=m_sensors.discoveredSensors(keys[i]);
            const bool anyProtocolActive = (m_sensors.bluetoothState() == ProtocolState::Active) ||
                                           (m_sensors.antPlusState() == ProtocolState::Active);
            QString signature;
            if (sensors.isEmpty()) {
                signature = anyProtocolActive ? QStringLiteral("EMPTY:SCAN") : QStringLiteral("EMPTY:IDLE");
            } else {
                for (const auto &s : sensors) {
                    signature += QString("%1|%2|%3|%4|%5;")
                        .arg(s.protocol, s.id)
                        .arg(s.connected ? 1 : 0)
                        .arg(s.connecting ? 1 : 0)
                        .arg(s.signalBars);
                }
            }
            if (signature == lastRenderSignature) return;
            lastRenderSignature = signature;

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
            if(sensors.isEmpty()) {
                scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                const int emptyHeight = qMin(pm.maxMiddleHeight, qMax(rowHeight + 24, qRound(pm.headerFontPx * 1.7)));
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
                row->setFocusPolicy(Qt::StrongFocus);
                row->setProperty("tvFocusableControl", true);
                row->setToolTip(QStringLiteral("Device row — press OK to connect or disconnect"));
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

                // The row is a visual container, not a separate tab stop.
                // Only its connect/disconnect button participates in focus order.
                row->setFocusPolicy(Qt::NoFocus);
                auto *pairBtn = makeFullscreenIconButton(QString(), actionIconSize, QString(), row);
                pairBtn->setFocusPolicy(Qt::StrongFocus);
                pairBtn->setAccessibleName(QStringLiteral("Connect or disconnect %1").arg(sensor.displayName));
                if(sensor.connected) {
                    pairBtn->setIcon(QIcon(tintedIconPixmap(":/icons/plug_connected.png",QSize(actionIconSize,actionIconSize),QColor("#69ff94"))));
                    auto *glow=new QGraphicsDropShadowEffect(pairBtn);
                    glow->setBlurRadius(28);
                    glow->setOffset(0,0);
                    glow->setColor(QColor(105,255,148,235));
                    pairBtn->setGraphicsEffect(glow);
                    pairBtn->setToolTip("Connected — press OK to disconnect");
                } else if(sensor.connecting) {
                    applyConnectingIcon(pairBtn,blinkBright);
                    pairBtn->setEnabled(false);
                    pairBtn->setToolTip("Connecting…");
                    connectingButtons.append(pairBtn);
                } else {
                    pairBtn->setIcon(QIcon(":/icons/add.png"));
                    pairBtn->setToolTip("Press OK to connect this device");
                }

                connect(pairBtn,&QPushButton::clicked,&picker,[&,sensor,i]{
                    if(sensor.connected) {
                        m_sensors.disconnectSensorById(sensor.protocol,sensor.id);
                        m_sensors.clearRememberedRole(keys[i]);
                        stateLabels[i]->setText("Not connected\nPress OK to choose a device");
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
                auto *rowReturn = new QShortcut(QKeySequence(Qt::Key_Return), row, nullptr, nullptr, Qt::WidgetShortcut);
                auto *rowEnter = new QShortcut(QKeySequence(Qt::Key_Enter), row, nullptr, nullptr, Qt::WidgetShortcut);
                auto *rowSelect = new QShortcut(QKeySequence(Qt::Key_Select), row, nullptr, nullptr, Qt::WidgetShortcut);
                connect(rowReturn, &QShortcut::activated, pairBtn, &QPushButton::click);
                connect(rowEnter, &QShortcut::activated, pairBtn, &QPushButton::click);
                connect(rowSelect, &QShortcut::activated, pairBtn, &QPushButton::click);
                rowsLayout->addWidget(row);
            }
            if(!connectingButtons.isEmpty()) blinkTimer->start();
            const bool forceScrollbar=sensors.size()>=kScrollbarThreshold;
            scroll->setVerticalScrollBarPolicy(forceScrollbar?Qt::ScrollBarAlwaysOn:Qt::ScrollBarAsNeeded);
            const int contentHeight=static_cast<int>(sensors.size())*(rowHeight+rowSpacing)-rowSpacing;
            scroll->setFixedHeight(qBound(rowHeight,contentHeight,pm.maxMiddleHeight));
        };

        connect(rescanBtn,&QPushButton::clicked,&picker,[&]{
            lastRenderSignature.clear();
            m_sensors.startDiscovery(true);
            if(!m_sensors.isAntPlusRunning()) {
                m_sensors.startAntPlusDiscovery(false);
            }
            rebuildRows();
        });

        connect(&m_sensors,&SensorManager::devicesChanged,&picker,[&](const QStringList &){rebuildRows();});
        connect(&m_sensors,&SensorManager::antPlusDevicesChanged,&picker,[&](const QStringList &){rebuildRows();});
        connect(&m_sensors,&SensorManager::sensorStateChanged,&picker,[&]{rebuildRows();});
        connect(&m_sensors,&SensorManager::telemetryChanged,&picker,updateLiveReadouts);

        rebuildRows();
        m_sensors.setSensorPickerOpen(true);
        if(!m_sensors.isAntPlusRunning()) {
            m_sensors.startAntPlusDiscovery(false);
        }
        picker.execFullscreen();
        m_sensors.setSensorPickerOpen(false);
    });
    m_sensors.refreshProtocolSupport();
    m_sensors.resetAutoConnectHistory(true);
    refreshProtocolButtons();
    refreshValues(m_engine.snapshot().telemetry);
    m_sensors.startDiscovery(false);
    if(!m_sensors.isAntPlusRunning()) m_sensors.startAntPlusDiscovery(false);
    dialog.execFullscreen();
    m_sensors.stopDiscovery();
}

static void setTableActionCell(QTableWidget *table,
                               int row,
                               int col,
                               const QString &iconPath,
                               int iconSize,
                               const QString &tip,
                               const std::function<void()> &onClick,
                               const QColor &tint = QColor(),
                               int rightMargin = 0)
{
    auto *host = new QWidget(table);
    host->setAttribute(Qt::WA_TranslucentBackground);
    host->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *layout = new QHBoxLayout(host);
    layout->setContentsMargins(0, 0, rightMargin, 0);
    layout->setAlignment(Qt::AlignCenter);
    auto *btn = makeFullscreenIconButton(iconPath, iconSize, tip, host);
    if (iconPath == QStringLiteral(":/icons/eye.png")) {
        btn->setIcon(QIcon(eyeIconPixmap(QSize(iconSize, iconSize))));
    } else if (tint.isValid()) {
        btn->setIcon(QIcon(tintedIconPixmap(iconPath, QSize(iconSize, iconSize), tint)));
    }
    QObject::connect(btn, &QPushButton::clicked, table, onClick);
    layout->addWidget(btn);
    table->setCellWidget(row, col, host);
}

enum class ProviderCellState { Synced, Error, Syncing, NotSynced, Disabled };

static QPixmap providerStatusPixmap(const QString &logoPath, const QSize &size,
                                    const QColor &tint, ProviderCellState state, qreal angle = 0.0)
{
    QPixmap logo = tintedIconPixmap(logoPath, size, tint);
    if (state == ProviderCellState::Syncing && !logo.isNull()) {
        logo = logo.transformed(QTransform().rotate(angle), Qt::SmoothTransformation)
                   .scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    QPixmap canvas(size);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (!logo.isNull()) painter.drawPixmap((size.width() - logo.width()) / 2,
                                           (size.height() - logo.height()) / 2, logo);
    QString mark;
    QColor badge;
    switch (state) {
    case ProviderCellState::Synced: mark = QStringLiteral("✓"); badge = QColor("#35d07f"); break;
    case ProviderCellState::Error: mark = QStringLiteral("!"); badge = QColor("#ff4f5e"); break;
    case ProviderCellState::Syncing: mark = QStringLiteral("·"); badge = QColor("#65d8ff"); break;
    case ProviderCellState::NotSynced: break;
    case ProviderCellState::Disabled: break;
    }
    if (!mark.isEmpty()) {
        const int diameter = qMax(13, qRound(qMin(size.width(), size.height()) * 0.40));
        const QRect badgeRect(size.width() - diameter, size.height() - diameter, diameter, diameter);
        painter.setPen(QPen(QColor("#101318"), 1.5));
        painter.setBrush(badge);
        painter.drawEllipse(badgeRect);
        if (mark != QStringLiteral("·")) {
            QFont font = painter.font();
            font.setBold(true);
            font.setPixelSize(qMax(10, qRound(diameter * 0.72)));
            painter.setFont(font);
            painter.setPen(QColor("#101318"));
            painter.drawText(badgeRect, Qt::AlignCenter, mark);
        }
    }
    return canvas;
}

static void setProviderStatusCell(QTableWidget *table, int row, int col,
                                  const QString &logoPath, int iconSize, const QString &tip,
                                  ProviderCellState state, const QColor &brandTint,
                                  const std::function<void()> &onClick = {})
{
    auto *host = new QWidget(table);
    host->setAttribute(Qt::WA_TranslucentBackground);
    host->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *layout = new QHBoxLayout(host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setAlignment(Qt::AlignCenter);
    auto *button = makeFullscreenIconButton(logoPath, iconSize, tip, host);
    button->setIconSize(QSize(iconSize, iconSize));
    button->setIcon(QIcon(providerStatusPixmap(
        logoPath, QSize(iconSize, iconSize),
        state == ProviderCellState::Synced ? QColor("#69ff94")
        : state == ProviderCellState::Error ? QColor("#ff647c")
        : state == ProviderCellState::Syncing ? QColor("#65d8ff")
        : state == ProviderCellState::Disabled ? QColor("#5a6472") : brandTint,
        state)));
    button->setEnabled(state != ProviderCellState::Disabled);
    if (onClick && state != ProviderCellState::Syncing && state != ProviderCellState::Disabled) {
        QObject::connect(button, &QPushButton::clicked, table, onClick);
    }
    if (state == ProviderCellState::Syncing) {
        auto *timer = new QTimer(button);
        timer->setInterval(100);
        auto angle = std::make_shared<qreal>(0.0);
        QObject::connect(timer, &QTimer::timeout, button, [button, logoPath, iconSize, angle] {
            *angle = std::fmod(*angle + 24.0, 360.0);
            button->setIcon(QIcon(providerStatusPixmap(
                logoPath, QSize(iconSize, iconSize), QColor("#65d8ff"),
                ProviderCellState::Syncing, *angle)));
        });
        timer->start();
    }
    layout->addWidget(button);
    table->setCellWidget(row, col, host);
}

void MainWindow::refreshWorkouts()
{
    m_workoutTable->setRowCount(0);
    QString error;
    const auto items = m_repository.workouts(&error);
    if (!error.isEmpty()) {
        qCritical() << "[UI] refreshWorkouts failed:" << error;
        showAppError(this, QStringLiteral("Database error"), error);
        return;
    }
    if (m_workoutsStack) {
        m_workoutsStack->setCurrentIndex(items.isEmpty() ? 1 : 0);
    }
    if (m_workoutsCard) m_workoutsCard->setCount(items.size());
    const QHash<qint64, qint64> activityByWorkout = m_repository.latestActivityIdsByWorkout();
    const int activeScreenH = qMax(480, screen() ? screen()->geometry().height() : (QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->geometry().height() : 1080));
    const int rowBtnIconSize = qMax(30, qRound(activeScreenH * 0.044));

    for (const auto &w : items) {
        const int row = m_workoutTable->rowCount();
        m_workoutTable->insertRow(row);
        setTableActionCell(m_workoutTable, row, 0, QStringLiteral(":/icons/eye.png"), rowBtnIconSize,
                           QStringLiteral("View workout details"),
                           [this, workoutId = w.id] { openWorkoutDetail(workoutId); });
        auto *name = new QTableWidgetItem(w.name);
        name->setData(Qt::UserRole, w.id);
        m_workoutTable->setItem(row, 1, name);
        m_workoutTable->setItem(row, 2, new QTableWidgetItem(clockText(w.durationSeconds)));
        m_workoutTable->setItem(row, 3, new QTableWidgetItem(
            QString("%1 %2").arg(w.intervals.size()).arg(w.intervals.size() == 1 ? QStringLiteral("interval") : QStringLiteral("intervals"))));

        if (activityByWorkout.contains(w.id)) {
            const qint64 activityId = activityByWorkout.value(w.id);
            setTableActionCell(m_workoutTable, row, 4, QStringLiteral(":/icons/activity.png"), rowBtnIconSize,
                               QStringLiteral("Result — view activity & download .FIT file"),
                               [this, activityId] { openActivityResult(activityId); },
                               QColor("#69ff94"));
        }

        const qint64 workoutId = w.id;
        setTableActionCell(m_workoutTable, row, 5, QStringLiteral(":/icons/button_play.png"), rowBtnIconSize,
                           QStringLiteral("Start workout"),
                           [this, workoutId] { startWorkoutById(workoutId, false); });

        setTableActionCell(m_workoutTable, row, 6, QStringLiteral(":/icons/delete.png"), rowBtnIconSize,
                           QStringLiteral("Delete workout"),
                           [this, workoutId] {
                               showLibraryConfirmOverlay(
                                   QStringLiteral("Are you sure to delete this workout plan?"),
                                   [this, workoutId] {
                                       QString delErr;
                                       if (!m_repository.deleteWorkout(workoutId, &delErr)) {
                                           showAppError(this, QStringLiteral("Database error"), delErr);
                                       }
                                       refreshWorkouts();
                                       refreshActivities();
                                   });
                           },
                           QColor("#dce5f2"), 12);
    }
}

void MainWindow::setLibrarySection(int section)
{
    const int previousSection = m_librarySection;
    m_librarySection = (section >= 0 && section <= 2) ? section : -1;
    const bool home = m_librarySection < 0;
    const QString sectionName = home ? QStringLiteral("Home")
        : m_librarySection == 0 ? QStringLiteral("Workouts")
        : m_librarySection == 1 ? QStringLiteral("Activities") : QStringLiteral("Routes");
    qDebug() << "[UI] Switched library section to" << sectionName;
    if (m_libraryViews) {
        m_libraryViews->setCurrentIndex(home ? 3 : m_librarySection);
    }
    if (m_librarySectionTitle) {
        m_librarySectionTitle->setVisible(!home);
        m_librarySectionTitle->setText(sectionName);
    }
    if (m_libraryBackBtn) m_libraryBackBtn->setVisible(!home);
    if (m_quitBtn) m_quitBtn->setVisible(home);
    if (m_uploadWorkoutBtn) m_uploadWorkoutBtn->setVisible(m_librarySection == 0);
    if (m_importRouteBtn) m_importRouteBtn->setVisible(m_librarySection == 2);

    QWidget *homeFocus = previousSection == 1 ? static_cast<QWidget *>(m_activitiesCard)
        : previousSection == 2 ? static_cast<QWidget *>(m_routesCard)
        : static_cast<QWidget *>(m_workoutsCard);
    QWidget *focus = home ? homeFocus
        : m_librarySection == 0 ? static_cast<QWidget *>(m_workoutTable)
        : m_librarySection == 1 ? static_cast<QWidget *>(m_activityTable)
        : static_cast<QWidget *>(m_routeTable);
    if (!home) {
        QTableWidget *table = m_librarySection == 0 ? m_workoutTable
            : m_librarySection == 1 ? m_activityTable : m_routeTable;
        if (table->rowCount() == 0) {
            focus = m_librarySection == 0 ? static_cast<QWidget *>(m_uploadWorkoutBtn)
                : m_librarySection == 2 ? static_cast<QWidget *>(m_importRouteBtn)
                : static_cast<QWidget *>(m_libraryBackBtn);
        }
    }
    setProperty("tvInitialFocus", QVariant::fromValue<QObject *>(focus));
    if (focus && isVisible()) focus->setFocus(Qt::OtherFocusReason);
}


void MainWindow::refreshRoutes()
{
    if (!m_routeTable || !m_routesStack) return;
    m_routeTable->setRowCount(0);
    QString error;
    const QList<GpxRouteSummary> items = m_routeRepository.routes(&error);
    if (!error.isEmpty()) {
        qCritical() << "[ROUTES] Could not load route library:" << error;
        showAppError(this, QStringLiteral("Routes database error"), error);
        return;
    }
    m_routesStack->setCurrentIndex(items.isEmpty() ? 1 : 0);
    if (m_routesCard) m_routesCard->setCount(items.size());

    const int activeScreenH = qMax(480, screen() ? screen()->geometry().height()
        : (QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->geometry().height() : 1080));
    const int iconSize = qMax(30, qRound(activeScreenH * 0.044));
    for (const GpxRouteSummary &route : items) {
        const int row = m_routeTable->rowCount();
        m_routeTable->insertRow(row);
        const qint64 routeId = route.id;
        setTableActionCell(m_routeTable, row, 0, QStringLiteral(":/icons/eye.png"), iconSize,
            QStringLiteral("Preview elevation profile"),
            [this, routeId] { openRoutePreview(routeId); });
        auto *name = new QTableWidgetItem(route.name);
        name->setData(Qt::UserRole, routeId);
        name->setToolTip(route.name);
        name->setTextAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        m_routeTable->setItem(row, 1, name);
        m_routeTable->setItem(row, 2, new QTableWidgetItem(
            QStringLiteral("%1 km").arg(route.distanceMeters / 1000.0, 0, 'f', 1)));
        m_routeTable->setItem(row, 3, new QTableWidgetItem(
            QStringLiteral("%1 m ascent").arg(qRound(route.ascentMeters))));
        m_routeTable->setItem(row, 4, new QTableWidgetItem(
            QStringLiteral("%1 climbs").arg(route.climbCount)));
        m_routeTable->setItem(row, 5, new QTableWidgetItem(
            route.maxElevationMeters > route.minElevationMeters
                ? QStringLiteral("%1–%2 m").arg(qRound(route.minElevationMeters)).arg(qRound(route.maxElevationMeters))
                : QStringLiteral("—")));

        const Terrain3D::RoutePreparationStatus preparation = m_terrainPreparation
            ? m_terrainPreparation->status(routeId) : Terrain3D::RoutePreparationStatus{};
        auto *statusCell = new QWidget(m_routeTable);
        statusCell->setAttribute(Qt::WA_TranslucentBackground);
        auto *statusLayout = new QVBoxLayout(statusCell);
        statusLayout->setContentsMargins(5, 2, 5, 2);
        statusLayout->setSpacing(2);
        auto *statusRow = new QHBoxLayout();
        statusRow->setContentsMargins(0, 0, 0, 0);
        statusRow->setSpacing(4);
        const QString statusIconPath =
            preparation.state == Terrain3D::PreparationState::Ready
                ? QStringLiteral(":/icons/button_3d_ready.png")
                : preparation.state == Terrain3D::PreparationState::Failed
                    ? QStringLiteral(":/icons/button_3d_warning.png")
                    : QStringLiteral(":/icons/button_3d_missing.png");
        auto *statusIcon = new QLabel(statusCell);
        statusIcon->setFixedSize(30, 30);
        statusIcon->setAlignment(Qt::AlignCenter);
        statusIcon->setPixmap(QPixmap(statusIconPath).scaled(
            28, 28, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        statusIcon->setToolTip(preparation.state == Terrain3D::PreparationState::Ready
            ? QStringLiteral("3D data ready")
            : preparation.state == Terrain3D::PreparationState::Failed
                ? QStringLiteral("3D data preparation failed")
                : QStringLiteral("3D data missing or still preparing"));
        statusRow->addWidget(statusIcon, 0, Qt::AlignVCenter);

        auto *statusLabel = new QLabel(statusCell);
        statusLabel->setMinimumWidth(72);
        statusLabel->setStyleSheet(QStringLiteral(
            "font-size:16px;font-weight:800;color:#dce5f2;background:transparent;"));
        statusRow->addWidget(statusLabel, 1);

        auto makeStatusButton = [this, statusCell, statusRow](const QString &text,
                                                              const QString &tooltip,
                                                              std::function<void()> action) {
            auto *button = new QPushButton(text, statusCell);
            button->setToolTip(tooltip);
            button->setCursor(Qt::PointingHandCursor);
            button->setFocusPolicy(Qt::StrongFocus);
            button->setFixedHeight(32);
            button->setStyleSheet(QStringLiteral(
                "QPushButton{background:rgba(101,216,255,28);border:1px solid rgba(101,216,255,100);"
                "border-radius:7px;color:#e8f7ff;font-size:14px;font-weight:800;padding:3px 9px;}"
                "QPushButton:focus{border:2px solid #65d8ff;}"
                "QPushButton:disabled{color:#7b8795;background:rgba(255,255,255,8);border-color:rgba(255,255,255,20);}"
            ));
            QObject::connect(button, &QPushButton::clicked, this, [this, action = std::move(action)] {
                if (action) action();
            });
            statusRow->addWidget(button);
            return button;
        };

        QProgressBar *progress = nullptr;
        const bool activePreparation = preparation.state == Terrain3D::PreparationState::Preparing ||
            preparation.state == Terrain3D::PreparationState::Paused ||
            preparation.state == Terrain3D::PreparationState::Queued ||
            preparation.state == Terrain3D::PreparationState::GeometryReady;
        if (activePreparation) {
            progress = new QProgressBar(statusCell);
            progress->setRange(0, 100);
            progress->setValue(qBound(0, preparation.progressPercent, 100));
            progress->setTextVisible(true);
            progress->setFormat(QStringLiteral("%p%"));
            progress->setFixedHeight(18);
            progress->setStyleSheet(QStringLiteral(
                "QProgressBar{background:rgba(255,255,255,18);border:0;border-radius:5px;"
                "color:#ffffff;font-size:14px;font-weight:800;text-align:center;padding:0 5px;}"
                "QProgressBar::chunk{background:#2188b8;border-radius:5px;}"));
        }

        switch (preparation.state) {
        case Terrain3D::PreparationState::Ready:
            statusLabel->setText(QStringLiteral("3D Ready"));
            makeStatusButton(QStringLiteral("View"), QStringLiteral("Open prepared 3D route preview"),
                [this, routeId] { openRoutePreview(routeId); });
            break;
        case Terrain3D::PreparationState::Preparing:
            statusLabel->setText(QStringLiteral("Preparing %1%").arg(preparation.progressPercent));
            makeStatusButton(QStringLiteral("Pause"), QStringLiteral("Pause terrain preparation"),
                [this] {
                    QString actionError;
                    if (m_terrainPreparation && !m_terrainPreparation->pause(&actionError))
                        showAppError(this, QStringLiteral("Could not pause preparation"), actionError);
                });
            makeStatusButton(QStringLiteral("Stop"), QStringLiteral("Cancel and clean this route preparation"),
                [this, routeId] {
                    QString actionError;
                    if (m_terrainPreparation && !m_terrainPreparation->cancelRoute(routeId, &actionError))
                        showAppError(this, QStringLiteral("Could not stop preparation"), actionError);
                });
            break;
        case Terrain3D::PreparationState::Paused:
            statusLabel->setText(QStringLiteral("Paused %1%").arg(preparation.progressPercent));
            makeStatusButton(QStringLiteral("Resume"), QStringLiteral("Resume terrain preparation"),
                [this] {
                    QString actionError;
                    if (m_terrainPreparation && !m_terrainPreparation->resume(&actionError))
                        showAppError(this, QStringLiteral("Could not resume preparation"), actionError);
                });
            makeStatusButton(QStringLiteral("Stop"), QStringLiteral("Cancel and clean this route preparation"),
                [this, routeId] {
                    QString actionError;
                    if (m_terrainPreparation && !m_terrainPreparation->cancelRoute(routeId, &actionError))
                        showAppError(this, QStringLiteral("Could not stop preparation"), actionError);
                });
            break;
        case Terrain3D::PreparationState::GeometryReady: {
            statusLabel->setText(QStringLiteral("Geometry 95%"));
            auto *waiting = makeStatusButton(QStringLiteral("Waiting"),
                QStringLiteral("Terrain and road are built; mandatory Copernicus/OSM layers are not ready yet."),
                [] {});
            waiting->setEnabled(false);
            break;
        }
        case Terrain3D::PreparationState::Queued:
            statusLabel->setText(QStringLiteral("Queued"));
            makeStatusButton(QStringLiteral("Stop"), QStringLiteral("Remove this route from the preparation queue"),
                [this, routeId] {
                    QString actionError;
                    if (m_terrainPreparation && !m_terrainPreparation->cancelRoute(routeId, &actionError))
                        showAppError(this, QStringLiteral("Could not cancel preparation"), actionError);
                });
            break;
        case Terrain3D::PreparationState::Failed:
            statusLabel->setText(QStringLiteral("Failed"));
            makeStatusButton(QStringLiteral("Retry"), QStringLiteral("Retry terrain preparation"),
                [this, routeId] {
                    QString actionError;
                    if (m_terrainPreparation && !m_terrainPreparation->prepareRoute(routeId, &actionError))
                        showAppError(this, QStringLiteral("Could not prepare route"), actionError);
                });
            break;
        case Terrain3D::PreparationState::NotReady:
        case Terrain3D::PreparationState::Cancelling:
            statusLabel->setText(QStringLiteral("Not ready"));
            makeStatusButton(QStringLiteral("Prepare"), QStringLiteral("Download and prepare offline 3D terrain"),
                [this, routeId] {
                    QString actionError;
                    if (m_terrainPreparation && !m_terrainPreparation->prepareRoute(routeId, &actionError))
                        showAppError(this, QStringLiteral("Could not prepare route"), actionError);
                });
            break;
        }
        statusCell->setToolTip(preparation.error.isEmpty()
            ? preparation.stage : preparation.stage + QStringLiteral("\n") + preparation.error);
        statusLayout->addLayout(statusRow);
        if (progress) statusLayout->addWidget(progress);
        m_routeTable->setCellWidget(row, 6, statusCell);

        setTableActionCell(m_routeTable, row, 7, QStringLiteral(":/icons/button_play.png"), iconSize,
            QStringLiteral("Configure and ride this route"),
            [this, routeId] { openRoutePreview(routeId); });
        setTableActionCell(m_routeTable, row, 8, QStringLiteral(":/icons/delete.png"), iconSize,
            QStringLiteral("Delete route"),
            [this, routeId] {
                showLibraryConfirmOverlay(
                    QStringLiteral("Delete this GPX route? Completed activities will remain saved."),
                    [this, routeId] {
                        QString deleteError;
                        if (m_terrainPreparation &&
                            !m_terrainPreparation->deleteRouteAssets(routeId, &deleteError)) {
                            showAppError(this, QStringLiteral("Could not clean route terrain"), deleteError);
                            return;
                        }
                        if (!m_routeRepository.deleteRoute(routeId, &deleteError))
                            showAppError(this, QStringLiteral("Could not delete route"), deleteError);
                        refreshRoutes();
                    });
            }, QColor("#dce5f2"), 12);
    }
    m_routeTable->resizeRowsToContents();
    for (int row = 0; row < m_routeTable->rowCount(); ++row)
        m_routeTable->setRowHeight(row, qMax(62, m_routeTable->rowHeight(row)));
}

void MainWindow::refreshActivities()
{
    if (!m_activityTable) return;
    m_activityTable->setRowCount(0);
    QString error;
    const auto items = m_repository.activities(&error);
    if (!error.isEmpty()) {
        qCritical() << "[UI] refreshActivities failed:" << error;
        showAppError(this, QStringLiteral("Database error"), error);
        return;
    }

    if (m_activitiesStack) {
        m_activitiesStack->setCurrentIndex(items.isEmpty() ? 1 : 0);
    }
    if (m_activitiesCard) m_activitiesCard->setCount(items.size());

    const int activeScreenH = qMax(480, screen() ? screen()->geometry().height() : (QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->geometry().height() : 1080));
    const int rowBtnIconSize = qMax(30, qRound(activeScreenH * 0.044));
    const QHash<qint64, ActivityUploadState> garminUploadStates = m_repository.garminUploadStatesByActivity();
    const QHash<qint64, ActivityUploadState> stravaUploadStates = m_repository.stravaUploadStatesByActivity();
    const QHash<qint64, ActivityUploadState> intervalsUploadStates = m_repository.intervalsUploadStatesByActivity();
    const bool garminReady = m_garminSync.hasCredentials();
    const bool stravaReady = m_stravaSync.hasCredentials();
    const bool intervalsReady = m_intervalsSync.hasCredentials();

    auto populateProviderCell = [&](int row, int col, qint64 activityId, const QString &providerLabel,
                                    const ActivityUploadState &uploadState, bool inFlight, bool providerReady,
                                    const QString &logoPath, const QColor &brandTint,
                                    const std::function<void(bool)> &triggerUpload) {
        ProviderCellState state = ProviderCellState::NotSynced;
        QString tip;
        std::function<void()> action;
        if (inFlight) {
            state = ProviderCellState::Syncing;
            tip = QStringLiteral("Uploading to %1…").arg(providerLabel);
        } else if (uploadState.status == QStringLiteral("uploaded")) {
            state = ProviderCellState::Synced;
            const QString vis = uploadState.isPrivate ? QStringLiteral("Private") : QStringLiteral("Default visibility");
            const QString when = uploadState.uploadedAt > 0
                ? QDateTime::fromSecsSinceEpoch(uploadState.uploadedAt).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                : QStringLiteral("—");
            tip = QStringLiteral("Synced to %1 (%2) · %3 — Click to re-upload").arg(providerLabel, vis, when);
            if (!uploadState.lastError.isEmpty()) tip += QStringLiteral("\nNote: %1").arg(uploadState.lastError);
            action = [triggerUpload] { triggerUpload(true); };
        } else if (uploadState.status == QStringLiteral("failed")) {
            state = ProviderCellState::Error;
            tip = QStringLiteral("%1 upload failed: %2\nClick to retry.")
                .arg(providerLabel, uploadState.lastError.isEmpty() ? QStringLiteral("Unknown error") : uploadState.lastError);
            action = [triggerUpload] { triggerUpload(false); };
        } else if (!providerReady) {
            state = ProviderCellState::Disabled;
            tip = QStringLiteral("%1 is not connected. Open Integrations to connect it.").arg(providerLabel);
        } else {
            state = ProviderCellState::NotSynced;
            tip = QStringLiteral("Not synced to %1 — click to upload").arg(providerLabel);
            action = [triggerUpload] { triggerUpload(false); };
        }
        setProviderStatusCell(m_activityTable, row, col, logoPath, rowBtnIconSize, tip,
                              state, brandTint, action);
    };

    for (const auto &a : items) {
        const int row = m_activityTable->rowCount();
        m_activityTable->insertRow(row);
        setTableActionCell(m_activityTable, row, 0, QStringLiteral(":/icons/eye.png"), rowBtnIconSize,
                           QStringLiteral("View activity details"),
                           [this, activityId = a.id] { openActivityResult(activityId); });
        auto *name = new QTableWidgetItem(a.workoutName.isEmpty() ? QStringLiteral("Workout") : a.workoutName);
        name->setData(Qt::UserRole, a.id);
        m_activityTable->setItem(row, 1, name);
        m_activityTable->setItem(row, 2, new QTableWidgetItem(clockText(a.durationSeconds)));
        const qint64 stampSec = a.startedAtSec > 0 ? a.startedAtSec : a.endedAtSec;
        const QString dtText = stampSec > 0
            ? QDateTime::fromSecsSinceEpoch(stampSec).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
            : QStringLiteral("—");
        m_activityTable->setItem(row, 3, new QTableWidgetItem(dtText));

        const qint64 activityId = a.id;
        const ActivityUploadState garminState = garminUploadStates.value(activityId);
        const bool garminInFlight = m_garminSync.isUploadingActivity(activityId)
            || garminState.status == QStringLiteral("uploading")
            || garminState.status == QStringLiteral("pending");
        populateProviderCell(row, 4, activityId, QStringLiteral("Garmin Connect"), garminState, garminInFlight, garminReady,
                             QStringLiteral(":/icons/garmin_logo.png"), QColor("#00a3e0"),
                             [this, activityId](bool confirmReupload) { uploadActivityToGarmin(activityId, confirmReupload); });

        const ActivityUploadState stravaState = stravaUploadStates.value(activityId);
        const bool stravaInFlight = m_stravaSync.isUploadingActivity(activityId)
            || stravaState.status == QStringLiteral("uploading")
            || stravaState.status == QStringLiteral("pending");
        populateProviderCell(row, 5, activityId, QStringLiteral("Strava"), stravaState, stravaInFlight, stravaReady,
                             QStringLiteral(":/icons/strava_logo.png"), QColor("#FC4C02"),
                             [this, activityId](bool confirmReupload) { uploadActivityToStrava(activityId, confirmReupload); });

        const ActivityUploadState intervalsState = intervalsUploadStates.value(activityId);
        const bool intervalsInFlight = m_intervalsSync.isUploadingActivity(activityId)
            || intervalsState.status == QStringLiteral("uploading")
            || intervalsState.status == QStringLiteral("pending");
        populateProviderCell(row, 6, activityId, QStringLiteral("Intervals.icu"), intervalsState, intervalsInFlight, intervalsReady,
                             QStringLiteral(":/icons/intervals_logo.png"), QColor("#28B899"),
                             [this, activityId](bool confirmReupload) { uploadActivityToIntervals(activityId, confirmReupload); });

        setTableActionCell(m_activityTable, row, 7, QStringLiteral(":/icons/button_download.png"), rowBtnIconSize,
                           QStringLiteral("Download .FIT file"),
                           [this, activityId] { downloadActivityFit(activityId); });

        setTableActionCell(m_activityTable, row, 8, QStringLiteral(":/icons/delete.png"), rowBtnIconSize,
                           QStringLiteral("Delete activity"),
                           [this, activityId] {
                               showLibraryConfirmOverlay(
                                   QStringLiteral("Are you sure to delete this activity?"),
                                   [this, activityId] {
                                       QString delErr;
                                       if (!m_repository.deleteActivity(activityId, &delErr)) {
                                           showAppError(this, QStringLiteral("Database error"), delErr);
                                       }
                                       refreshWorkouts();
                                       refreshActivities();
                                   });
                           },
                           QColor("#dce5f2"), 12);
    }
}

void MainWindow::uploadActivityToGarmin(qint64 activityId, bool confirmReupload)
{
    if (!m_garminSync.hasCredentials()) {
        showLibraryConfirmOverlay(
            QStringLiteral("Garmin Connect is not connected yet. Open Integrations to sign in?"),
            [this] { openIntegrations(); });
        return;
    }
    if (confirmReupload) {
        showLibraryConfirmOverlay(
            QStringLiteral("This activity was already uploaded to Garmin Connect. Upload again?"),
            [this, activityId] { m_garminSync.uploadActivity(activityId); });
        return;
    }
    m_garminSync.uploadActivity(activityId);
}

void MainWindow::uploadActivityToStrava(qint64 activityId, bool confirmReupload)
{
    if (!m_stravaSync.hasCredentials()) {
        showLibraryConfirmOverlay(
            QStringLiteral("Strava is not connected yet. Open Integrations to connect?"),
            [this] { openIntegrations(); });
        return;
    }
    if (confirmReupload) {
        showLibraryConfirmOverlay(
            QStringLiteral("This activity was already uploaded to Strava. Upload again?"),
            [this, activityId] { m_stravaSync.uploadActivity(activityId); });
        return;
    }
    m_stravaSync.uploadActivity(activityId);
}

void MainWindow::uploadActivityToIntervals(qint64 activityId, bool confirmReupload)
{
    if (!m_intervalsSync.hasCredentials()) {
        showLibraryConfirmOverlay(
            QStringLiteral("Intervals.icu is not connected yet. Open Integrations to connect?"),
            [this] { openIntegrations(); });
        return;
    }
    if (confirmReupload) {
        showLibraryConfirmOverlay(
            QStringLiteral("This activity was already uploaded to Intervals.icu. Upload again?"),
            [this, activityId] { m_intervalsSync.uploadActivity(activityId); });
        return;
    }
    m_intervalsSync.uploadActivity(activityId);
}

void MainWindow::downloadActivityFit(qint64 activityId)
{
    qInfo() << "[UI] Downloading FIT file for activity id=" << activityId;
    RecordedActivity activity;
    QString error;
    if (!m_repository.activityById(activityId, &activity, &error)) {
        qCritical() << "[UI] Failed to load activity id=" << activityId << "for FIT export:" << error;
        showAppError(this, QStringLiteral("Activity error"), error);
        return;
    }
    exportActivityToFitFile(this, activity);
}
void MainWindow::showLibraryConfirmOverlay(const QString &promptText, const std::function<void()> &onConfirm)
{
    if (!m_libraryContent || !m_libraryConfirmOverlay || !m_pages) return;
    if (auto *page = dynamic_cast<OverlayHostAmbientPage *>(m_pages->widget(0))) {
        page->syncGeometry();
    }
    const int h = qMax(480, height());
    setWidgetBlurred(m_libraryContent, h, true);
    m_libraryConfirmOverlay->showPrompt(
        promptText,
        [this, onConfirm] {
            dismissLibraryConfirmOverlay();
            if (onConfirm) onConfirm();
        },
        [this] {
            dismissLibraryConfirmOverlay();
        });
}

void MainWindow::dismissLibraryConfirmOverlay()
{
    if (m_libraryConfirmOverlay) {
        m_libraryConfirmOverlay->hide();
    }
    if (m_libraryContent) {
        setWidgetBlurred(m_libraryContent, qMax(480, height()), false);
    }
}

void MainWindow::importGpxRoute()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import GPX route"), QString(),
        QStringLiteral("GPX route files (*.gpx);;All files (*)"));
    if (path.isEmpty()) return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        showAppError(this, QStringLiteral("GPX import failed"),
                     QStringLiteral("Could not open GPX file: %1").arg(file.errorString()));
        return;
    }
    if (file.size() <= 0 || file.size() > GpxImporter::MaximumFileBytes) {
        showAppError(this, QStringLiteral("GPX import failed"),
                     QStringLiteral("GPX file must be between 1 byte and 50 MB."));
        return;
    }
    const QByteArray data = file.readAll();
    file.close();

    QString error;
    int selectedTrack = -1;
    const QList<GpxTrackInfo> tracks = GpxImporter::inspectTracks(data, &error);
    if (!error.isEmpty()) {
        showAppError(this, QStringLiteral("GPX import failed"), error);
        return;
    }
    if (tracks.size() > 1) {
        QStringList choices;
        choices << QStringLiteral("All tracks combined");
        for (const GpxTrackInfo &t : tracks) {
            const QString kind = t.isRoute ? QStringLiteral("Route") : QStringLiteral("Track");
            const QString tName = t.name.isEmpty() ? QStringLiteral("Unnamed %1 %2").arg(kind).arg(t.index + 1) : t.name;
            choices << QStringLiteral("%1 (%2 · %3 pts)").arg(tName, kind).arg(t.pointCount);
        }
        bool ok = false;
        const QString picked = QInputDialog::getItem(
            this, QStringLiteral("Select GPX track"),
            QStringLiteral("This GPX file contains multiple tracks. Choose which one to import:"),
            choices, 1, false, &ok);
        if (!ok) return;
        const int idx = choices.indexOf(picked);
        if (idx > 0) selectedTrack = tracks.at(idx - 1).index;
    }

    GpxRoute route;
    if (!GpxImporter::parseData(data, QFileInfo(path).completeBaseName(), selectedTrack, &route, &error)) {
        showAppError(this, QStringLiteral("GPX import failed"), error);
        return;
    }
    route.sourceFilename = QFileInfo(path).fileName();
    if (!RouteAnalyzer::analyze(&route, RouteAnalysisOptions{}, &error)) {
        showAppError(this, QStringLiteral("GPX analysis failed"), error);
        return;
    }

    GpxRouteSummary existing;
    qint64 replaceId = 0;
    if (m_routeRepository.routeByHash(route.sourceSha256, &existing)) {
        QMessageBox dupBox(this);
        dupBox.setWindowTitle(QStringLiteral("Route already imported"));
        dupBox.setText(QStringLiteral("A route from this GPX file already exists as \"%1\". What would you like to do?")
                           .arg(existing.name));
        QPushButton *replaceBtn = dupBox.addButton(QStringLiteral("Replace Existing"), QMessageBox::AcceptRole);
        QPushButton *keepBothBtn = dupBox.addButton(QStringLiteral("Keep Both"), QMessageBox::ActionRole);
        dupBox.addButton(QMessageBox::Cancel);
        dupBox.exec();
        if (dupBox.clickedButton() == replaceBtn) {
            replaceId = existing.id;
        } else if (dupBox.clickedButton() != keepBothBtn) {
            return;
        }
    }

    qint64 routeId = 0;
    if (replaceId > 0) {
        route.id = replaceId;
        if (!m_routeRepository.updateRoute(route, &error)) {
            showAppError(this, QStringLiteral("Could not update route"), error);
            return;
        }
        routeId = replaceId;
    } else {
        if (!m_routeRepository.addRoute(route, &routeId, &error)) {
            showAppError(this, QStringLiteral("Could not save route"), error);
            return;
        }
    }
    qInfo() << "[ROUTES] Imported route" << route.name
            << "id=" << routeId << "distanceM=" << route.distanceMeters
            << "ascentM=" << route.ascentMeters << "points=" << route.points.size();
    refreshRoutes();
    setLibrarySection(2);
    QTimer::singleShot(0, this, [this, routeId] { openRoutePreview(routeId); });
}

void MainWindow::openRoutePreview(qint64 routeId, const RouteRideOptions &initialOptions)
{
    GpxRoute route;
    QString error;
    if (!m_routeRepository.routeById(routeId, &route, &error)) {
        showAppError(this, QStringLiteral("Route could not be opened"), error);
        return;
    }
    if (route.processingVersion < 3 && RouteAnalyzer::analyze(&route, RouteAnalysisOptions{})) {
        m_routeRepository.updateRoute(route);
    }

    FullscreenAmbientPage dialog(this, QStringLiteral(":/icons/distance.png"), QStringLiteral("Route"));
    const FullscreenMetrics &baseMetrics = dialog.metrics();
    const int detailMarginX = qMax(18, qRound(42 * 0.70));
    const int detailPadTB = qMax(12, qRound(24 * 0.80));
    const int detailSafeH = qMax(qRound(baseMetrics.screenH * 0.14), qRound(baseMetrics.topSafeHeight * 0.80));
    dialog.applyCompactDetailSpacing(detailMarginX, detailPadTB, detailSafeH);
    const FullscreenMetrics &m = dialog.metrics();

    const int colGap = qMax(10, qRound(qMax(18, qRound(m.screenH * 0.022)) * 0.70));
    const int cardHeight = m.maxMiddleHeight;
    const int cardRadius = qBound(22, qRound(cardHeight * 0.065), 40);
    const int cardPadX = qMax(14, qRound(qMax(22, qRound(m.screenH * 0.028)) * 0.70));
    const int cardPadY = qMax(12, qRound(qMax(18, qRound(m.screenH * 0.022)) * 0.80));
    const int titleFontPx = qMax(26, qRound(m.regularTextPx * 0.86));
    const int sectionTitlePx = qMax(20, qRound(m.regularTextPx * 0.56));
    const int metaFontPx = qMax(16, qRound(m.screenH * 0.024));
    const int segmentFontPx = qMax(15, qRound(m.screenH * 0.021));
    const int controlPx = qMax(15, qRound(m.screenH * 0.022));
    const int setupControlHeight = qBound(42, qRound(m.screenH * 0.052), 58);
    const int comboItemHeight = qMax(36, qRound(m.screenH * 0.044));

    auto *columnsHost = new QWidget(dialog.middleZone());
    columnsHost->setAttribute(Qt::WA_TranslucentBackground);
    columnsHost->setStyleSheet(QStringLiteral("background:transparent;"));
    columnsHost->setFixedWidth(m.contentWidth);
    auto *columnsLayout = new QHBoxLayout(columnsHost);
    columnsLayout->setContentsMargins(0, 0, 0, 0);
    columnsLayout->setSpacing(colGap);

    const QString cardStyle = QString(
        "QFrame#detailCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
        .arg(cardRadius);

    // Left column: Route segments list.
    auto *segmentsCard = new QFrame(columnsHost);
    segmentsCard->setObjectName(QStringLiteral("detailCard"));
    segmentsCard->setFixedHeight(cardHeight);
    segmentsCard->setStyleSheet(cardStyle);
    auto *segmentsLayout = new QVBoxLayout(segmentsCard);
    segmentsLayout->setContentsMargins(cardPadX, cardPadY, cardPadX, cardPadY);
    segmentsLayout->setSpacing(qMax(6, qRound(qMax(10, qRound(m.screenH * 0.014)) * 0.70)));

    auto *segmentsTitle = new QLabel(QStringLiteral("Route segments"), segmentsCard);
    segmentsTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    segmentsLayout->addWidget(segmentsTitle);

    auto *segmentList = new QListWidget(segmentsCard);
    segmentList->setFocusPolicy(Qt::StrongFocus);
    segmentList->setStyleSheet(QString(
        "QListWidget{background:transparent;border:0;outline:0;font-size:%1px;font-weight:700;}"
        "QListWidget::item{padding:10px 14px;border-radius:10px;margin:3px 0;background:rgba(255,255,255,10);}"
        "QListWidget::item:selected{background:rgba(101,216,255,48);border:1px solid rgba(101,216,255,160);}")
        .arg(segmentFontPx));
    segmentsLayout->addWidget(segmentList, 1);

    // Right column: Route title, stats, elevation profile and ride setup.
    auto *overviewCard = new QFrame(columnsHost);
    overviewCard->setObjectName(QStringLiteral("detailCard"));
    overviewCard->setFixedHeight(cardHeight);
    overviewCard->setStyleSheet(cardStyle);
    auto *overviewLayout = new QVBoxLayout(overviewCard);
    overviewLayout->setContentsMargins(cardPadX, cardPadY, cardPadX, cardPadY);
    overviewLayout->setSpacing(qMax(8, qRound(m.screenH * 0.012)));

    auto *title = new QLabel(route.name, overviewCard);
    title->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(titleFontPx));
    overviewLayout->addWidget(title);

    auto *summary = new QLabel(overviewCard);
    summary->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#b8c5d6;background:transparent;border:0;").arg(metaFontPx));
    overviewLayout->addWidget(summary);

    QVector<Terrain3D::TerrainMeshChunk> preparedChunks;
    QString terrainLoadError;
    const bool terrainReady = m_terrainPreparation &&
        m_terrainPreparation->loadSceneChunks(routeId, &preparedChunks, &terrainLoadError);
    auto *visualizationHost = new QWidget(overviewCard);
    auto *visualizationLayout = new QHBoxLayout(visualizationHost);
    visualizationLayout->setContentsMargins(0, 0, 0, 0);
    visualizationLayout->setSpacing(qMax(8, qRound(m.screenH * 0.010)));
    auto *terrainView = new Terrain3D::Terrain3DViewWidget(visualizationHost);
    m_activePreviewTerrainView = terrainView;
    terrainView->setMinimumHeight(qMax(150, qRound(cardHeight * 0.42)));
    auto *profile = new RouteProfileWidget(visualizationHost);
    profile->setCompact(true);
    profile->setMinimumHeight(qMax(90, qRound(cardHeight * 0.42)));
    visualizationLayout->addWidget(terrainView, 7);
    visualizationLayout->addWidget(profile, 3);
    overviewLayout->addWidget(visualizationHost, 1);

    bool previewTerrainAvailable = terrainReady;
    if (terrainReady) {
        if (!route.points.isEmpty()) {
            terrainView->setRouteOrigin(route.points.constFirst().latitude,
                                        route.points.constFirst().longitude);
        }
        terrainView->setTerrainChunks(
            std::make_shared<const QVector<Terrain3D::TerrainMeshChunk>>(std::move(preparedChunks)));
    } else {
        terrainView->hide();
        visualizationLayout->setStretchFactor(profile, 1);
        terrainView->setToolTip(terrainLoadError.isEmpty()
            ? QStringLiteral("Prepare this route from the 3D column in the Routes library.")
            : terrainLoadError);
    }
    connect(terrainView, &Terrain3D::Terrain3DViewWidget::renderFailed,
            &dialog, [terrainView, profile, visualizationLayout,
                      &previewTerrainAvailable](const QString &reason) {
        previewTerrainAvailable = false;
        qWarning() << "[TERRAIN] Route preview rendering failed; keeping 2D profile:" << reason;
        terrainView->hide();
        visualizationLayout->setStretchFactor(profile, 1);
    });

    auto *routePositionSlider = new QSlider(Qt::Horizontal, overviewCard);
    routePositionSlider->setRange(0, 1000);
    routePositionSlider->setValue(0);
    routePositionSlider->setFocusPolicy(Qt::StrongFocus);
    routePositionSlider->setToolTip(QStringLiteral("Scrub route position to move the 3D camera"));
    routePositionSlider->setFixedHeight(qMax(24, qRound(m.screenH * 0.032)));
    routePositionSlider->setStyleSheet(QStringLiteral(
        "QSlider::groove:horizontal{height:5px;background:rgba(255,255,255,35);border-radius:3px;}"
        "QSlider::sub-page:horizontal{background:#65d8ff;border-radius:3px;}"
        "QSlider::handle:horizontal{width:15px;margin:-6px 0;background:#e8f7ff;border:2px solid #65d8ff;border-radius:8px;}"));
    overviewLayout->addWidget(routePositionSlider);

    auto *quality = new QLabel(route.hasElevation
        ? QStringLiteral("Elevation quality: %1% · Green = flat, Amber/Orange/Red = climb, Blue = descent · Click or hover profile to inspect")
              .arg(route.elevationQualityPercent)
        : QStringLiteral("This GPX has no elevation data. It can be ridden as a distance-only visual route."),
        overviewCard);
    quality->setWordWrap(true);
    quality->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#b8c5d6;background:transparent;border:0;")
        .arg(qMax(15, qRound(m.screenH * 0.019))));
    overviewLayout->addWidget(quality);

    const auto formatSegLen = [](double meters) {
        if (meters >= 1000.0) return QStringLiteral("%1 km").arg(meters / 1000.0, 0, 'f', 1);
        return QStringLiteral("%1 m").arg(qRound(meters));
    };

    GpxRoute previewRoute = route;
    bool previewReverse = false;
    double previewSimDistanceMeters = 0.0;
    double previewSimSpeedKmh = 0.0;
    bool previewSimRunning = false;
    bool syncingSliderFromSim = false;
    QTimer previewSimTimer(&dialog);
    previewSimTimer.setInterval(50);
    QElapsedTimer previewSimClock;
    Terrain3D::TerrainCameraSettings previewCameraSettings;
    const auto updatePreviewCameraAt = [&](double shownDistance) {
        const double clamped = qBound(0.0, shownDistance, previewRoute.distanceMeters);
        profile->setProgress(clamped);
        if (previewRoute.distanceMeters > 1e-6) {
            const int sliderVal = qBound(0, qRound(clamped / previewRoute.distanceMeters * 1000.0), 1000);
            if (routePositionSlider->value() != sliderVal) {
                syncingSliderFromSim = true;
                routePositionSlider->setValue(sliderVal);
                syncingSliderFromSim = false;
            }
        }
        if (!previewTerrainAvailable) return;
        const double originalDistance = previewReverse
            ? qMax(0.0, route.distanceMeters - clamped) : clamped;
        previewCameraSettings.reverseDirection = previewReverse;
        Terrain3D::TerrainCameraPose pose;
        QString cameraError;
        if (!Terrain3D::TerrainCameraController::poseForRoute(
                route, originalDistance, previewCameraSettings, &pose, &cameraError)) return;
        terrainView->setCameraPose(pose);
    };
    connect(routePositionSlider, &QSlider::valueChanged, &dialog,
            [&](int value) {
                if (syncingSliderFromSim) return;
                previewSimDistanceMeters = previewRoute.distanceMeters *
                    static_cast<double>(value) / 1000.0;
                updatePreviewCameraAt(previewSimDistanceMeters);
            });
    connect(&previewSimTimer, &QTimer::timeout, &dialog, [&] {
        if (!previewSimRunning || previewSimSpeedKmh <= 0.0 ||
            previewRoute.distanceMeters <= 0.0) {
            previewSimTimer.stop();
            previewSimRunning = false;
            return;
        }
        const double dtSec = qBound(0.0, previewSimClock.restart() / 1000.0, 0.25);
        previewSimDistanceMeters = qMin(
            previewRoute.distanceMeters,
            previewSimDistanceMeters + (previewSimSpeedKmh / 3.6) * dtSec);
        updatePreviewCameraAt(previewSimDistanceMeters);
        if (previewSimDistanceMeters >= previewRoute.distanceMeters) {
            previewSimTimer.stop();
            previewSimRunning = false;
        }
    });

    const auto populatePreview = [&](const GpxRoute &shownRoute, bool reverse) {
        previewSimTimer.stop();
        previewSimRunning = false;
        previewSimDistanceMeters = 0.0;
        previewRoute = shownRoute;
        previewReverse = reverse;
        const int climbCount = static_cast<int>(std::count_if(
            shownRoute.segments.cbegin(), shownRoute.segments.cend(), [](const RouteSegment &segment) {
                return segment.kind == TerrainKind::GentleClimb || segment.kind == TerrainKind::Climb ||
                       segment.kind == TerrainKind::HardClimb || segment.kind == TerrainKind::SteepClimb;
            }));
        summary->setText(QStringLiteral("%1 km  ·  +%2 m / -%3 m  ·  %4–%5 m  ·  %6 climbs  ·  %7 points")
            .arg(shownRoute.distanceMeters / 1000.0, 0, 'f', 1)
            .arg(qRound(shownRoute.ascentMeters))
            .arg(qRound(shownRoute.descentMeters))
            .arg(qRound(shownRoute.minElevationMeters))
            .arg(qRound(shownRoute.maxElevationMeters))
            .arg(climbCount)
            .arg(shownRoute.points.size()));
        profile->setRoute(shownRoute);
        syncingSliderFromSim = true;
        routePositionSlider->setValue(0);
        syncingSliderFromSim = false;
        updatePreviewCameraAt(0.0);
        segmentList->clear();
        for (const RouteSegment &segment : shownRoute.segments) {
            QString kind;
            switch (segment.kind) {
            case TerrainKind::Flat: kind = QStringLiteral("Flat"); break;
            case TerrainKind::GentleClimb: kind = QStringLiteral("Gentle climb"); break;
            case TerrainKind::Climb: kind = QStringLiteral("Climb"); break;
            case TerrainKind::HardClimb: kind = QStringLiteral("Hard climb"); break;
            case TerrainKind::SteepClimb: kind = QStringLiteral("Steep climb"); break;
            case TerrainKind::Descent: kind = QStringLiteral("Descent"); break;
            case TerrainKind::Unknown: kind = QStringLiteral("Flat"); break;
            }
            QString segText;
            if (segment.kind == TerrainKind::Flat || segment.kind == TerrainKind::Unknown) {
                segText = QStringLiteral("%1 · %2 · %3% avg")
                    .arg(kind, formatSegLen(segment.lengthMeters()))
                    .arg(segment.averageGradePercent, 0, 'f', 1);
            } else if (segment.kind == TerrainKind::Descent) {
                segText = QStringLiteral("%1 · %2 · %3% avg · -%4 m")
                    .arg(kind, formatSegLen(segment.lengthMeters()))
                    .arg(segment.averageGradePercent, 0, 'f', 1)
                    .arg(qRound(segment.descentMeters));
            } else {
                segText = QStringLiteral("%1 · %2 · %3% avg (max %4%) · +%5 m")
                    .arg(kind, formatSegLen(segment.lengthMeters()))
                    .arg(segment.averageGradePercent, 0, 'f', 1)
                    .arg(segment.maxGradePercent, 0, 'f', 1)
                    .arg(qRound(segment.ascentMeters));
            }
            auto *item = new QListWidgetItem(segText, segmentList);
            item->setForeground(RouteAnalyzer::colorForTerrain(
                segment.kind == TerrainKind::Unknown ? TerrainKind::Flat : segment.kind));
        }
    };
    connect(segmentList, &QListWidget::currentRowChanged, profile, &RouteProfileWidget::setHighlightedSegment);
    connect(profile, &RouteProfileWidget::segmentClicked, &dialog, [segmentList](int segmentIndex) {
        if (segmentIndex < 0 || segmentIndex >= segmentList->count()) return;
        segmentList->setCurrentRow(segmentIndex);
        if (auto *item = segmentList->item(segmentIndex)) {
            segmentList->scrollToItem(item, QAbstractItemView::PositionAtCenter);
        }
    });

    const QString comboStyle = QStringLiteral(
        "QComboBox{combobox-popup:0;background:#0b0d10;color:white;border:1px solid rgba(255,255,255,55);border-radius:10px;padding:6px 12px;font-size:%1px;font-weight:600;}"
        "QComboBox::drop-down{border:none;width:32px;}"
        "QComboBox QAbstractItemView{background:#0b0d10;color:white;selection-background-color:#185a80;selection-color:#ffffff;border:2px solid #65d8ff;border-radius:10px;padding:4px;outline:0;}"
        "QComboBox QAbstractItemView::item{min-height:%2px;padding:6px 12px;border-radius:6px;color:#dce5f2;}"
        "QComboBox QAbstractItemView::item:selected,QComboBox QAbstractItemView::item:hover{background:#185a80;color:#ffffff;border:2px solid #65d8ff;}")
        .arg(controlPx).arg(comboItemHeight);

    auto *setupGrid = new QGridLayout();
    setupGrid->setContentsMargins(0, 4, 0, 0);
    setupGrid->setHorizontalSpacing(12);
    setupGrid->setVerticalSpacing(10);

    auto *directionCombo = new QComboBox(overviewCard);
    directionCombo->setStyleSheet(comboStyle);
    directionCombo->setFixedHeight(setupControlHeight);
    directionCombo->setFocusPolicy(Qt::StrongFocus);
    directionCombo->addItem(QStringLiteral("Direction: Forward"), false);
    directionCombo->addItem(QStringLiteral("Direction: Reverse"), true);
    directionCombo->setCurrentIndex(initialOptions.reverse ? 1 : 0);

    auto *modeCombo = new QComboBox(overviewCard);
    modeCombo->setStyleSheet(comboStyle);
    modeCombo->setFixedHeight(setupControlHeight);
    modeCombo->setFocusPolicy(Qt::StrongFocus);
    modeCombo->addItem(QStringLiteral("Mode: Trainer Simulation"), true);
    modeCombo->addItem(QStringLiteral("Mode: Visual-Only Free Ride"), false);
    modeCombo->setCurrentIndex((!route.hasElevation || !initialOptions.simulationEnabled) ? 1 : 0);

    auto *scaleCombo = new QComboBox(overviewCard);
    scaleCombo->setStyleSheet(comboStyle);
    scaleCombo->setFixedHeight(setupControlHeight);
    scaleCombo->setFocusPolicy(Qt::StrongFocus);
    scaleCombo->addItem(QStringLiteral("Difficulty: Gentle (70%)"), 70.0);
    scaleCombo->addItem(QStringLiteral("Difficulty: Realistic (100%)"), 100.0);
    scaleCombo->addItem(QStringLiteral("Difficulty: Hard (125%)"), 125.0);
    scaleCombo->addItem(QStringLiteral("Difficulty: Half (50%)"), 50.0);
    scaleCombo->addItem(QStringLiteral("Difficulty: Max (150%)"), 150.0);
    const int scaleIdx = scaleCombo->findData(initialOptions.gradeScalePercent);
    scaleCombo->setCurrentIndex(scaleIdx >= 0 ? scaleIdx : 1);

    auto *repeatCombo = new QComboBox(overviewCard);
    repeatCombo->setStyleSheet(comboStyle);
    repeatCombo->setFixedHeight(setupControlHeight);
    repeatCombo->setFocusPolicy(Qt::StrongFocus);
    for (int r = 1; r <= 6; ++r) {
        repeatCombo->addItem(QStringLiteral("Repeat: %1x").arg(r), r);
    }
    repeatCombo->setCurrentIndex(qBound(0, initialOptions.repeatCount - 1, 5));

    populatePreview(initialOptions.reverse ? RouteAnalyzer::reverseRoute(route) : route, initialOptions.reverse);

    setupGrid->addWidget(directionCombo, 0, 0);
    setupGrid->addWidget(modeCombo, 0, 1);
    setupGrid->addWidget(scaleCombo, 1, 0);
    setupGrid->addWidget(repeatCombo, 1, 1);
    overviewLayout->addLayout(setupGrid);

    connect(directionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog, [&](int) {
        if (directionCombo->currentData().toBool()) {
            populatePreview(RouteAnalyzer::reverseRoute(route), true);
        } else {
            populatePreview(route, false);
        }
    });

    columnsLayout->addWidget(segmentsCard, 38);
    columnsLayout->addWidget(overviewCard, 62);
    dialog.middleLayout()->addWidget(columnsHost, 0, Qt::AlignHCenter);

    const bool trainerConnected = m_sensors.hasConnectedRole(QStringLiteral("trainer"));
    auto *trainerStatus = new QLabel(trainerConnected
        ? QStringLiteral("Trainer connected · ready for slope simulation")
        : QStringLiteral("No trainer connected · will run as visual progress"), dialog.bottomZone());
    trainerStatus->setStyleSheet(trainerConnected
        ? QString("font-size:%1px;font-weight:700;color:#69ff94;background:transparent;border:0;").arg(controlPx)
        : QString("font-size:%1px;font-weight:600;color:#f5bd4f;background:transparent;border:0;").arg(controlPx));

    auto *ride = makeFullscreenIconButton(QStringLiteral(":/icons/button_play.png"),
                                          m.buttonIconSize,
                                          QStringLiteral("Ride Route"),
                                          dialog.bottomZone());
    dialog.bottomBar()->addWidget(trainerStatus, 1);
    dialog.bottomBar()->addWidget(ride);

    QWidget::setTabOrder(segmentList, routePositionSlider);
    QWidget::setTabOrder(routePositionSlider, directionCombo);
    QWidget::setTabOrder(directionCombo, modeCombo);
    QWidget::setTabOrder(modeCombo, scaleCombo);
    QWidget::setTabOrder(scaleCombo, repeatCombo);
    QWidget::setTabOrder(repeatCombo, ride);

    bool shouldRide = false;
    RouteRideOptions rideOptions;

    connect(ride, &QPushButton::clicked, &dialog, [&] {
        rideOptions.reverse = directionCombo->currentData().toBool();
        rideOptions.simulationEnabled = modeCombo->currentData().toBool();
        rideOptions.gradeScalePercent = scaleCombo->currentData().toDouble();
        rideOptions.repeatCount = repeatCombo->currentData().toInt();
        shouldRide = true;
        dialog.accept();
    });

    m_previewRideCommandHandler = [&](const QStringList &args, QString *message, bool *isError) -> bool {
        if (isError) *isError = false;
        if (args.size() != 2) {
            if (isError) *isError = true;
            if (message) *message = QStringLiteral("Usage: /ride <speed-in-kmh> | /ride pause | /ride resume | /ride start");
            return false;
        }
        const QString sub = args.at(1).toLower();
        if (sub == QLatin1String("pause")) {
            previewSimTimer.stop();
            previewSimRunning = false;
            if (message) *message = QStringLiteral("Preview ride paused at %1 km.")
                .arg(previewSimDistanceMeters / 1000.0, 0, 'f', 2);
            return true;
        }
        if (sub == QLatin1String("resume")) {
            if (previewSimSpeedKmh <= 0.0) {
                if (isError) *isError = true;
                if (message) *message = QStringLiteral("No preview ride speed set. Use /ride <speed-in-kmh>.");
                return false;
            }
            if (previewRoute.distanceMeters <= 0.0 ||
                previewSimDistanceMeters >= previewRoute.distanceMeters - 0.1) {
                if (isError) *isError = true;
                if (message) *message = QStringLiteral("Preview ride is at the end of the route. Use /ride start to reset.");
                return false;
            }
            previewSimRunning = true;
            previewSimClock.restart();
            previewSimTimer.start();
            if (message) *message = QStringLiteral("Preview ride resumed at %1 km/h.")
                .arg(previewSimSpeedKmh, 0, 'f', 1);
            return true;
        }
        if (sub == QLatin1String("start")) {
            previewSimTimer.stop();
            previewSimRunning = false;
            previewSimDistanceMeters = 0.0;
            updatePreviewCameraAt(0.0);
            if (message) *message = QStringLiteral("Preview ride reset to start (paused).");
            return true;
        }
        bool ok = false;
        const double speedKmh = sub.toDouble(&ok);
        if (!ok || !std::isfinite(speedKmh) || speedKmh <= 0.0 || speedKmh > 150.0) {
            if (isError) *isError = true;
            if (message) *message = QStringLiteral("Usage: /ride <speed-in-kmh> (1–150) | /ride pause | /ride resume | /ride start");
            return false;
        }
        if (previewRoute.distanceMeters <= 0.0) {
            if (isError) *isError = true;
            if (message) *message = QStringLiteral("Preview route has zero length.");
            return false;
        }
        previewSimSpeedKmh = speedKmh;
        if (previewSimDistanceMeters >= previewRoute.distanceMeters - 0.1)
            previewSimDistanceMeters = 0.0;
        previewSimRunning = true;
        previewSimClock.restart();
        previewSimTimer.start();
        if (message) *message = QStringLiteral("Preview ride started at %1 km/h.")
            .arg(previewSimSpeedKmh, 0, 'f', 1);
        return true;
    };

    ride->setFocus();
    dialog.execFullscreen();
    previewSimTimer.stop();
    m_previewRideCommandHandler = {};
    if (shouldRide) startRouteRide(routeId, rideOptions);
}

void MainWindow::importWorkout()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Upload training plan"),
        {},
        QStringLiteral("Training plans (*.fit *.zwo);;FIT workouts (*.fit);;Zwift workouts (*.zwo)"));
    if (path.isEmpty()) return;

    Workout workout;
    QString error;
    const QString ext = QFileInfo(path).suffix().toLower();
    bool isFit = (ext == QStringLiteral("fit"));
    if (!isFit && ext != QStringLiteral("zwo")) {
        QFile probe(path);
        if (probe.open(QIODevice::ReadOnly)) {
            const QByteArray head = probe.read(12);
            isFit = (head.size() >= 12 && head.mid(8, 4) == ".FIT");
        }
    }

    const bool ok = isFit
        ? FitImporter::readFile(path, m_repository.ftp(), &workout, &error)
        : ZwoImporter::readFile(path, &workout, &error);
    if (!ok) {
        qWarning() << "[UI] Workout upload failed for" << path << ":" << error;
        showAppError(this, QStringLiteral("Upload failed"), error);
        return;
    }
    if (!m_repository.addWorkout(workout, &error)) {
        qCritical() << "[UI] Failed to store uploaded workout:" << error;
        showAppError(this, QStringLiteral("Database error"), error);
        return;
    }
    qInfo() << "[UI] Uploaded workout" << workout.name << "from" << path;
    refreshWorkouts();
    setLibrarySection(0);
}
void MainWindow::editFtp()
{
    bool accepted=false;const int value=QInputDialog::getInt(this,"Functional Threshold Power","FTP in watts:",m_repository.ftp(),50,1000,1,&accepted);if(!accepted)return;
    QString error;
    if(!m_repository.setFtp(value,&error)) {
        showAppError(this, QStringLiteral("Could not save FTP"), error);
        return;
    }
}
void MainWindow::openSelectedWorkout()
{
    if (!m_workoutTable) return;
    const int row = m_workoutTable->currentRow();
    if (row < 0) {
        showAppNotice(this, QStringLiteral("Select workout"), QStringLiteral("Select a workout first."));
        return;
    }
    const int column = qMax(0, m_workoutTable->currentColumn());
    if (QWidget *cell = m_workoutTable->cellWidget(row, column)) {
        if (auto *button = cell->findChild<QPushButton *>()) {
            if (button->isEnabled()) button->click();
            return;
        }
    }
    if (auto *item = m_workoutTable->item(row, 1))
        openWorkoutDetail(item->data(Qt::UserRole).toLongLong());
}

void MainWindow::openSelectedActivity()
{
    if (!m_activityTable) return;
    const int row = m_activityTable->currentRow();
    if (row < 0) {
        showAppNotice(this, QStringLiteral("Select activity"), QStringLiteral("Select an activity first."));
        return;
    }
    const int column = qMax(0, m_activityTable->currentColumn());
    if (QWidget *cell = m_activityTable->cellWidget(row, column)) {
        if (auto *button = cell->findChild<QPushButton *>()) {
            if (button->isEnabled()) button->click();
            return;
        }
    }
    if (auto *item = m_activityTable->item(row, 1))
        openActivityResult(item->data(Qt::UserRole).toLongLong());
}

void MainWindow::startWorkoutById(qint64 workoutId, bool autoStartWithCountdown)
{
    if (m_routeRideActive) {
        m_routeRideEngine.stop();
        m_routeRideActive = false;
        m_sensors.setTrainerTargetPower(-1);
    }
    Workout workout;
    QString error;
    if (!m_repository.workoutById(workoutId, &workout, &error)) {
        qCritical() << "[UI] Failed to load workout id=" << workoutId << ":" << error;
        showAppError(this, QStringLiteral("Workout error"), error);
        return;
    }
    if (workout.intervals.isEmpty()) {
        qWarning() << "[UI] Cannot start workout id=" << workoutId << ": no executable intervals";
        showAppError(this, QStringLiteral("No intervals"), QStringLiteral("This workout has no executable interval data."));
        return;
    }
    qInfo() << "[UI] Opening activity session for workout id=" << workoutId << "name=" << workout.name;
    m_routeRideActive = false;
    m_displayWorkout = workout;
    m_voiceCoach.reset();
    const int ftp = m_repository.ftp();
    m_voiceFtp = ftp;
    QSettings settings;
    const int maxHr = qBound(100, settings.value("profile/maxHeartRate", 180).toInt(), 240);
    const double weightKg = settings.value("profile/weightKg", 82).toDouble();
    const TelemetryLineStyle hrLineStyle = m_repository.heartRateLineStyle();
    const TelemetryLineStyle powerLineStyle = m_repository.powerLineStyle();
    const TelemetryLineStyle hrvLineStyle = m_repository.hrvLineStyle();

    if (!m_sensors.hasPendingBleReconnect()) {
        m_sensors.stopDiscovery();
    }

    m_powerMatch.reset();
    m_lastPowerMatchTickMs = 0;
    m_engine.loadWorkout(workout, ftp);
    if (m_activityPage) {
        m_activityPage->loadSession(workout, ftp, maxHr, weightKg, hrLineStyle, powerLineStyle, hrvLineStyle);
    }
    m_pages->setCurrentIndex(1);
    updateExecution(m_engine.snapshot());
    if (m_activityPage) {
        QPointer<ActivitySessionWidget> pageGuard(m_activityPage);
        QTimer::singleShot(0, m_activityPage, [pageGuard] {
            if (pageGuard) pageGuard->focusStartButton();
        });
    }
    if (autoStartWithCountdown && m_activityPage) {
        m_activityPage->triggerStartWithCountdown();
    }
}


void MainWindow::startRouteRide(qint64 routeId, const RouteRideOptions &options)
{
    GpxRoute route;
    QString error;
    if (!m_routeRepository.routeById(routeId, &route, &error)) {
        showAppError(this, QStringLiteral("Route could not be loaded"), error);
        return;
    }
    if (!route.isValid()) {
        showAppError(this, QStringLiteral("Invalid route"),
            QStringLiteral("This route does not contain enough valid points to start a ride."));
        return;
    }
    if (route.processingVersion < 3 && RouteAnalyzer::analyze(&route, RouteAnalysisOptions{})) {
        m_routeRepository.updateRoute(route);
    }
    m_terrainSourceRoute = route;
    m_terrainReverse = options.reverse;
    m_terrainCamera.reset();
    m_terrainCameraClock.start();
    m_terrainLapIndex = -1;
    m_activeTerrainSceneReady = false;
    if (options.reverse) {
        route = RouteAnalyzer::reverseRoute(route);
        if (!route.isValid()) {
            showAppError(this, QStringLiteral("Invalid route"),
                QStringLiteral("This route could not be reversed."));
            return;
        }
    }
    if (options.repeatCount > 1) {
        route = RouteAnalyzer::repeatRoute(route, options.repeatCount);
        route.name = QStringLiteral("%1 (%2x)").arg(route.name).arg(qBound(1, options.repeatCount, 6));
    }

    m_activeRoute = route;
    m_routeRideActive = true;
    m_routeRideSimulationEnabled = options.simulationEnabled;
    m_lastRouteId = routeId;
    m_lastRouteOptions = options;
    m_voiceCoach.reset();
    const int ftp = m_repository.ftp();
    m_voiceFtp = ftp;
    QSettings settings;
    const int maxHr = qBound(100, settings.value("profile/maxHeartRate", 180).toInt(), 240);
    const double weightKg = settings.value("profile/weightKg", 82).toDouble();
    const TelemetryLineStyle hrLineStyle = m_repository.heartRateLineStyle();
    const TelemetryLineStyle powerLineStyle = m_repository.powerLineStyle();
    const TelemetryLineStyle hrvLineStyle = m_repository.hrvLineStyle();

    if (!m_sensors.hasPendingBleReconnect())
        m_sensors.stopDiscovery();

    m_powerMatch.reset();
    m_lastPowerMatchTickMs = 0;
    m_lastPowerMatchCommandWatts = 0;

    // Share the established recording/session shell with a non-persisted FreeRide
    // placeholder. Route distance, grade and terrain progression stay in the
    // dedicated route engine and are never added to the Workouts library.
    Workout routeSession;
    routeSession.name = route.name;
    routeSession.description = QStringLiteral("GPX route ride");
    routeSession.durationSeconds = 24 * 60 * 60;
    WorkoutInterval freeRide;
    freeRide.name = QStringLiteral("Route simulation");
    freeRide.durationSeconds = routeSession.durationSeconds;
    freeRide.isFreeRide = true;
    routeSession.intervals.append(freeRide);

    m_displayWorkout = routeSession;
    m_engine.loadWorkout(routeSession, ftp);
    m_routeRideEngine.loadRoute(route, options.gradeScalePercent, options.maxUphillPercent,
                                options.maxDownhillPercent, weightKg, ftp);
    if (m_activityPage) {
        m_activityPage->loadSession(routeSession, ftp, maxHr, weightKg,
                                    hrLineStyle, powerLineStyle, hrvLineStyle);
        m_activityPage->setRouteMode(route);
        QVector<Terrain3D::TerrainMeshChunk> terrainChunks;
        QString terrainSceneError;
        if (m_terrainPreparation &&
            m_terrainPreparation->loadSceneChunks(routeId, &terrainChunks, &terrainSceneError)) {
            m_activeTerrainSceneReady = true;
            const bool hasOrigin = !m_terrainSourceRoute.points.isEmpty();
            const double origLat = hasOrigin ? m_terrainSourceRoute.points.constFirst().latitude : 0.0;
            const double origLon = hasOrigin ? m_terrainSourceRoute.points.constFirst().longitude : 0.0;
            m_activityPage->setTerrainScene(
                std::make_shared<const QVector<Terrain3D::TerrainMeshChunk>>(std::move(terrainChunks)),
                origLat, origLon, hasOrigin);
        } else {
            m_activeTerrainSceneReady = false;
            m_activityPage->clearTerrainScene();
            if (!terrainSceneError.isEmpty())
                qWarning() << "[TERRAIN] 3D route scene unavailable; continuing in 2D:" << terrainSceneError;
        }
    }
    m_pages->setCurrentIndex(1);
    updateExecution(m_engine.snapshot());
    updateRouteRide(m_routeRideEngine.snapshot());
    if (m_activityPage) {
        QPointer<ActivitySessionWidget> pageGuard(m_activityPage);
        QTimer::singleShot(0, m_activityPage, [pageGuard] {
            if (pageGuard) pageGuard->focusStartButton();
        });
    }
    qInfo() << "[ROUTE] Prepared route ride" << route.name
            << "distanceM=" << route.distanceMeters
            << "hasElevation=" << route.hasElevation
            << "points=" << route.points.size();
}

void MainWindow::updateRouteRide(const RouteRideSnapshot &snapshot)
{
    if (!m_routeRideActive) return;
    const bool active = m_audioCoachEnabled && m_voiceCoachEnabled &&
        QGuiApplication::applicationState() == Qt::ApplicationActive;
    m_voiceCoach.observeRoute(snapshot, m_activeRoute, active, m_voiceClock.elapsed());
    if (snapshot.state == RouteRideSnapshot::State::Running &&
        m_engine.snapshot().state == WorkoutSnapshot::State::Running &&
        m_activeRoute.hasElevation && m_routeRideSimulationEnabled) {
        m_sensors.setTrainerSimulationGrade(snapshot.simulatedGradePercent);
    } else {
        m_sensors.setTrainerTargetPower(-1);
    }
    if (m_activityPage)
        m_activityPage->applyRouteSnapshot(snapshot);

    if (m_activeTerrainSceneReady && m_activityPage &&
        m_activityPage->hasTerrainScene() && m_terrainSourceRoute.isValid() && m_terrainSourceRoute.distanceMeters > 0.0) {
        const double baseDistance = m_terrainSourceRoute.distanceMeters;
        const double routeDistance = qBound(0.0, snapshot.routePositionMeters,
                                            m_activeRoute.distanceMeters);
        int lapIndex = 0;
        double localDistance = 0.0;
        if (routeDistance >= m_activeRoute.distanceMeters - 1e-6) {
            lapIndex = qMax(0, m_lastRouteOptions.repeatCount - 1);
            localDistance = baseDistance;
        } else {
            lapIndex = qMax(0, qFloor(routeDistance / baseDistance));
            localDistance = routeDistance - lapIndex * baseDistance;
        }
        localDistance = qBound(0.0, localDistance, baseDistance);
        if (lapIndex != m_terrainLapIndex) {
            m_terrainCamera.reset();
            m_terrainLapIndex = lapIndex;
        }
        const double sourceDistance = m_terrainReverse
            ? baseDistance - localDistance : localDistance;
        Terrain3D::TerrainCameraSettings cameraSettings;
        cameraSettings.reverseDirection = m_terrainReverse;
        Terrain3D::TerrainCameraPose cameraPose;
        const double deltaSeconds = m_terrainCameraClock.isValid()
            ? qBound(0.001, m_terrainCameraClock.restart() / 1000.0, 0.25)
            : 1.0 / 30.0;
        if (m_terrainCamera.updateForRoute(m_terrainSourceRoute, sourceDistance,
                                           deltaSeconds, cameraSettings, &cameraPose))
            m_activityPage->setTerrainCameraPose(cameraPose);
    }
}

void MainWindow::handleDebugCommand(const QString &command)
{
    if (!m_debugConsole) return;
    const QString cmd = command.section(QLatin1Char(' '), 0, 0).toLower();
    if (cmd == QStringLiteral("/log")) {
        const QStringList args = command.trimmed().split(QRegularExpression(QStringLiteral("\\s+")),
                                                         Qt::SkipEmptyParts);
        const QString logPath = qApp->property("kinetiqoLogPath").toString();
        if (args.size() == 3 && args.at(1).compare(QStringLiteral("print"), Qt::CaseInsensitive) == 0) {
            if (args.at(2).compare(QStringLiteral("start"), Qt::CaseInsensitive) == 0) {
                m_debugConsole->startLogPrint(logPath);
            } else if (args.at(2).compare(QStringLiteral("stop"), Qt::CaseInsensitive) == 0) {
                m_debugConsole->stopLogPrint();
            } else {
                m_debugConsole->appendError(QStringLiteral("Usage: /log print start|stop"));
            }
        } else if (args.size() == 2 && args.at(1).compare(QStringLiteral("download"), Qt::CaseInsensitive) == 0) {
            if (logPath.isEmpty() || !QFileInfo::exists(logPath)) {
                m_debugConsole->appendError(QStringLiteral("Application log file does not exist."));
                return;
            }
            const QString suggestedName = QStringLiteral("kinetiqo-trainer-%1.log")
                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
            const QString destination = QFileDialog::getSaveFileName(
                this, QStringLiteral("Save application log"),
                QDir::home().filePath(suggestedName),
                QStringLiteral("Log files (*.log);;All files (*)"));
            if (destination.isEmpty()) return;
            QFile source(logPath);
            QSaveFile target(destination);
            if (!source.open(QIODevice::ReadOnly) || !target.open(QIODevice::WriteOnly)) {
                m_debugConsole->appendError(QStringLiteral("Could not open log for download: %1")
                    .arg(source.isOpen() ? target.errorString() : source.errorString()));
                return;
            }
            const QByteArray contents = source.readAll();
            if (source.error() != QFileDevice::NoError || target.write(contents) != contents.size() ||
                !target.commit()) {
                const QString error = target.errorString().isEmpty()
                    ? source.errorString() : target.errorString();
                target.cancelWriting();
                m_debugConsole->appendError(QStringLiteral("Log download failed: %1").arg(error));
                return;
            }
            m_debugConsole->appendLine(QStringLiteral("Log saved to %1 (%2 bytes).")
                .arg(QDir::toNativeSeparators(destination)).arg(contents.size()));
            qInfo() << "[LOG] User exported application log to" << destination
                    << "bytes=" << contents.size();
        } else if (args.size() >= 2 && args.at(1).compare(QStringLiteral("level"), Qt::CaseInsensitive) == 0) {
            if (args.size() == 2) {
                m_debugConsole->appendLine(QStringLiteral("Console log level: %1 (allowed: %2)")
                    .arg(logLevelCanonicalName(m_debugConsole->consoleLogLevel()), logLevelOptionsText()));
            } else if (args.size() == 3) {
                LogLevel level = LogLevel::Debug;
                QString canonical;
                if (!parseLogLevel(args.at(2), &level, &canonical)) {
                    m_debugConsole->appendError(QStringLiteral("Invalid log level '%1'. Allowed: %2")
                        .arg(args.at(2), logLevelOptionsText()));
                } else {
                    m_debugConsole->setConsoleLogLevel(level);
                    m_debugConsole->appendLine(QStringLiteral("Console log level set to %1 (console display only).").arg(canonical));
                }
            } else {
                m_debugConsole->appendError(QStringLiteral("Usage: /log level <%1>").arg(logLevelOptionsText()));
            }
        } else {
            m_debugConsole->appendError(QStringLiteral("Usage: /log print start|stop  |  /log level <%1>  |  /log download")
                .arg(logLevelOptionsText()));
        }
    } else if (cmd == QStringLiteral("/ride")) {
        if (!m_previewRideCommandHandler) {
            m_debugConsole->appendError(QStringLiteral("Route preview is not open."));
            return;
        }
        const QStringList args = command.trimmed().split(QRegularExpression(QStringLiteral("\\s+")),
                                                         Qt::SkipEmptyParts);
        QString msg;
        bool isError = false;
        m_previewRideCommandHandler(args, &msg, &isError);
        if (!msg.isEmpty()) {
            if (isError) m_debugConsole->appendError(msg);
            else m_debugConsole->appendLine(msg);
        }
    } else if (cmd == QStringLiteral("/renderer")) {
        const QStringList parts = command.trimmed().split(QRegularExpression(QStringLiteral("\\s+")),
                                                          Qt::SkipEmptyParts);
        auto *activeView = m_activePreviewTerrainView
            ? qobject_cast<Terrain3D::Terrain3DViewWidget *>(m_activePreviewTerrainView.data())
            : (m_activityPage ? m_activityPage->terrainView() : nullptr);
        const QString sub = parts.size() >= 2 ? parts.at(1).toLower() : QStringLiteral("status");
        QSettings settings;
        if (sub == QStringLiteral("status")) {
            const QString mode = settings.value(QStringLiteral("terrain3d/renderer"),
                                                QStringLiteral("auto")).toString();
            const QString guard = settings.value(QStringLiteral("terrain3d/gpuBlockedByCrashGuard")).toString();
            if (!activeView) {
                m_debugConsole->appendLine(QStringLiteral("Renderer mode=%1 crashGuard=%2 (open a route to inspect live GPU stats)")
                    .arg(mode, guard.isEmpty() ? QStringLiteral("none") : guard));
                return;
            }
            const auto d = activeView->renderDiagnostics();
            const double vramMb = static_cast<double>(d.gpuBufferBytes + d.gpuTextureBytes) / (1024.0 * 1024.0);
            m_debugConsole->appendLine(QStringLiteral(
                "Renderer=%1 backend=%2 device=%3 (vendor=0x%4 type=%5) mode=%6 quality=%7 hud=%8")
                .arg(d.usingGpu ? QStringLiteral("GPU") : QStringLiteral("CPU"),
                     d.backendName.isEmpty() ? QStringLiteral("cpu") : d.backendName,
                     d.deviceName.isEmpty() ? QStringLiteral("-") : d.deviceName)
                .arg(d.vendorId, 0, 16)
                .arg(d.deviceType.isEmpty() ? QStringLiteral("-") : d.deviceType,
                     mode, activeView->qualityPreset(),
                     activeView->diagnosticsEnabled() ? QStringLiteral("on") : QStringLiteral("off")));
            m_debugConsole->appendLine(QStringLiteral(
                "Frame=%1 ms avg=%2 ms | Chunks %3/%4 | Tris %5/%6 | Draws=%7 | VRAM=%8 MB | Cache h/m/e=%9/%10/%11 | Size=%12x%13")
                .arg(d.frameCpuMs, 0, 'f', 2).arg(d.averageFrameMs, 0, 'f', 2)
                .arg(d.visibleChunks).arg(d.totalChunks)
                .arg(d.visibleTriangles).arg(d.totalTriangles)
                .arg(d.drawCalls).arg(vramMb, 0, 'f', 1)
                .arg(d.cacheHits).arg(d.cacheMisses).arg(d.cacheEvictions)
                .arg(d.framebufferSize.width()).arg(d.framebufferSize.height()));
            if (!d.fallbackReason.isEmpty()) {
                m_debugConsole->appendLine(QStringLiteral("Fallback reason: %1").arg(d.fallbackReason));
            }
        } else if (sub == QStringLiteral("hud") && parts.size() >= 3) {
            const QString val = parts.at(2).toLower();
            if (val != QLatin1String("on") && val != QLatin1String("off")) {
                m_debugConsole->appendError(QStringLiteral("Usage: /renderer hud on|off"));
                return;
            }
            const bool on = (val == QLatin1String("on"));
            settings.setValue(QStringLiteral("terrain3d/showDiagnostics"), on);
            if (activeView) activeView->setDiagnosticsEnabled(on);
            if (m_activityPage && m_activityPage->terrainView())
                m_activityPage->terrainView()->setDiagnosticsEnabled(on);
            m_debugConsole->appendLine(QStringLiteral("3D diagnostics HUD: %1").arg(on ? QStringLiteral("on") : QStringLiteral("off")));
        } else if (sub == QStringLiteral("mode") && parts.size() >= 3) {
            const QString val = parts.at(2).toLower();
            if (val != QLatin1String("auto") && val != QLatin1String("gpu") && val != QLatin1String("cpu")) {
                m_debugConsole->appendError(QStringLiteral("Usage: /renderer mode auto|gpu|cpu"));
                return;
            }
            settings.setValue(QStringLiteral("terrain3d/renderer"), val);
            m_debugConsole->appendLine(QStringLiteral("Saved renderer mode=%1 (takes effect next time a route 3D view opens).").arg(val));
        } else if (sub == QStringLiteral("quality") && parts.size() >= 3) {
            const QString val = parts.at(2).toLower();
            if (val != QLatin1String("low") && val != QLatin1String("balanced") && val != QLatin1String("high")) {
                m_debugConsole->appendError(QStringLiteral("Usage: /renderer quality low|balanced|high"));
                return;
            }
            settings.setValue(QStringLiteral("terrain3d/qualityPreset"), val);
            if (activeView) activeView->setQualityPreset(val);
            if (m_activityPage && m_activityPage->terrainView())
                m_activityPage->terrainView()->setQualityPreset(val);
            m_debugConsole->appendLine(QStringLiteral("3D quality preset=%1").arg(val));
        } else if (sub == QStringLiteral("clear-guard")) {
            settings.remove(QStringLiteral("terrain3d/gpuBlockedByCrashGuard"));
            settings.remove(QStringLiteral("terrain3d/initPendingBackend"));
            m_debugConsole->appendLine(QStringLiteral("Cleared 3D GPU crash guard."));
        } else {
            m_debugConsole->appendError(QStringLiteral(
                "Usage: /renderer [status] | hud on|off | mode auto|gpu|cpu | quality low|balanced|high | clear-guard"));
        }
    } else if (cmd == QStringLiteral("/gps")) {
        const bool gpxRideActive = m_routeRideActive && m_activityPage && m_pages &&
            m_pages->currentWidget() == m_activityPage && m_activeRoute.isValid();
        if (!gpxRideActive) {
            m_debugConsole->appendLine(QStringLiteral("GPS not available"));
            return;
        }
        const double routeDistance = qBound(0.0, m_routeRideEngine.snapshot().routePositionMeters,
                                            m_activeRoute.distanceMeters);
        const RoutePosition pos = RouteAnalyzer::positionAtDistance(m_activeRoute, routeDistance);
        if (!pos.hasPosition) {
            m_debugConsole->appendLine(QStringLiteral("GPS not available"));
            return;
        }
        const QString latHem = pos.latitude >= 0.0 ? QStringLiteral("N") : QStringLiteral("S");
        const QString lonHem = pos.longitude >= 0.0 ? QStringLiteral("E") : QStringLiteral("W");
        if (pos.hasElevation) {
            m_debugConsole->appendLine(QStringLiteral("%1° %2, %3° %4 · %5 m")
                .arg(qAbs(pos.latitude), 0, 'f', 6).arg(latHem)
                .arg(qAbs(pos.longitude), 0, 'f', 6).arg(lonHem)
                .arg(qRound(pos.elevationMeters)));
        } else {
            m_debugConsole->appendLine(QStringLiteral("%1° %2, %3° %4")
                .arg(qAbs(pos.latitude), 0, 'f', 6).arg(latHem)
                .arg(qAbs(pos.longitude), 0, 'f', 6).arg(lonHem));
        }
    } else if (cmd == QStringLiteral("/devices")) {
        const QStringList lines = m_sensors.connectedDeviceDetails();
        if (lines.isEmpty()) {
            m_debugConsole->appendLine(QStringLiteral("No devices connected."));
        } else {
            for (const QString &line : lines) m_debugConsole->appendLine(line);
        }
        const WorkoutTelemetry t = m_engine.snapshot().telemetry;
        m_debugConsole->appendLine(QStringLiteral("Telemetry: power %1 · cadence %2 · HR %3 · speed %4")
            .arg(t.powerAvailable ? QStringLiteral("%1 W").arg(qRound(t.powerWatts)) : QStringLiteral("-"),
                 t.cadenceAvailable ? QStringLiteral("%1 rpm").arg(t.cadenceRpm) : QStringLiteral("-"),
                 t.heartRateAvailable ? QStringLiteral("%1 bpm").arg(t.heartRateBpm) : QStringLiteral("-"),
                 t.speedAvailable ? QStringLiteral("%1 km/h").arg(t.speedKmh, 0, 'f', 1) : QStringLiteral("-")));
    } else if (cmd == QStringLiteral("/finish")) {
        const auto state = m_engine.snapshot().state;
        const bool recording = m_activityPage && m_pages && m_pages->currentWidget() == m_activityPage &&
            (state == WorkoutSnapshot::State::Running || state == WorkoutSnapshot::State::Paused);
        if (!recording) {
            m_debugConsole->appendError(QStringLiteral("No activity recording"));
            return;
        }
        m_debugConsole->hideConsole();
        m_engine.skipToEnd();
    } else if (cmd == QStringLiteral("/forward")) {
        const auto state = m_engine.snapshot().state;
        const bool recording = m_activityPage && m_pages && m_pages->currentWidget() == m_activityPage &&
            (state == WorkoutSnapshot::State::Running || state == WorkoutSnapshot::State::Paused);
        if (!recording) {
            m_debugConsole->appendError(QStringLiteral("No activity recording"));
            return;
        }
        const QRegularExpressionMatch match = QRegularExpression(
            QStringLiteral("^/forward\\s+(\\d+)\\s*([sm])$"),
            QRegularExpression::CaseInsensitiveOption).match(command.trimmed());
        const qint64 amount = match.hasMatch() ? match.captured(1).toLongLong() : 0;
        if (!match.hasMatch() || amount <= 0 || amount > 100000) {
            m_debugConsole->appendError(QStringLiteral("Usage: /forward <x>s or /forward <x>m"));
            return;
        }
        const int seconds = static_cast<int>(match.captured(2).toLower() == QStringLiteral("m") ? amount * 60 : amount);
        m_debugConsole->hideConsole();
        m_engine.skipForward(seconds);
    } else if (cmd == QStringLiteral("/version")) {
        const QDate buildDate = QLocale::c().toDate(QString::fromLatin1(__DATE__).simplified(), QStringLiteral("MMM d yyyy"));
        m_debugConsole->appendLine(QStringLiteral("Kinetiqo Trainer %1 · built %2 %3 · Qt %4")
            .arg(QString::fromLatin1(KINETIQO_TRAINER_VERSION),
                 buildDate.isValid() ? buildDate.toString(Qt::ISODate) : QString::fromLatin1(__DATE__),
                 QString::fromLatin1(__TIME__),
                 QString::fromLatin1(qVersion())));
    } else if (cmd == QStringLiteral("/help")) {
        m_debugConsole->appendLine(QStringLiteral(
            "Commands are case-insensitive; use Up/Down arrows for history.\n"
            "/help  show this command list\n"
            "/ride <speed-in-kmh>|pause|resume|start  simulate riding in route preview mode\n"
            "/gps  show current GPS coordinates during a GPX-controlled ride\n"
            "/renderer [status]|hud on|off|mode auto|gpu|cpu|quality low|balanced|high|clear-guard  inspect or control 3D renderer\n"
            "/devices  list connected sensors and current telemetry\n"
            "/finish  finish the active ride immediately\n"
            "/forward <x>s|<x>m  move the active ride forward by seconds or minutes\n"
            "/version  show application version, build date and Qt version\n"
            "/log print start  stream the latest visible log lines in this console\n"
            "/log print stop  stop live log output\n"
            "/log level <%1>  set console-only log filter level (aliases: DBG, WARNING, ERR, CRITICAL, CRIT, NONE)\n"
            "/log download  save the complete application log to a file")
            .arg(logLevelOptionsText()));
    } else {
        m_debugConsole->appendError(QStringLiteral("Unknown command: %1 (try /help)").arg(command));
    }
}

void MainWindow::recoverInterruptedRide()
{
    const QString path = ActivitySessionWidget::checkpointFilePath();
    QFile file(path);
    if (!file.exists()) return;
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject()) {
        QFile::remove(path);
        return;
    }
    RecordedActivity recovered = RecordedActivity::fromJson(doc.object());
    if (recovered.samples.isEmpty()) {
        QFile::remove(path);
        return;
    }
    if (!recovered.workoutName.endsWith(QStringLiteral(" (recovered)"))) {
        recovered.workoutName += QStringLiteral(" (recovered)");
    }
    qint64 insertedId = 0;
    QString err;
    if (m_repository.addActivity(recovered, &insertedId, &err) && insertedId > 0) {
        qInfo() << "[RECOVERY] Saved interrupted ride id=" << insertedId
                << "name=" << recovered.workoutName
                << "samples=" << recovered.samples.size();
        QFile::remove(path);
        refreshActivities();
    } else {
        qWarning() << "[RECOVERY] Failed to save interrupted ride:" << err;
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_activityPage && m_activityPage->hasUnsavedRecording()) {
        m_activityPage->flushPendingRrIntervals(m_engine);
        RecordedActivity recorded = m_activityPage->buildRecordedActivity();
        if (!recorded.workoutName.endsWith(QStringLiteral(" (recovered)"))) {
            recorded.workoutName += QStringLiteral(" (recovered)");
        }
        qint64 insertedId = 0;
        QString err;
        if (m_repository.addActivity(recorded, &insertedId, &err) && insertedId > 0) {
            m_activityPage->markRecordingSaved();
            qInfo() << "[RECOVERY] Saved interrupted ride on close id=" << insertedId
                    << "name=" << recorded.workoutName;
        }
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::finishCurrentActivity(bool returnToLibrary)
{
    // Stop/Back during the FINISH phase must not store the already saved recording again.
    if (m_activityPage && m_activityPage->hasUnsavedRecording()) {
        m_lastFinishedActivityId = 0;
        m_activityPage->flushPendingRrIntervals(m_engine);
        const RecordedActivity recorded = m_activityPage->buildRecordedActivity();
        qint64 insertedId = 0;
        QString err;
        if (!m_repository.addActivity(recorded, &insertedId, &err)) {
            showAppError(this, QStringLiteral("Database error"), err);
        } else if (insertedId > 0) {
            m_activityPage->markRecordingSaved();
            m_lastFinishedActivityId = insertedId;
            const bool autoGarmin = m_garminSync.autoUpload() && m_garminSync.hasCredentials();
            const bool autoStrava = m_stravaSync.autoUpload() && m_stravaSync.hasCredentials();
            const bool autoIntervals = m_intervalsSync.autoUpload() && m_intervalsSync.hasCredentials();
            if (!returnToLibrary && m_activityPage && (autoGarmin || autoStrava || autoIntervals)) {
                QStringList targets;
                if (autoGarmin) targets << QStringLiteral("Garmin Connect");
                if (autoStrava) targets << QStringLiteral("Strava");
                if (autoIntervals) targets << QStringLiteral("Intervals.icu");
                m_activityPage->setPostRideStatus(
                    QStringLiteral("Saved locally · Uploading to %1…").arg(targets.join(QStringLiteral(" & "))),
                    QColor("#65d8ff"));
            }
            m_garminSync.handleActivityRecorded(insertedId);
            m_stravaSync.handleActivityRecorded(insertedId);
            m_intervalsSync.handleActivityRecorded(insertedId);
        }
        refreshWorkouts();
        refreshActivities();
    }
    if (returnToLibrary) {
        showLibrary();
    } else {
        updateExecution(m_engine.snapshot());
        if (m_activityPage && m_activityPage->hasRecordedData()) {
            m_activityPage->showFinishOverlay();
        }
    }
}

void MainWindow::openActivityResult(qint64 activityId)
{
    qInfo() << "[UI] Opening activity result id=" << activityId;
    RecordedActivity activity;
    QString error;
    if (!m_repository.activityById(activityId, &activity, &error)) {
        qCritical() << "[UI] Failed to load activity id=" << activityId << ":" << error;
        showAppError(this, QStringLiteral("Activity error"), error);
        return;
    }
    Workout workout;
    if (!m_repository.workoutById(activity.workoutId, &workout, &error)) {
        workout.id = activity.workoutId;
        workout.name = activity.workoutName;
        workout.durationSeconds = activity.durationSeconds;
    }

    FullscreenAmbientPage resultDlg(this, QStringLiteral(":/icons/activity.png"), QStringLiteral("Activity result"),
                                    [&resultDlg] { resultDlg.accept(); });
    const FullscreenMetrics &m = resultDlg.metrics();
    const int cardRadius = qBound(18, qRound(m.screenH * 0.024), 34);
    const int titlePx = qMax(24, qRound(m.regularTextPx * 0.72));
    const int labelPx = qMax(14, qRound(m.screenH * 0.022));
    const int valuePx = qMax(24, qRound(m.screenH * 0.042));
    const int subPx = qMax(13, qRound(m.screenH * 0.019));
    const int iconPx = qMax(20, qRound(m.screenH * 0.028));

    auto *host = new QWidget(resultDlg.middleZone());
    host->setAttribute(Qt::WA_TranslucentBackground);
    host->setStyleSheet(QStringLiteral("background:transparent;"));
    host->setFixedWidth(m.contentWidth);
    host->setFixedHeight(m.maxMiddleHeight);
    auto *vl = new QVBoxLayout(host);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(qMax(12, qRound(m.screenH * 0.016)));

    const QString dtText = QDateTime::fromSecsSinceEpoch(activity.startedAtSec).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    auto *headerLbl = new QLabel(QString("%1  ·  %2  ·  %3 km  ·  %4 kJ")
                                     .arg(activity.workoutName, dtText,
                                          QString::number(activity.distanceMeters / 1000.0, 'f', 2))
                                     .arg(qRound(activity.totalWorkKj)),
                                 host);
    headerLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;").arg(titlePx));
    vl->addWidget(headerLbl);
    if (activity.routeId > 0 || !activity.routeName.trimmed().isEmpty()) {
        auto *routeInfo = new QLabel(
            QStringLiteral("ROUTE · %1 · %2 / %3 km · +%4 m ascent · -%5 m descent")
                .arg(activity.routeName)
                .arg(activity.routeCompletedDistanceMeters / 1000.0, 0, 'f', 1)
                .arg(activity.routeDistanceMeters / 1000.0, 0, 'f', 1)
                .arg(qRound(activity.routeAscentMeters))
                .arg(qRound(activity.routeDescentMeters)),
            host);
        routeInfo->setWordWrap(true);
        routeInfo->setStyleSheet(QStringLiteral(
            "font-size:14px;font-weight:700;color:#65d8ff;background:rgba(101,216,255,18);"
            "border:1px solid rgba(101,216,255,70);border-radius:8px;padding:8px 12px;"));
        vl->addWidget(routeInfo);
        GpxRoute completedRoute;
        if (activity.routeId > 0 && m_routeRepository.routeById(activity.routeId, &completedRoute)) {
            auto *resultProfile = new RouteProfileWidget(host);
            resultProfile->setCompact(true);
            resultProfile->setFixedHeight(qMax(96, qRound(m.screenH * 0.11)));
            resultProfile->setRoute(completedRoute);
            resultProfile->setProgress(activity.routeCompletedDistanceMeters);
            vl->addWidget(resultProfile);
        }
    }

    // Priority 2: Auto-FTP detection banner.
    const FtpDetectionResult ftpRes = FtpDetection::analyze(workout, activity.samples, m_repository.ftp());
    if (ftpRes.hasNewFtp) {
        auto *ftpBanner = new QFrame(host);
        ftpBanner->setStyleSheet(QString(
            "QFrame{background:rgba(105,255,148,28);border:1px solid rgba(105,255,148,140);border-radius:%1px;}")
            .arg(qMax(12, cardRadius / 2)));
        auto *fbLayout = new QHBoxLayout(ftpBanner);
        fbLayout->setContentsMargins(16, 10, 16, 10);
        fbLayout->setSpacing(12);
        const QString sourceTag = ftpRes.isRampTest ? QStringLiteral("Ramp Test") : QStringLiteral("20-min best");
        auto *fbLabel = new QLabel(
            QString("New FTP detected: %1 W (was %2 W · %3) — Update profile FTP?")
                .arg(ftpRes.detectedFtp).arg(m_repository.ftp()).arg(sourceTag),
            ftpBanner);
        fbLabel->setWordWrap(true);
        fbLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#ffffff;background:transparent;border:0;").arg(labelPx));
        auto *updateFtpBtn = new QPushButton(QIcon(tintedIconPixmap(QStringLiteral(":/icons/ok.png"), QSize(iconPx, iconPx), QColor("#0d1520"))),
                                             QStringLiteral("Update FTP"), ftpBanner);
        updateFtpBtn->setFocusPolicy(Qt::StrongFocus);
        updateFtpBtn->setCursor(Qt::PointingHandCursor);
        updateFtpBtn->setStyleSheet(QString(
            "QPushButton{background:#69ff94;color:#0d1520;border:0;border-radius:10px;padding:6px 14px;font-size:%1px;font-weight:800;}")
            .arg(subPx));
        auto *keepFtpBtn = new QPushButton(QIcon(tintedIconPixmap(QStringLiteral(":/icons/cancel.png"), QSize(iconPx, iconPx), QColor("#ffffff"))),
                                           QStringLiteral("Keep"), ftpBanner);
        keepFtpBtn->setFocusPolicy(Qt::StrongFocus);
        keepFtpBtn->setCursor(Qt::PointingHandCursor);
        keepFtpBtn->setStyleSheet(QString(
            "QPushButton{background:rgba(255,255,255,24);color:#ffffff;border:1px solid rgba(255,255,255,60);border-radius:10px;padding:6px 14px;font-size:%1px;font-weight:700;}")
            .arg(subPx));
        fbLayout->addWidget(fbLabel, 1);
        fbLayout->addWidget(updateFtpBtn);
        fbLayout->addWidget(keepFtpBtn);
        vl->addWidget(ftpBanner);

        connect(updateFtpBtn, &QPushButton::clicked, &resultDlg, [this, ftpBanner, fbLabel, updateFtpBtn, keepFtpBtn, newFtp = ftpRes.detectedFtp] {
            QString err;
            if (!m_repository.setFtp(newFtp, &err)) {
                showAppError(this, QStringLiteral("Could not update FTP"), err);
                return;
            }
            m_voiceFtp = newFtp;
            fbLabel->setText(QString("Profile FTP updated to %1 W.").arg(newFtp));
            updateFtpBtn->hide();
            keepFtpBtn->hide();
        });
        connect(keepFtpBtn, &QPushButton::clicked, &resultDlg, [ftpBanner] {
            ftpBanner->hide();
        });
    }

    auto *cardsRow = new QHBoxLayout();
    cardsRow->setSpacing(qMax(12, qRound(m.screenH * 0.016)));
    const QString cardCss = QString(
        "QFrame#resCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
        .arg(cardRadius);

    auto addSummaryCard = [&](const QString &cap, const QString &iconPath, const QColor &accent,
                              const QString &mainVal, const QString &subVal) {
        auto *c = new QFrame(host);
        c->setObjectName(QStringLiteral("resCard"));
        c->setStyleSheet(cardCss);
        auto *cl = new QVBoxLayout(c);
        cl->setContentsMargins(18, 12, 18, 12);
        cl->setSpacing(4);
        auto *hr = new QHBoxLayout();
        hr->setSpacing(8);
        auto *ic = new QLabel(c);
        ic->setFixedSize(iconPx + 4, iconPx + 4);
        ic->setPixmap(tintedIconPixmap(iconPath, QSize(iconPx, iconPx), accent));
        ic->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
        auto *title = new QLabel(cap, c);
        title->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#b8c5d6;background:transparent;border:0;").arg(labelPx));
        hr->addWidget(ic);
        hr->addWidget(title, 1);
        auto *val = new QLabel(mainVal, c);
        val->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;").arg(valuePx).arg(accent.name()));
        auto *sub = new QLabel(subVal, c);
        sub->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#9ea9ba;background:transparent;border:0;").arg(subPx));
        cl->addLayout(hr);
        cl->addWidget(val);
        cl->addWidget(sub);
        cardsRow->addWidget(c, 1);
    };

    addSummaryCard(QStringLiteral("Speed"), QStringLiteral(":/icons/speed.png"), QColor("#65d8ff"),
                   QString("%1 km/h").arg(QString::number(activity.avgSpeedKmh, 'f', 1)),
                   QString("MAX %1 km/h").arg(QString::number(activity.maxSpeedKmh, 'f', 1)));
    addSummaryCard(QStringLiteral("Cadence"), QStringLiteral(":/icons/cadence.png"), QColor("#35d07f"),
                   activity.avgCadence > 0 ? QString("%1 rpm").arg(activity.avgCadence) : QStringLiteral("—"),
                   activity.maxCadence > 0 ? QString("MAX %1 rpm").arg(activity.maxCadence) : QStringLiteral("MAX —"));
    addSummaryCard(QStringLiteral("Power"), QStringLiteral(":/icons/power.png"), QColor("#f5bd4f"),
                   QString("%1 W").arg(qRound(activity.avgPowerWatts)),
                   QString("NP %1 W  ·  IF %2  ·  TSS %3")
                       .arg(qRound(activity.normalizedPowerWatts))
                       .arg(QString::number(activity.intensityFactor, 'f', 2))
                       .arg(qRound(activity.tss)));
    addSummaryCard(QStringLiteral("Heart rate"), QStringLiteral(":/icons/heart.png"), QColor("#ff647c"),
                   activity.avgHeartRate > 0 ? QString("%1 bpm").arg(activity.avgHeartRate) : QStringLiteral("—"),
                   activity.maxHeartRate > 0 ? QString("MAX %1 bpm").arg(activity.maxHeartRate) : QStringLiteral("MAX —"));

    // Ride FTP estimate (ported from Kinetiqo 20-min MMP * 0.95 / Ramp 1-min * 0.75).
    {
        const int profileFtp = m_repository.ftp();
        const QString ftpMain = ftpRes.detectedFtp > 0
            ? QString("%1 W").arg(ftpRes.detectedFtp)
            : QStringLiteral("—");
        QString ftpSub;
        if (ftpRes.detectedFtp > 0) {
            ftpSub = ftpRes.isRampTest
                ? QString("1m %1 W  ·  Profile %2 W").arg(ftpRes.best1MinWatts).arg(profileFtp)
                : QString("20m %1 W  ·  Profile %2 W").arg(ftpRes.best20MinWatts).arg(profileFtp);
        } else {
            ftpSub = QString("Needs 20m effort  ·  Profile %1 W").arg(profileFtp);
        }
        addSummaryCard(QStringLiteral("Est. FTP"), QStringLiteral(":/icons/trainer.png"), QColor("#65d8ff"),
                       ftpMain, ftpSub);
    }

    // Priority 3: Overall Compliance card & Interval Splits.
    const WorkoutComplianceResult compliance = IntervalAnalysis::analyze(workout, activity.samples, qMax(1, activity.ftpWatts));
    if (compliance.hasScoredIntervals) {
        QColor compColor("#ff647c");
        QString ratingLabel = QStringLiteral("Bronze");
        if (compliance.overallRating == IntervalSplit::Rating::Gold) {
            compColor = QColor("#69ff94");
            ratingLabel = QStringLiteral("Gold");
        } else if (compliance.overallRating == IntervalSplit::Rating::Silver) {
            compColor = QColor("#f5bd4f");
            ratingLabel = QStringLiteral("Silver");
        }
        addSummaryCard(QStringLiteral("Compliance"), QStringLiteral(":/icons/ok.png"), compColor,
                       QString("%1%").arg(compliance.overallCompliancePercent),
                       QString("%1 rating").arg(ratingLabel));
    }
    vl->addLayout(cardsRow);

    auto *chartCard = new QFrame(host);
    chartCard->setObjectName(QStringLiteral("resCard"));
    chartCard->setStyleSheet(cardCss);
    auto *chartLayout = new QVBoxLayout(chartCard);
    chartLayout->setContentsMargins(16, 12, 16, 12);
    auto *chart = new ActivityChartWidget(chartCard);
    QSettings settings;
    const int maxHr = qBound(120, settings.value("profile/maxHeartRate", 180).toInt(), 240);
    chart->setPlan(workout, qMax(1, activity.ftpWatts), maxHr,
                   m_repository.heartRateLineStyle(), m_repository.powerLineStyle(),
                   m_repository.hrvLineStyle());
    chart->setLiveTrace(activity.samples, activity.durationSeconds, false);
    chartLayout->addWidget(chart);
    vl->addWidget(chartCard, 3);

    if (!compliance.splits.isEmpty()) {
        auto *splitsCard = new QFrame(host);
        splitsCard->setObjectName(QStringLiteral("resCard"));
        splitsCard->setStyleSheet(cardCss);
        auto *splitsOuter = new QVBoxLayout(splitsCard);
        splitsOuter->setContentsMargins(16, 10, 16, 10);
        splitsOuter->setSpacing(6);

        auto *splitsTitle = new QLabel(QStringLiteral("Workout Splits"), splitsCard);
        splitsTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(labelPx));
        splitsOuter->addWidget(splitsTitle);

        auto *splitsScroll = new QScrollArea(splitsCard);
        splitsScroll->setWidgetResizable(true);
        splitsScroll->setFrameShape(QFrame::NoFrame);
        splitsScroll->setFocusPolicy(Qt::NoFocus);
        splitsScroll->setAttribute(Qt::WA_TranslucentBackground);
        splitsScroll->viewport()->setAutoFillBackground(false);
        auto *splitsHost = new QWidget(splitsScroll);
        splitsHost->setAttribute(Qt::WA_TranslucentBackground);
        splitsHost->setStyleSheet(QStringLiteral("background:transparent;"));
        auto *splitsGrid = new QGridLayout(splitsHost);
        splitsGrid->setContentsMargins(2, 2, 6, 2);
        splitsGrid->setHorizontalSpacing(12);
        splitsGrid->setVerticalSpacing(4);

        const QString hdrCss = QString("font-size:%1px;font-weight:700;color:#9ea9ba;background:transparent;border:0;").arg(subPx);
        const QStringList headers{
            QStringLiteral("Interval"), QStringLiteral("Duration"), QStringLiteral("Target"),
            QStringLiteral("Actual AVG"), QStringLiteral("Cadence"), QStringLiteral("Avg HR"), QStringLiteral("Compliance")
        };
        for (int c = 0; c < headers.size(); ++c) {
            auto *hl = new QLabel(headers.at(c), splitsHost);
            hl->setStyleSheet(hdrCss);
            splitsGrid->addWidget(hl, 0, c, c == 0 ? Qt::AlignLeft : Qt::AlignRight);
        }

        const QString cellCss = QString("font-size:%1px;font-weight:600;color:#e8edf5;background:transparent;border:0;").arg(subPx);
        for (int r = 0; r < compliance.splits.size(); ++r) {
            const auto &sp = compliance.splits.at(r);
            const int rowIdx = r + 1;
            const QString durTxt = QString("%1 / %2").arg(clockText(sp.actualDurationSec), clockText(sp.plannedDurationSec));
            const QString tgtTxt = sp.scored ? QString("%1 W").arg(qRound(sp.targetWattsAvg)) : QStringLiteral("Free");
            const QString actTxt = sp.actualWattsAvg > 0.0 ? QString("%1 W").arg(qRound(sp.actualWattsAvg)) : QStringLiteral("—");
            const QString cadTxt = sp.actualCadenceAvg > 0 ? QString("%1 rpm").arg(sp.actualCadenceAvg) : QStringLiteral("—");
            const QString hrTxt = sp.actualHrAvg > 0 ? QString("%1 bpm").arg(sp.actualHrAvg) : QStringLiteral("—");
            QString compTxt = QStringLiteral("Free");
            QColor compCol("#65d8ff");
            if (sp.scored) {
                compTxt = QString("%1%").arg(sp.compliancePercent);
                compCol = (sp.rating == IntervalSplit::Rating::Gold) ? QColor("#69ff94")
                    : (sp.rating == IntervalSplit::Rating::Silver ? QColor("#f5bd4f") : QColor("#ff647c"));
            }

            const QStringList vals{sp.name, durTxt, tgtTxt, actTxt, cadTxt, hrTxt, compTxt};
            for (int c = 0; c < vals.size(); ++c) {
                auto *lbl = new QLabel(vals.at(c), splitsHost);
                if (c == vals.size() - 1) {
                    lbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:%2;background:transparent;border:0;").arg(subPx).arg(compCol.name()));
                } else {
                    lbl->setStyleSheet(cellCss);
                }
                splitsGrid->addWidget(lbl, rowIdx, c, c == 0 ? Qt::AlignLeft : Qt::AlignRight);
            }
        }
        splitsGrid->setColumnStretch(0, 2);
        splitsScroll->setWidget(splitsHost);
        splitsOuter->addWidget(splitsScroll, 1);
        vl->addWidget(splitsCard, 2);
    }

    resultDlg.middleLayout()->addWidget(host, 0, Qt::AlignHCenter);
    resultDlg.middleLayout()->addStretch(1);

    auto *statusCol = new QVBoxLayout();
    statusCol->setSpacing(3);
    auto *statusLbl = new QLabel(
        QString("Recorded %1 s at 1 Hz (%2 laps). Export as a Garmin FIT Activity file.")
            .arg(activity.samples.size()).arg(qMax(1, static_cast<int>(activity.laps.size()))),
        resultDlg.bottomZone());
    statusLbl->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(qMax(15, qRound(m.screenH * 0.023))));

    auto *garminStatusLbl = new QLabel(resultDlg.bottomZone());
    garminStatusLbl->setWordWrap(true);
    auto *stravaStatusLbl = new QLabel(resultDlg.bottomZone());
    stravaStatusLbl->setWordWrap(true);
    auto *intervalsStatusLbl = new QLabel(resultDlg.bottomZone());
    intervalsStatusLbl->setWordWrap(true);
    statusCol->addWidget(statusLbl);
    statusCol->addWidget(garminStatusLbl);
    statusCol->addWidget(stravaStatusLbl);
    statusCol->addWidget(intervalsStatusLbl);

    auto *garminBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_garmin.png"), m.buttonIconSize,
                                               QStringLiteral("Garmin Connect"), resultDlg.bottomZone());
    auto *stravaBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_strava.png"), m.buttonIconSize,
                                               QStringLiteral("Strava"), resultDlg.bottomZone());
    auto *intervalsBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_intervals.png"), m.buttonIconSize,
                                                  QStringLiteral("Intervals.icu"), resultDlg.bottomZone());
    auto *downloadBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_download_fit.png"), m.buttonIconSize,
                                                 QStringLiteral("Download .FIT activity file"), resultDlg.bottomZone());

    auto refreshProviderResultUi = [&](const QString &providerLabel, const QString &providerKey,
                                       QLabel *lbl, QPushButton *btn,
                                       const ActivityUploadState &upState, bool inFlight,
                                       bool hasCreds, bool authFailed) {
        const int lblPx = qMax(13, qRound(m.screenH * 0.019));
        auto *glowCtrl = static_cast<ButtonGlowController *>(
            btn->findChild<QObject *>(QStringLiteral("buttonGlowController"), Qt::FindDirectChildrenOnly));

        const QString baseIcon = QStringLiteral(":/icons/button_%1.png").arg(providerKey);
        const QString okIcon = QStringLiteral(":/icons/button_%1_ok.png").arg(providerKey);
        const QString retryIcon = QStringLiteral(":/icons/button_%1_retry.png").arg(providerKey);
        const QString errorIcon = QStringLiteral(":/icons/button_%1_error.png").arg(providerKey);

        if (upState.status == QStringLiteral("uploaded")) {
            const QString vis = upState.isPrivate ? QStringLiteral("Private") : QStringLiteral("Default visibility");
            const QString when = upState.uploadedAt > 0
                ? QDateTime::fromSecsSinceEpoch(upState.uploadedAt).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                : QStringLiteral("—");
            QString text = QStringLiteral("%1: Uploaded (%2) on %3").arg(providerLabel, vis, when);
            if (!upState.lastError.isEmpty()) text += QStringLiteral(" · %1").arg(upState.lastError);
            lbl->setText(text);
            lbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#69ff94;background:transparent;").arg(lblPx));

            btn->setIcon(QIcon(tintedIconPixmap(okIcon, QSize(m.buttonIconSize, m.buttonIconSize), QColor("#69ff94"))));
            btn->setEnabled(true);
            btn->setCursor(Qt::ArrowCursor);
            btn->setToolTip(text);
            if (glowCtrl) {
                glowCtrl->setHoverGlowEnabled(false);
                glowCtrl->setStateGlow(QColor(105, 255, 148, 235), 28);
            }
        } else if (authFailed) {
            const QString errMsg = QStringLiteral("%1: Authentication failed — reconnect in Integrations").arg(providerLabel);
            lbl->setText(errMsg);
            lbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#ff647c;background:transparent;").arg(lblPx));

            btn->setIcon(QIcon(tintedIconPixmap(errorIcon, QSize(m.buttonIconSize, m.buttonIconSize), QColor("#ff647c"))));
            btn->setEnabled(true);
            btn->setCursor(Qt::ArrowCursor);
            btn->setToolTip(errMsg);
            if (glowCtrl) {
                glowCtrl->setHoverGlowEnabled(false);
                glowCtrl->setStateGlow(QColor(255, 100, 124, 220), 24);
            }
        } else if (!hasCreds) {
            const QString msg = QStringLiteral("%1: Not connected (configure in Integrations)").arg(providerLabel);
            lbl->setText(msg);
            lbl->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#9ea9ba;background:transparent;").arg(lblPx));

            btn->setIcon(QIcon(tintedIconPixmap(baseIcon, QSize(m.buttonIconSize, m.buttonIconSize), QColor("#5a5a5a"))));
            btn->setEnabled(true);
            btn->setCursor(Qt::ArrowCursor);
            btn->setToolTip(msg);
            if (glowCtrl) {
                glowCtrl->setHoverGlowEnabled(false);
                glowCtrl->clearStateGlow();
            }
        } else if (inFlight) {
            const QString msg = QStringLiteral("%1: Uploading…").arg(providerLabel);
            lbl->setText(msg);
            lbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#65d8ff;background:transparent;").arg(lblPx));

            btn->setIcon(QIcon(tintedIconPixmap(retryIcon, QSize(m.buttonIconSize, m.buttonIconSize), QColor("#65d8ff"))));
            btn->setEnabled(true);
            btn->setCursor(Qt::BusyCursor);
            btn->setToolTip(msg);
            if (glowCtrl) {
                glowCtrl->setHoverGlowEnabled(false);
                glowCtrl->clearStateGlow();
            }
        } else {
            if (upState.status == QStringLiteral("failed")) {
                lbl->setText(QStringLiteral("%1: Failed — %2")
                    .arg(providerLabel, upState.lastError.isEmpty() ? QStringLiteral("Upload error") : upState.lastError));
                lbl->setStyleSheet(QString("font-size:%1px;font-weight:600;color:#ff647c;background:transparent;").arg(lblPx));
            } else {
                lbl->setText(QStringLiteral("%1: Not uploaded").arg(providerLabel));
                lbl->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#9ea9ba;background:transparent;").arg(lblPx));
            }

            btn->setIcon(QIcon(tintedIconPixmap(retryIcon, QSize(m.buttonIconSize, m.buttonIconSize), QColor("#ffffff"))));
            btn->setEnabled(true);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setToolTip(QStringLiteral("Upload activity to %1").arg(providerLabel));
            if (glowCtrl) {
                glowCtrl->setHoverGlowEnabled(true);
                glowCtrl->clearStateGlow();
            }
        }
    };

    auto refreshGarminResultUi = [&] {
        ActivityUploadState upState;
        m_repository.garminUploadState(activityId, &upState);
        const bool inFlight = m_garminSync.isUploadingActivity(activityId)
            || upState.status == QStringLiteral("uploading")
            || upState.status == QStringLiteral("pending");
        const bool authFailed = m_garminSync.authState() == GarminSyncService::AuthState::ReauthRequired
            || m_garminSync.authState() == GarminSyncService::AuthState::Error;
        refreshProviderResultUi(QStringLiteral("Garmin Connect"), QStringLiteral("garmin"),
                                garminStatusLbl, garminBtn, upState, inFlight,
                                m_garminSync.hasCredentials(), authFailed);
    };

    auto refreshStravaResultUi = [&] {
        ActivityUploadState upState;
        m_repository.stravaUploadState(activityId, &upState);
        const bool inFlight = m_stravaSync.isUploadingActivity(activityId)
            || upState.status == QStringLiteral("uploading")
            || upState.status == QStringLiteral("pending");
        const bool authFailed = m_stravaSync.authState() == StravaSyncService::AuthState::ReauthRequired
            || m_stravaSync.authState() == StravaSyncService::AuthState::Error;
        refreshProviderResultUi(QStringLiteral("Strava"), QStringLiteral("strava"),
                                stravaStatusLbl, stravaBtn, upState, inFlight,
                                m_stravaSync.hasCredentials(), authFailed);
    };

    auto refreshIntervalsResultUi = [&] {
        ActivityUploadState upState;
        m_repository.intervalsUploadState(activityId, &upState);
        const bool inFlight = m_intervalsSync.isUploadingActivity(activityId)
            || upState.status == QStringLiteral("uploading")
            || upState.status == QStringLiteral("pending");
        const bool authFailed = m_intervalsSync.authState() == IntervalsIcuSyncService::AuthState::ReauthRequired
            || m_intervalsSync.authState() == IntervalsIcuSyncService::AuthState::Error;
        refreshProviderResultUi(QStringLiteral("Intervals.icu"), QStringLiteral("intervals"),
                                intervalsStatusLbl, intervalsBtn, upState, inFlight,
                                m_intervalsSync.hasCredentials(), authFailed);
    };

    connect(garminBtn, &QPushButton::clicked, &resultDlg, [&] {
        ActivityUploadState upState;
        m_repository.garminUploadState(activityId, &upState);
        const bool authFailed = m_garminSync.authState() == GarminSyncService::AuthState::ReauthRequired
            || m_garminSync.authState() == GarminSyncService::AuthState::Error;
        if (!m_garminSync.hasCredentials() || authFailed || upState.status == QStringLiteral("uploaded")
            || m_garminSync.isUploadingActivity(activityId)) {
            return;
        }
        m_garminSync.uploadActivity(activityId);
        refreshGarminResultUi();
    });

    connect(stravaBtn, &QPushButton::clicked, &resultDlg, [&] {
        ActivityUploadState upState;
        m_repository.stravaUploadState(activityId, &upState);
        const bool authFailed = m_stravaSync.authState() == StravaSyncService::AuthState::ReauthRequired
            || m_stravaSync.authState() == StravaSyncService::AuthState::Error;
        if (!m_stravaSync.hasCredentials() || authFailed || upState.status == QStringLiteral("uploaded")
            || m_stravaSync.isUploadingActivity(activityId)) {
            return;
        }
        m_stravaSync.uploadActivity(activityId);
        refreshStravaResultUi();
    });

    connect(intervalsBtn, &QPushButton::clicked, &resultDlg, [&] {
        ActivityUploadState upState;
        m_repository.intervalsUploadState(activityId, &upState);
        const bool authFailed = m_intervalsSync.authState() == IntervalsIcuSyncService::AuthState::ReauthRequired
            || m_intervalsSync.authState() == IntervalsIcuSyncService::AuthState::Error;
        if (!m_intervalsSync.hasCredentials() || authFailed || upState.status == QStringLiteral("uploaded")
            || m_intervalsSync.isUploadingActivity(activityId)) {
            return;
        }
        m_intervalsSync.uploadActivity(activityId);
        refreshIntervalsResultUi();
    });

    connect(&m_garminSync, &GarminSyncService::activityUploadChanged, &resultDlg, [&](qint64 changedId) {
        if (changedId == activityId) refreshGarminResultUi();
    });
    connect(&m_garminSync, &GarminSyncService::authStateChanged, &resultDlg, [&] {
        refreshGarminResultUi();
    });
    connect(&m_stravaSync, &StravaSyncService::activityUploadChanged, &resultDlg, [&](qint64 changedId) {
        if (changedId == activityId) refreshStravaResultUi();
    });
    connect(&m_stravaSync, &StravaSyncService::authStateChanged, &resultDlg, [&] {
        refreshStravaResultUi();
    });
    connect(&m_intervalsSync, &IntervalsIcuSyncService::activityUploadChanged, &resultDlg, [&](qint64 changedId) {
        if (changedId == activityId) refreshIntervalsResultUi();
    });
    connect(&m_intervalsSync, &IntervalsIcuSyncService::authStateChanged, &resultDlg, [&] {
        refreshIntervalsResultUi();
    });

    connect(downloadBtn, &QPushButton::clicked, &resultDlg, [&] {
        QString savedName;
        if (exportActivityToFitFile(&resultDlg, activity, &savedName)) {
            statusLbl->setText(QString("Saved FIT activity: %1").arg(savedName));
        }
    });

    refreshGarminResultUi();
    refreshStravaResultUi();
    refreshIntervalsResultUi();

    resultDlg.bottomBar()->setSpacing(14);
    garminBtn->setFocusPolicy(Qt::StrongFocus);
    stravaBtn->setFocusPolicy(Qt::StrongFocus);
    intervalsBtn->setFocusPolicy(Qt::StrongFocus);
    downloadBtn->setFocusPolicy(Qt::StrongFocus);
    garminBtn->setAccessibleName(QStringLiteral("Upload activity to Garmin Connect"));
    stravaBtn->setAccessibleName(QStringLiteral("Upload activity to Strava"));
    intervalsBtn->setAccessibleName(QStringLiteral("Upload activity to Intervals.icu"));
    downloadBtn->setAccessibleName(QStringLiteral("Download FIT activity file"));
    resultDlg.bottomBar()->addLayout(statusCol, 1);
    resultDlg.bottomBar()->addWidget(garminBtn);
    resultDlg.bottomBar()->addWidget(stravaBtn);
    resultDlg.bottomBar()->addWidget(intervalsBtn);
    resultDlg.bottomBar()->addWidget(downloadBtn);

    resultDlg.execFullscreen();
}

void MainWindow::openWorkoutDetail(qint64 workoutId)
{
    Workout workout;
    QString error;
    if (!m_repository.workoutById(workoutId, &workout, &error)) {
        showAppError(this, QStringLiteral("Workout error"), error);
        return;
    }

    FullscreenAmbientPage detailDlg(this, QStringLiteral(":/icons/trainer.png"), QStringLiteral("Workout"),
                                    [&detailDlg] { detailDlg.accept(); });
    const FullscreenMetrics &baseMetrics = detailDlg.metrics();
    const int detailMarginX = qMax(18, qRound(42 * 0.70));
    const int detailPadTB = qMax(12, qRound(24 * 0.80));
    const int detailSafeH = qMax(qRound(baseMetrics.screenH * 0.14), qRound(baseMetrics.topSafeHeight * 0.80));
    detailDlg.applyCompactDetailSpacing(detailMarginX, detailPadTB, detailSafeH);
    const FullscreenMetrics &m = detailDlg.metrics();

    const int colGap = qMax(10, qRound(qMax(18, qRound(m.screenH * 0.022)) * 0.70));
    const int cardHeight = m.maxMiddleHeight;
    const int cardRadius = qBound(22, qRound(cardHeight * 0.065), 40);
    const int cardPadX = qMax(14, qRound(qMax(22, qRound(m.screenH * 0.028)) * 0.70));
    const int cardPadY = qMax(12, qRound(qMax(18, qRound(m.screenH * 0.022)) * 0.80));
    const int titleFontPx = qMax(26, qRound(m.regularTextPx * 0.86));
    const int sectionTitlePx = qMax(20, qRound(m.regularTextPx * 0.56));
    const int metaFontPx = qMax(17, qRound(m.screenH * 0.028));
    const int pillFontPx = qMax(15, qRound(m.screenH * 0.024));
    const int pillHeight = qMax(38, qRound(pillFontPx * 1.75));
    const int statusFontPx = qMax(15, qRound(m.screenH * 0.025));

    auto *columnsHost = new QWidget(detailDlg.middleZone());
    columnsHost->setAttribute(Qt::WA_TranslucentBackground);
    columnsHost->setStyleSheet(QStringLiteral("background:transparent;"));
    columnsHost->setFixedWidth(m.contentWidth);
    auto *columnsLayout = new QHBoxLayout(columnsHost);
    columnsLayout->setContentsMargins(0, 0, 0, 0);
    columnsLayout->setSpacing(colGap);

    const QString cardStyle = QString(
        "QFrame#detailCard{background:rgba(16,16,16,195);border:1px solid rgba(255,255,255,38);border-radius:%1px;}")
        .arg(cardRadius);

    // Left column: Intervals pill list.
    auto *intervalsCard = new QFrame(columnsHost);
    intervalsCard->setObjectName(QStringLiteral("detailCard"));
    intervalsCard->setFixedHeight(cardHeight);
    intervalsCard->setStyleSheet(cardStyle);
    auto *intervalsLayout = new QVBoxLayout(intervalsCard);
    intervalsLayout->setContentsMargins(cardPadX, cardPadY, cardPadX, cardPadY);
    intervalsLayout->setSpacing(qMax(6, qRound(qMax(10, qRound(m.screenH * 0.014)) * 0.70)));

    auto *intervalsTitle = new QLabel(QStringLiteral("Intervals"), intervalsCard);
    intervalsTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(sectionTitlePx));
    intervalsLayout->addWidget(intervalsTitle);

    auto *intervalsScroll = new QScrollArea(intervalsCard);
    intervalsScroll->setWidgetResizable(true);
    intervalsScroll->setFrameShape(QFrame::NoFrame);
    intervalsScroll->setAttribute(Qt::WA_TranslucentBackground);
    intervalsScroll->viewport()->setAutoFillBackground(false);
    intervalsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    intervalsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *pillsHost = new QWidget(intervalsScroll);
    pillsHost->setAttribute(Qt::WA_TranslucentBackground);
    pillsHost->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *pillsLayout = new QVBoxLayout(pillsHost);
    pillsLayout->setContentsMargins(0, 0, 6, 0);
    pillsLayout->setSpacing(qMax(5, qRound(qMax(8, qRound(m.screenH * 0.010)) * 0.70)));
    intervalsScroll->setWidget(pillsHost);
    intervalsLayout->addWidget(intervalsScroll, 1);

    // Right column: Inline-editable title, IF/TSS/Duration, Power profile chart, optional description, FTP control.
    auto *overviewCard = new QFrame(columnsHost);
    overviewCard->setObjectName(QStringLiteral("detailCard"));
    overviewCard->setFixedHeight(cardHeight);
    overviewCard->setStyleSheet(cardStyle);
    auto *overviewLayout = new QVBoxLayout(overviewCard);
    overviewLayout->setContentsMargins(cardPadX, cardPadY, cardPadX, cardPadY);
    overviewLayout->setSpacing(qMax(6, qRound(qMax(10, qRound(m.screenH * 0.014)) * 0.70)));

    auto *titleStack = new QStackedWidget(overviewCard);
    titleStack->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
    titleStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);

    auto *workoutTitle = new QLabel(workout.name, titleStack);
    workoutTitle->setWordWrap(true);
    workoutTitle->setCursor(Qt::PointingHandCursor);
    workoutTitle->setProperty("clickSoundOnPress", true);
    workoutTitle->setToolTip(QStringLiteral("Click to rename workout"));
    workoutTitle->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;padding:4px 2px;").arg(titleFontPx));

    auto *titleEdit = new QLineEdit(workout.name, titleStack);
    titleEdit->setStyleSheet(QString(
        "QLineEdit{background:rgba(255,255,255,16);color:#ffffff;border:2px solid #f5bd4f;"
        "border-radius:12px;padding:4px 12px;font-size:%1px;font-weight:800;}").arg(titleFontPx));
    titleEdit->setMaxLength(160);

    titleStack->addWidget(workoutTitle);
    titleStack->addWidget(titleEdit);
    titleStack->setCurrentWidget(workoutTitle);
    overviewLayout->addWidget(titleStack);

    auto *metaRow = new QHBoxLayout();
    metaRow->setContentsMargins(0, 0, 0, 0);
    metaRow->setSpacing(qMax(18, qRound(m.screenH * 0.024)));
    auto *ifLabel = new QLabel(overviewCard);
    ifLabel->setTextFormat(Qt::RichText);
    ifLabel->setStyleSheet(QString("font-size:%1px;background:transparent;border:0;").arg(metaFontPx));
    auto *tssLabel = new QLabel(overviewCard);
    tssLabel->setTextFormat(Qt::RichText);
    tssLabel->setStyleSheet(QString("font-size:%1px;background:transparent;border:0;").arg(metaFontPx));

    auto *durationWrap = new QHBoxLayout();
    durationWrap->setContentsMargins(0, 0, 0, 0);
    durationWrap->setSpacing(8);
    auto *timeIcon = new QLabel(overviewCard);
    const int timeIconPx = qMax(18, qRound(metaFontPx * 0.92));
    timeIcon->setFixedSize(timeIconPx, timeIconPx);
    timeIcon->setPixmap(tintedIconPixmap(QStringLiteral(":/icons/time.png"), QSize(timeIconPx, timeIconPx), QColor("#9ea9ba")));
    timeIcon->setStyleSheet(QStringLiteral("background:transparent;border:0;"));
    auto *durationLabel = new QLabel(clockText(workout.durationSeconds), overviewCard);
    durationLabel->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#eef2f8;background:transparent;border:0;").arg(metaFontPx));
    durationWrap->addWidget(timeIcon, 0, Qt::AlignVCenter);
    durationWrap->addWidget(durationLabel, 0, Qt::AlignVCenter);

    metaRow->addWidget(ifLabel);
    metaRow->addWidget(tssLabel);
    metaRow->addLayout(durationWrap);
    metaRow->addStretch(1);
    overviewLayout->addLayout(metaRow);

    auto *profileChart = new WorkoutProfileWidget(overviewCard);
    profileChart->setAmbientMode(true);
    profileChart->setMinimumHeight(qMax(180, qRound(cardHeight * 0.44)));
    overviewLayout->addWidget(profileChart, 1);

    if (!workout.description.trimmed().isEmpty()) {
        auto *descLabel = new QLabel(workout.description.trimmed(), overviewCard);
        descLabel->setWordWrap(true);
        descLabel->setMaximumHeight(qMax(48, qRound(m.screenH * 0.08)));
        descLabel->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#b8c5d6;background:transparent;border:0;").arg(qMax(14, qRound(metaFontPx * 0.78))));
        overviewLayout->addWidget(descLabel);
    }

    auto *ftpRow = new QHBoxLayout();
    ftpRow->setContentsMargins(0, 4, 0, 0);
    ftpRow->setSpacing(12);
    auto *ftpCaption = new QLabel(QStringLiteral("FTP"), overviewCard);
    ftpCaption->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#dce5f2;background:transparent;border:0;").arg(metaFontPx));

    const int ftpCtrlH = qMax(40, qRound(metaFontPx * 1.75));
    const int ftpBtnSize = ftpCtrlH;
    auto makeStepBtn = [overviewCard, ftpBtnSize, metaFontPx](const QString &text, const QString &tip) {
        auto *btn = new QPushButton(text, overviewCard);
        btn->setFixedSize(ftpBtnSize, ftpBtnSize);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setToolTip(tip);
        btn->setStyleSheet(QString(
            "QPushButton{background:rgba(255,255,255,16);color:#ffffff;border:1px solid rgba(255,255,255,48);"
            "border-radius:%1px;font-size:%2px;font-weight:800;padding:0;}"
            "QPushButton:hover{background:rgba(255,255,255,34);border-color:#f5bd4f;}")
            .arg(qRound(ftpBtnSize * 0.24)).arg(metaFontPx + 2));
        return btn;
    };

    auto *ftpMinus = makeStepBtn(QStringLiteral("−"), QStringLiteral("Decrease FTP"));
    auto *ftpSpin = new QSpinBox(overviewCard);
    ftpSpin->setRange(50, 1000);
    ftpSpin->setValue(m_repository.ftp());
    ftpSpin->setSuffix(QStringLiteral(" W"));
    ftpSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    ftpSpin->setAlignment(Qt::AlignCenter);
    ftpSpin->setFixedSize(qMax(110, qRound(m.contentWidth * 0.095)), ftpCtrlH);
    ftpSpin->setStyleSheet(QString(
        "QSpinBox{background:rgba(255,255,255,14);color:#f5bd4f;border:1px solid rgba(255,255,255,45);"
        "border-radius:%1px;font-size:%2px;font-weight:800;padding:0 10px;}"
        "QSpinBox:hover{background:rgba(255,255,255,24);border:2px solid #f5bd4f;}")
        .arg(qRound(ftpCtrlH * 0.24)).arg(metaFontPx));
    auto *ftpPlus = makeStepBtn(QStringLiteral("+"), QStringLiteral("Increase FTP"));

    ftpRow->addWidget(ftpCaption);
    ftpRow->addWidget(ftpMinus);
    ftpRow->addWidget(ftpSpin);
    ftpRow->addWidget(ftpPlus);
    ftpRow->addStretch(1);
    overviewLayout->addLayout(ftpRow);

    columnsLayout->addWidget(intervalsCard, 3);
    columnsLayout->addWidget(overviewCard, 7);
    detailDlg.middleLayout()->addWidget(columnsHost, 0, Qt::AlignHCenter);
    detailDlg.middleLayout()->addStretch(1);

    // Bottom bar: status text on the left; Reload + Start on the right.
    auto *statusLabel = new QLabel(QStringLiteral("Adjust FTP and click Reload to recalculate targets and save."), detailDlg.bottomZone());
    statusLabel->setWordWrap(true);
    statusLabel->setStyleSheet(QString("font-size:%1px;font-weight:500;color:#dce5f2;background:transparent;").arg(statusFontPx));
    auto *reloadBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_reload.png"), m.buttonIconSize, QStringLiteral("Recalculate workout for current FTP and save"), detailDlg.bottomZone());
    auto *bottomStartBtn = makeFullscreenIconButton(QStringLiteral(":/icons/button_play.png"), m.buttonIconSize, QStringLiteral("Start workout"), detailDlg.bottomZone());

    detailDlg.bottomBar()->setSpacing(18);
    detailDlg.bottomBar()->addWidget(statusLabel, 1);
    detailDlg.bottomBar()->addWidget(reloadBtn);
    detailDlg.bottomBar()->addWidget(bottomStartBtn);

    auto formatStepDuration = [](int secs) -> QString {
        if (secs >= 60 && (secs % 60) == 0) {
            return QString("%1 min").arg(secs / 60);
        }
        if (secs >= 60) {
            return clockText(secs);
        }
        return QString("%1 s").arg(secs);
    };

    auto rebuildDetailView = [&](int ftpWatts) {
        const WorkoutPowerMetrics metrics = computeWorkoutPowerMetrics(workout, ftpWatts);
        ifLabel->setText(QString("<span style='color:#9ea9ba;font-weight:700;'>IF </span>"
                                 "<span style='color:#ffffff;font-weight:800;'>%1</span>")
                             .arg(QString::number(metrics.intensityFactor, 'f', 2)));
        tssLabel->setText(QString("<span style='color:#9ea9ba;font-weight:700;'>TSS </span>"
                                  "<span style='color:#ffffff;font-weight:800;'>%1</span>")
                              .arg(qRound(metrics.tss)));
        durationLabel->setText(clockText(workout.durationSeconds));
        profileChart->setWorkout(workout, ftpWatts);

        while (QLayoutItem *item = pillsLayout->takeAt(0)) {
            if (QWidget *w = item->widget()) {
                w->hide();
                w->setParent(nullptr);
                w->deleteLater();
            }
            delete item;
        }
        for (const auto &iv : workout.intervals) {
            const double avgFrac = (iv.startPowerFraction + iv.endPowerFraction) * 0.5;
            const QColor zoneColor = workoutPowerZoneColor(avgFrac);
            const bool isRamp = !qFuzzyCompare(iv.startPowerFraction, iv.endPowerFraction);

            QString leftText;
            if (isRamp) {
                leftText = (iv.endPowerFraction >= iv.startPowerFraction)
                    ? QStringLiteral("Ramp Up")
                    : QStringLiteral("Ramp Down");
            } else if (iv.name.compare(QStringLiteral("Warmup"), Qt::CaseInsensitive) == 0 ||
                       iv.name.compare(QStringLiteral("Cooldown"), Qt::CaseInsensitive) == 0 ||
                       iv.name.compare(QStringLiteral("Recovery"), Qt::CaseInsensitive) == 0 ||
                       iv.name.compare(QStringLiteral("Rest"), Qt::CaseInsensitive) == 0) {
                leftText = iv.name;
            } else {
                leftText = QString("%1 W").arg(qRound(avgFrac * ftpWatts));
            }

            auto *pill = new QFrame(pillsHost);
            pill->setFixedHeight(pillHeight);
            pill->setStyleSheet(QString(
                "QFrame{background:rgba(%1,%2,%3,52);border:1px solid rgba(%1,%2,%3,145);border-radius:%4px;}")
                .arg(zoneColor.red()).arg(zoneColor.green()).arg(zoneColor.blue()).arg(qRound(pillHeight * 0.42)));
            auto *pl = new QHBoxLayout(pill);
            pl->setContentsMargins(14, 0, 14, 0);
            pl->setSpacing(10);

            auto *leftLbl = new QLabel(leftText, pill);
            leftLbl->setStyleSheet(QString("font-size:%1px;font-weight:800;color:#ffffff;background:transparent;border:0;").arg(pillFontPx));
            auto *rightLbl = new QLabel(iv.durationMeters > 0.0 ? QString("%1 m").arg(qRound(iv.durationMeters)) : formatStepDuration(iv.durationSeconds), pill);
            rightLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            rightLbl->setStyleSheet(QString("font-size:%1px;font-weight:700;color:#e6eef8;background:transparent;border:0;").arg(pillFontPx));

            pl->addWidget(leftLbl, 1);
            pl->addWidget(rightLbl);
            pillsLayout->addWidget(pill);
        }
        pillsLayout->addStretch(1);
    };

    auto commitTitleRename = [&] {
        if (titleStack->currentWidget() != titleEdit) return;
        const QString candidate = titleEdit->text().trimmed();
        titleStack->setCurrentWidget(workoutTitle);
        if (candidate.isEmpty() || candidate == workout.name) {
            titleEdit->setText(workout.name);
            return;
        }
        const QString previousName = workout.name;
        workout.name = candidate;
        QString saveErr;
        if (!m_repository.updateWorkout(workout, &saveErr)) {
            workout.name = previousName;
            titleEdit->setText(previousName);
            showAppError(&detailDlg, QStringLiteral("Could not rename workout"), saveErr);
            return;
        }
        workoutTitle->setText(workout.name);
        refreshWorkouts();
        statusLabel->setText(QStringLiteral("Workout name saved."));
    };

    auto cancelTitleRename = [&] {
        titleEdit->setText(workout.name);
        titleStack->setCurrentWidget(workoutTitle);
    };

    class InlineTitleFilter final : public QObject {
    public:
        InlineTitleFilter(QLabel *lbl, QLineEdit *edit, QStackedWidget *stack,
                          const std::function<void()> &onBegin,
                          const std::function<void()> &onCommit,
                          const std::function<void()> &onCancel)
            : QObject(stack), m_lbl(lbl), m_edit(edit), m_stack(stack),
              m_onBegin(onBegin), m_onCommit(onCommit), m_onCancel(onCancel) {}
    protected:
        bool eventFilter(QObject *watched, QEvent *event) override
        {
            if (watched == m_lbl && event->type() == QEvent::MouseButtonPress) {
                auto *me = static_cast<QMouseEvent *>(event);
                if (me->button() == Qt::LeftButton && m_onBegin) {
                    m_onBegin();
                    return true;
                }
            } else if (watched == m_edit) {
                if (event->type() == QEvent::ShortcutOverride) {
                    auto *ke = static_cast<QKeyEvent *>(event);
                    if (ke->key() == Qt::Key_Escape) {
                        ke->accept();
                        return true;
                    }
                } else if (event->type() == QEvent::KeyPress) {
                    auto *ke = static_cast<QKeyEvent *>(event);
                    if (ke->key() == Qt::Key_Escape) {
                        if (m_onCancel) m_onCancel();
                        return true;
                    }
                } else if (event->type() == QEvent::FocusOut) {
                    if (m_stack && m_stack->currentWidget() == m_edit && m_onCommit) {
                        m_onCommit();
                    }
                }
            }
            return QObject::eventFilter(watched, event);
        }
    private:
        QLabel *m_lbl;
        QLineEdit *m_edit;
        QStackedWidget *m_stack;
        std::function<void()> m_onBegin;
        std::function<void()> m_onCommit;
        std::function<void()> m_onCancel;
    };

    auto *titleFilter = new InlineTitleFilter(
        workoutTitle, titleEdit, titleStack,
        [&] {
            titleEdit->setText(workout.name);
            titleStack->setCurrentWidget(titleEdit);
            titleEdit->setFocus(Qt::MouseFocusReason);
            titleEdit->selectAll();
        },
        commitTitleRename,
        cancelTitleRename);
    workoutTitle->installEventFilter(titleFilter);
    titleEdit->installEventFilter(titleFilter);
    connect(titleEdit, &QLineEdit::returnPressed, &detailDlg, commitTitleRename);

    connect(ftpMinus, &QPushButton::clicked, &detailDlg, [ftpSpin] { ftpSpin->stepDown(); });
    connect(ftpPlus, &QPushButton::clicked, &detailDlg, [ftpSpin] { ftpSpin->stepUp(); });

    connect(reloadBtn, &QPushButton::clicked, &detailDlg, [&] {
        commitTitleRename();
        ftpSpin->interpretText();
        const int newFtp = ftpSpin->value();
        QString saveErr;
        if (!m_repository.setFtp(newFtp, &saveErr)) {
            showAppError(&detailDlg, QStringLiteral("Could not save FTP"), saveErr);
            return;
        }

        if (QFileInfo(workout.sourcePath).suffix().compare(QStringLiteral("fit"), Qt::CaseInsensitive) == 0 &&
            QFileInfo::exists(workout.sourcePath)) {
            Workout recalculated;
            QString fitErr;
            if (FitImporter::readFile(workout.sourcePath, newFtp, &recalculated, &fitErr)) {
                recalculated.id = workout.id;
                recalculated.name = workout.name;
                workout = recalculated;
            }
        }
        if (!m_repository.updateWorkout(workout, &saveErr)) {
            showAppError(&detailDlg, QStringLiteral("Could not save workout"), saveErr);
            return;
        }
        refreshWorkouts();
        rebuildDetailView(newFtp);
        statusLabel->setText(QString("Recalculated and saved for %1 W FTP.").arg(newFtp));
    });

    connect(bottomStartBtn, &QPushButton::clicked, &detailDlg, [&] {
        commitTitleRename();
        detailDlg.accept();
        startWorkoutById(workout.id, false);
    });

    connect(&detailDlg, &QDialog::finished, &detailDlg, [&](int) {
        commitTitleRename();
    });

    rebuildDetailView(ftpSpin->value());
    detailDlg.execFullscreen();
}
QWidget *MainWindow::activeOverlayBlurTarget() const
{
    if (m_pages && m_pages->currentIndex() == 1 && m_activityPage) {
        return m_activityPage->hudContent();
    }
    return m_libraryContent;
}

void MainWindow::showLibrary()
{
    const bool reopenRouteSetup = m_routeRideActive &&
        m_engine.snapshot().state == WorkoutSnapshot::State::Idle &&
        m_lastRouteId > 0;
    m_routeRideActive = false;
    m_routeRideEngine.stop();
    m_sensors.setTrainerTargetPower(-1);
    m_powerMatch.reset();
    m_lastPowerMatchTickMs = 0;
    m_engine.stop();
    m_pages->setCurrentIndex(0);
    setLibrarySection(reopenRouteSetup ? 2 : -1);
    if (reopenRouteSetup) {
        const qint64 routeId = m_lastRouteId;
        const RouteRideOptions opts = m_lastRouteOptions;
        QTimer::singleShot(0, this, [this, routeId, opts] {
            openRoutePreview(routeId, opts);
        });
    }
}
void MainWindow::updateSensorReadouts(const WorkoutTelemetry &telemetry)
{
    if (!m_deviceStatusStrip) return;
    const bool hrConnected = m_sensors.hasConnectedRole(QStringLiteral("heartRate")) || telemetry.heartRateAvailable;
    const bool powerConnected = m_sensors.hasConnectedRole(QStringLiteral("power")) || telemetry.powerAvailable;
    const bool cadenceConnected = m_sensors.hasConnectedRole(QStringLiteral("cadence")) || telemetry.cadenceAvailable;
    const bool trainerConnected = m_sensors.hasConnectedRole(QStringLiteral("trainer"));
    const QColor hrZone = telemetry.heartRateAvailable ? heartRateZoneColor(telemetry.heartRateBpm) : QColor("#ff4f6d");
    m_deviceStatusStrip->updateStatus(hrConnected, powerConnected, cadenceConnected, trainerConnected, telemetry, hrZone);
}

AmbientMorphSettings MainWindow::loadMorphingSettings() const
{
    AmbientMorphSettings settings;
    settings.ambientEnabled = m_repository.settingValue(QStringLiteral("ui/morphing/ambientEnabled"), QStringLiteral("1")) != QStringLiteral("0");
    settings.animatedEnabled = m_repository.settingValue(QStringLiteral("ui/morphing/animatedEnabled"), QStringLiteral("1")) != QStringLiteral("0");
    bool ok = false;
    const int blackOpacity = m_repository.settingValue(QStringLiteral("ui/morphing/blackOpacity"), QStringLiteral("80")).toInt(&ok);
    if (ok) settings.blackOpacityPct = qBound(0, blackOpacity, 100);

    for (int i = 0; i < 3; ++i) {
        const QString colorKey = QStringLiteral("ui/morphing/blob%1Color").arg(i);
        const QString intensityKey = QStringLiteral("ui/morphing/blob%1Intensity").arg(i);
        const QColor savedColor(m_repository.settingValue(colorKey, settings.blobs[i].colorHex));
        if (savedColor.isValid()) {
            settings.blobs[i].colorHex = savedColor.name(QColor::HexRgb).toUpper();
        }
        bool intOk = false;
        const int intensity = m_repository.settingValue(intensityKey, QStringLiteral("100")).toInt(&intOk);
        if (intOk) settings.blobs[i].intensityPct = qBound(0, intensity, 100);
    }
    return settings;
}

bool MainWindow::saveMorphingSettings(const AmbientMorphSettings &settings, QString *error)
{
    if (!m_repository.setSettingValue(QStringLiteral("ui/morphing/ambientEnabled"),
                                      settings.ambientEnabled ? QStringLiteral("1") : QStringLiteral("0"), error)) {
        return false;
    }
    if (!m_repository.setSettingValue(QStringLiteral("ui/morphing/animatedEnabled"),
                                      settings.animatedEnabled ? QStringLiteral("1") : QStringLiteral("0"), error)) {
        return false;
    }
    if (!m_repository.setSettingValue(QStringLiteral("ui/morphing/blackOpacity"),
                                      QString::number(qBound(0, settings.blackOpacityPct, 100)), error)) {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        const QColor color(settings.blobs[i].colorHex);
        const QString colorHex = color.isValid()
            ? color.name(QColor::HexRgb).toUpper()
            : AmbientMorphSettings().blobs[i].colorHex;
        if (!m_repository.setSettingValue(QStringLiteral("ui/morphing/blob%1Color").arg(i), colorHex, error)) {
            return false;
        }
        if (!m_repository.setSettingValue(QStringLiteral("ui/morphing/blob%1Intensity").arg(i),
                                          QString::number(qBound(0, settings.blobs[i].intensityPct, 100)), error)) {
            return false;
        }
    }
    AmbientDialog::setGlobalMorphSettings(settings);
    return true;
}

void MainWindow::updateExecution(const WorkoutSnapshot &s)
{
    if (m_routeRideActive) {
        m_powerMatch.reset();
        m_lastPowerMatchTickMs = 0;
        if (s.state != WorkoutSnapshot::State::Running)
            m_sensors.setTrainerTargetPower(-1);
        if (m_activityPage) {
            m_activityPage->applySnapshot(s, m_engine);
            m_activityPage->applyRouteSnapshot(m_routeRideEngine.snapshot());
        }
        return;
    }
    const bool active = m_audioCoachEnabled && m_voiceCoachEnabled &&
        QGuiApplication::applicationState() == Qt::ApplicationActive;
    m_voiceCoach.observe(s, m_displayWorkout, m_voiceFtp, active, m_voiceClock.elapsed());

    // Compatible Bluetooth FTMS / ANT+ FE-C trainers automatically follow ERG target
    // (optionally trimmed by PowerMatch) or manual resistance when ERG is off or in FreeRide intervals.
    const bool pmActive = (m_repository.settingValue(QStringLiteral("workout/powermatch_enabled"), QStringLiteral("0")) == QStringLiteral("1"))
        && m_sensors.hasDedicatedPowerMeterAndTrainer();
    if (s.state != WorkoutSnapshot::State::Running) {
        m_powerMatch.reset();
        m_lastPowerMatchTickMs = 0;
        m_sensors.setTrainerTargetPower(-1);
        if (m_activityPage) m_activityPage->setPowerMatchStatus(false, 0);
    } else if (!s.ergEnabled || s.intervalIsFreeRide) {
        m_sensors.setTrainerResistanceLevel(s.manualResistancePercent);
        if (m_activityPage) m_activityPage->setPowerMatchStatus(false, 0);
    } else if (pmActive) {
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (m_lastPowerMatchTickMs == 0 || nowMs - m_lastPowerMatchTickMs >= 1000) {
            m_lastPowerMatchCommandWatts = m_powerMatch.update(
                qRound(s.targetPowerWatts),
                s.telemetry.powerAvailable ? s.telemetry.powerWatts : 0.0,
                s.telemetry.cadenceAvailable ? s.telemetry.cadenceRpm : 0);
            m_lastPowerMatchTickMs = nowMs;
        }
        m_sensors.setTrainerTargetPower(m_lastPowerMatchCommandWatts);
        if (m_activityPage) m_activityPage->setPowerMatchStatus(true, m_powerMatch.offsetWatts());
    } else {
        m_powerMatch.reset();
        m_lastPowerMatchTickMs = 0;
        m_sensors.setTrainerTargetPower(qRound(s.targetPowerWatts));
        if (m_activityPage) m_activityPage->setPowerMatchStatus(false, 0);
    }
    if (m_activityPage) {
        m_activityPage->applySnapshot(s, m_engine);
    }
}
