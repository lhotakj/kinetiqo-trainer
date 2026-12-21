#pragma once

#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QVariant>

// A single button hit target; painting the contents keeps remote focus on the card.
class HomeLibraryCard final : public QPushButton {
public:
    HomeLibraryCard(const QString &title, const QString &imagePath, int screenHeight,
                    QWidget *parent = nullptr)
        : QPushButton(parent), m_title(title), m_artwork(imagePath), m_screenHeight(screenHeight)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setMinimumSize(0, 0);
        setToolTip(QStringLiteral("Open %1").arg(title));
        setAccessibleName(title);
        setStyleSheet(QStringLiteral("QPushButton{background:transparent;border:0;padding:0;}"));
        setCount(0);
    }

    void setCount(qsizetype count)
    {
        m_count = QString::number(count);
        setAccessibleDescription(QStringLiteral("%1 available. Open %2.").arg(m_count, m_title));
        update();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QPushButton::resizeEvent(event);
        setProperty("tvFocusRadius", qRound(height() * 0.20));
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QRectF bounds = QRectF(rect()).adjusted(1, 1, -1, -1);
        const qreal radius = height() * 0.20;
        QPainterPath clip;
        clip.addRoundedRect(bounds, radius, radius);
        painter.setClipPath(clip);
        painter.fillPath(clip, isDown() ? QColor(12, 12, 12, 64)
                                     : QColor(16, 16, 16, 26));

        if (!m_artwork.isNull()) {
            // Preserve the PNG's alpha and aspect ratio; keep text 100% opaque.
            const QSizeF imageSize = QSizeF(m_artwork.size()).scaled(bounds.size(), Qt::KeepAspectRatioByExpanding);
            const QRectF imageRect(QPointF(bounds.left(), bounds.center().y() - imageSize.height() / 2), imageSize);
            painter.setOpacity(isDown() ? 0.20 : underMouse() ? 0.38 : 0.28);
            painter.drawPixmap(imageRect, m_artwork, QRectF(m_artwork.rect()));
            painter.setOpacity(1.0);
            QLinearGradient scrim(bounds.topLeft(), bounds.topRight());
            scrim.setColorAt(0.0, QColor(0, 0, 0, 0));
            scrim.setColorAt(0.55, QColor(0, 0, 0, 10));
            scrim.setColorAt(1.0, QColor(0, 0, 0, 60));
            painter.fillPath(clip, scrim);
        }

        const qreal pad = qMin(height() * 0.14, width() * 0.08);
        const QRectF content = bounds.adjusted(pad, pad, -pad, -pad);
        QFont titleFont(QStringLiteral("Inter"));
        titleFont.setWeight(QFont::Bold);
        titleFont.setPixelSize(qMax(1, qRound(qMin(m_screenHeight * 0.05, height() * 0.15))));
        while (titleFont.pixelSize() > 1 && QFontMetrics(titleFont).horizontalAdvance(m_title) > content.width())
            titleFont.setPixelSize(titleFont.pixelSize() - 1);
        painter.setFont(titleFont);
        painter.setPen(Qt::white);
        const QRectF titleBounds = content.adjusted(0, -pad * 0.35, 0, 0);
        painter.drawText(titleBounds, Qt::AlignTop | Qt::AlignRight, m_title);

        QFont valueFont(QStringLiteral("Inter"));
        valueFont.setWeight(QFont::Bold);
        valueFont.setPixelSize(qMax(1, qRound(qMin(m_screenHeight * 0.13, height() * 0.36))));
        while (valueFont.pixelSize() > 1 && QFontMetrics(valueFont).horizontalAdvance(m_count) > content.width())
            valueFont.setPixelSize(valueFont.pixelSize() - 1);
        painter.setFont(valueFont);
        painter.drawText(content, Qt::AlignBottom | Qt::AlignRight, m_count);

        painter.setClipping(false);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(underMouse() ? QColor(255, 255, 255, 90) : QColor(255, 255, 255, 38), 1));
        painter.drawRoundedRect(bounds, radius, radius);
    }

private:
    QString m_title;
    QString m_count;
    QPixmap m_artwork;
    int m_screenHeight;
};
