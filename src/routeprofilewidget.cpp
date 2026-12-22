#include "routeprofilewidget.h"

#include "routeanalyzer.h"

#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <algorithm>
#include <cmath>

RouteProfileWidget::RouteProfileWidget(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(90);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
}

void RouteProfileWidget::setRoute(const GpxRoute &route)
{
    m_route = route;
    m_progressMeters = 0.0;
    m_highlightedSegment = -1;
    m_hoverActive = false;
    update();
}

void RouteProfileWidget::setProgress(double distanceMeters)
{
    const double bounded = qBound(0.0, distanceMeters, m_route.distanceMeters);
    if (qAbs(bounded - m_progressMeters) < 0.25) return;
    m_progressMeters = bounded;
    update();
}

void RouteProfileWidget::setHighlightedSegment(int segmentIndex)
{
    if (m_highlightedSegment == segmentIndex) return;
    m_highlightedSegment = segmentIndex;
    update();
}

void RouteProfileWidget::setCompact(bool compact)
{
    if (m_compact == compact) return;
    m_compact = compact;
    if (m_compact) m_hoverActive = false;
    updateGeometry();
    update();
}

QSize RouteProfileWidget::minimumSizeHint() const
{
    return m_compact ? QSize(180, 90) : QSize(320, 160);
}

int RouteProfileWidget::axisFontPixelSize() const
{
    return qBound(13, qRound(height() * 0.046), 22);
}

QRectF RouteProfileWidget::plotRect() const
{
    const QRectF bounds = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
    if (m_compact) {
        return bounds.adjusted(5.0, 6.0, -5.0, -6.0);
    }
    QFont labelFont = font();
    labelFont.setPixelSize(axisFontPixelSize());
    labelFont.setWeight(QFont::DemiBold);
    const QFontMetrics fm(labelFont);
    const QString maxLbl = QStringLiteral("%1 m").arg(qRound(m_route.maxElevationMeters));
    const qreal leftPad = qMax<qreal>(64.0, fm.horizontalAdvance(maxLbl) + 18.0);
    const qreal rightPad = 18.0;
    const qreal topPad = 18.0;
    const qreal bottomPad = qMax<qreal>(34.0, fm.height() + 14.0);
    return bounds.adjusted(leftPad, topPad, -rightPad, -bottomPad);
}

void RouteProfileWidget::mousePressEvent(QMouseEvent *event)
{
    if (!m_compact && event->button() == Qt::LeftButton &&
        m_route.points.size() >= 2 && m_route.distanceMeters > 0.0) {
        const QRectF plot = plotRect();
        if (!plot.isEmpty() && plot.contains(event->position())) {
            const double fraction = qBound(0.0, (event->position().x() - plot.left()) / plot.width(), 1.0);
            const RoutePosition pos = RouteAnalyzer::positionAtDistance(m_route, m_route.distanceMeters * fraction);
            if (pos.segmentIndex >= 0) {
                emit segmentClicked(pos.segmentIndex);
            }
        }
    }
    QWidget::mousePressEvent(event);
}

void RouteProfileWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_compact || m_route.points.size() < 2 || m_route.distanceMeters <= 0.0) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const QRectF plot = plotRect();
    if (!plot.isEmpty() && plot.contains(event->position())) {
        const double fraction = qBound(0.0, (event->position().x() - plot.left()) / plot.width(), 1.0);
        m_hoverActive = true;
        m_hoverDistanceMeters = m_route.distanceMeters * fraction;
        update();
    } else if (m_hoverActive) {
        m_hoverActive = false;
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void RouteProfileWidget::leaveEvent(QEvent *event)
{
    if (m_hoverActive) {
        m_hoverActive = false;
        update();
    }
    QWidget::leaveEvent(event);
}

void RouteProfileWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF bounds = QRectF(rect()).adjusted(2.0, 2.0, -2.0, -2.0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(13, 17, 24, 150));
    painter.drawRoundedRect(bounds, 12.0, 12.0);

    if (m_route.points.size() < 2 || m_route.distanceMeters <= 0.0) {
        painter.setPen(QColor("#9ea9ba"));
        painter.drawText(bounds, Qt::AlignCenter, QStringLiteral("Import a GPX route to preview its elevation profile"));
        return;
    }

    const QRectF plot = plotRect();
    const qreal leftPad = plot.left() - bounds.left();
    const double range = std::max(1.0, m_route.maxElevationMeters - m_route.minElevationMeters);
    const double minElevation = m_route.minElevationMeters - range * 0.08;
    const double maxElevation = m_route.maxElevationMeters + range * 0.12;
    const auto toY = [&](double elevation) {
        const double fraction = (elevation - minElevation) / std::max(1.0, maxElevation - minElevation);
        return plot.bottom() - fraction * plot.height();
    };

    painter.setPen(QPen(QColor(255, 255, 255, 28), 1.0, Qt::DashLine));
    for (int line = 1; line <= 3; ++line) {
        const qreal y = plot.top() + plot.height() * line / 4.0;
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }

    // Sample once per horizontal pixel. Render the translucent area without
    // antialiasing first so adjacent columns do not show vertical seam stripes,
    // then draw the smooth antialiased elevation trace on top.
    const int columns = qMax(2, qRound(plot.width()));
    struct ColumnSample {
        QPointF pt;
        QColor color;
    };
    QList<ColumnSample> samples;
    samples.reserve(columns);
    for (int x = 0; x < columns; ++x) {
        const double distance = m_route.distanceMeters * static_cast<double>(x) / (columns - 1);
        const RoutePosition position = RouteAnalyzer::positionAtDistance(m_route, distance);
        if (!position.hasElevation) continue;
        const QPointF current(plot.left() + plot.width() * static_cast<double>(x) / (columns - 1),
                              toY(position.elevationMeters));
        const QColor terrainColor = position.terrainKind == TerrainKind::Unknown
            ? RouteAnalyzer::colorForGrade(position.hasGrade ? position.gradePercent : 0.0)
            : RouteAnalyzer::colorForTerrain(position.terrainKind);
        samples.append({current, terrainColor});
    }

    painter.setRenderHint(QPainter::Antialiasing, false);
    for (int i = 1; i < samples.size(); ++i) {
        const QPointF &prev = samples.at(i - 1).pt;
        const QPointF &curr = samples.at(i).pt;
        QPainterPath area;
        area.moveTo(prev);
        area.lineTo(curr);
        area.lineTo(curr.x(), plot.bottom());
        area.lineTo(prev.x(), plot.bottom());
        area.closeSubpath();
        QColor fill = samples.at(i).color;
        fill.setAlpha(m_compact ? 65 : 75);
        painter.fillPath(area, fill);
    }
    painter.setRenderHint(QPainter::Antialiasing, true);
    for (int i = 1; i < samples.size(); ++i) {
        QPen pen(samples.at(i).color, m_compact ? 2.0 : 3.0, Qt::SolidLine, Qt::RoundCap);
        painter.setPen(pen);
        painter.drawLine(samples.at(i - 1).pt, samples.at(i).pt);
    }

    if (m_highlightedSegment >= 0 && m_highlightedSegment < m_route.segments.size()) {
        const RouteSegment &seg = m_route.segments.at(m_highlightedSegment);
        const qreal x1 = plot.left() + plot.width() * qBound(0.0, seg.startDistanceMeters / m_route.distanceMeters, 1.0);
        const qreal x2 = plot.left() + plot.width() * qBound(0.0, seg.endDistanceMeters / m_route.distanceMeters, 1.0);
        QColor segColor = RouteAnalyzer::colorForTerrain(seg.kind);
        segColor.setAlpha(45);
        painter.fillRect(QRectF(x1, plot.top(), qMax<qreal>(3.0, x2 - x1), plot.height()), segColor);
    }

    const double riderFraction = qBound(0.0, m_progressMeters / m_route.distanceMeters, 1.0);
    const qreal riderX = plot.left() + plot.width() * riderFraction;
    const RoutePosition rider = RouteAnalyzer::positionAtDistance(m_route, m_progressMeters);
    const qreal riderY = rider.hasElevation ? toY(rider.elevationMeters) : plot.center().y();
    painter.setPen(QPen(QColor("#ffffff"), m_compact ? 1.5 : 2.0));
    painter.drawLine(QPointF(riderX, plot.top()), QPointF(riderX, plot.bottom()));
    painter.setBrush(QColor("#ffffff"));
    painter.drawEllipse(QPointF(riderX, riderY), m_compact ? 4.0 : 6.0, m_compact ? 4.0 : 6.0);

    if (m_hoverActive && !m_compact) {
        const RoutePosition hover = RouteAnalyzer::positionAtDistance(m_route, m_hoverDistanceMeters);
        const qreal hx = plot.left() + plot.width() * qBound(0.0, m_hoverDistanceMeters / m_route.distanceMeters, 1.0);
        const qreal hy = hover.hasElevation ? toY(hover.elevationMeters) : plot.center().y();
        painter.setPen(QPen(QColor(255, 255, 255, 160), 1.0, Qt::DashLine));
        painter.drawLine(QPointF(hx, plot.top()), QPointF(hx, plot.bottom()));
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#65d8ff"));
        painter.drawEllipse(QPointF(hx, hy), 5.0, 5.0);

        const QString tip = hover.hasElevation
            ? QStringLiteral("%1 km · %2 m · %3%")
                  .arg(m_hoverDistanceMeters / 1000.0, 0, 'f', 2)
                  .arg(qRound(hover.elevationMeters))
                  .arg(hover.hasGrade ? QString::number(hover.gradePercent, 'f', 1) : QStringLiteral("0.0"))
            : QStringLiteral("%1 km").arg(m_hoverDistanceMeters / 1000.0, 0, 'f', 2);
        QFont tipFont = painter.font();
        tipFont.setPixelSize(qBound(14, qRound(height() * 0.052), 24));
        tipFont.setWeight(QFont::Bold);
        painter.setFont(tipFont);
        const QFontMetrics fm(tipFont);
        const qreal tipW = fm.horizontalAdvance(tip) + 22.0;
        const qreal tipH = fm.height() + 12.0;
        const qreal tipX = qBound(plot.left(), hx - tipW / 2.0, plot.right() - tipW);
        const qreal tipY = plot.top() + 4.0;
        painter.setBrush(QColor(13, 17, 24, 225));
        painter.setPen(QPen(QColor(101, 216, 255, 160), 1.5));
        painter.drawRoundedRect(QRectF(tipX, tipY, tipW, tipH), 8.0, 8.0);
        painter.setPen(QColor("#ffffff"));
        painter.drawText(QRectF(tipX, tipY, tipW, tipH), Qt::AlignCenter, tip);
    }

    if (!m_compact) {
        QFont labelFont = painter.font();
        labelFont.setPixelSize(axisFontPixelSize());
        labelFont.setWeight(QFont::DemiBold);
        painter.setFont(labelFont);
        const QFontMetrics lfm(labelFont);
        const qreal lh = lfm.height() + 4.0;
        painter.setPen(QColor("#b8c5d6"));
        painter.drawText(QRectF(bounds.left() + 8, plot.top(), leftPad - 14, lh),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("%1 m").arg(qRound(m_route.maxElevationMeters)));
        painter.drawText(QRectF(bounds.left() + 8, plot.bottom() - lh, leftPad - 14, lh),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("%1 m").arg(qRound(m_route.minElevationMeters)));
        painter.drawText(QRectF(plot.left(), plot.bottom() + 6, plot.width() / 2, lh),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("0 km"));
        painter.drawText(QRectF(plot.left() + plot.width() / 2, plot.bottom() + 6, plot.width() / 2, lh),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("%1 km").arg(m_route.distanceMeters / 1000.0, 0, 'f', 1));
    }
}
