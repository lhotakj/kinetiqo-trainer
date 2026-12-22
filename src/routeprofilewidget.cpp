#include "routeprofilewidget.h"

#include "routeanalyzer.h"

#include <QFont>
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
}

void RouteProfileWidget::setRoute(const GpxRoute &route)
{
    m_route = route;
    m_progressMeters = 0.0;
    update();
}

void RouteProfileWidget::setProgress(double distanceMeters)
{
    const double bounded = qBound(0.0, distanceMeters, m_route.distanceMeters);
    if (qAbs(bounded - m_progressMeters) < 0.25) return;
    m_progressMeters = bounded;
    update();
}

void RouteProfileWidget::setCompact(bool compact)
{
    if (m_compact == compact) return;
    m_compact = compact;
    updateGeometry();
    update();
}

QSize RouteProfileWidget::minimumSizeHint() const
{
    return m_compact ? QSize(180, 90) : QSize(320, 160);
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

    const qreal leftPad = m_compact ? 5.0 : 44.0;
    const qreal rightPad = m_compact ? 5.0 : 14.0;
    const qreal topPad = m_compact ? 6.0 : 18.0;
    const qreal bottomPad = m_compact ? 6.0 : 28.0;
    const QRectF plot = bounds.adjusted(leftPad, topPad, -rightPad, -bottomPad);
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

    // Sample once per horizontal pixel. Rendering cost is bounded by widget width,
    // even for million-point GPX files.
    const int columns = qMax(2, qRound(plot.width()));
    QPointF previous(plot.left(), toY(m_route.points.first().filteredElevationMeters));
    for (int x = 0; x < columns; ++x) {
        const double distance = m_route.distanceMeters * static_cast<double>(x) / (columns - 1);
        const RoutePosition position = RouteAnalyzer::positionAtDistance(m_route, distance);
        if (!position.hasElevation) continue;
        const QPointF current(plot.left() + plot.width() * static_cast<double>(x) / (columns - 1),
                              toY(position.elevationMeters));
        const QColor terrainColor = position.terrainKind == TerrainKind::Unknown
            ? RouteAnalyzer::colorForGrade(position.hasGrade ? position.gradePercent : 0.0)
            : RouteAnalyzer::colorForTerrain(position.terrainKind);
        QPen pen(terrainColor, m_compact ? 2.0 : 3.0, Qt::SolidLine, Qt::RoundCap);
        painter.setPen(pen);
        painter.drawLine(previous, current);
        QPainterPath area;
        area.moveTo(previous);
        area.lineTo(current);
        area.lineTo(current.x(), plot.bottom());
        area.lineTo(previous.x(), plot.bottom());
        area.closeSubpath();
        QColor fill = terrainColor;
        fill.setAlpha(m_compact ? 65 : 75);
        painter.fillPath(area, fill);
        previous = current;
    }

    const double riderFraction = qBound(0.0, m_progressMeters / m_route.distanceMeters, 1.0);
    const qreal riderX = plot.left() + plot.width() * riderFraction;
    const RoutePosition rider = RouteAnalyzer::positionAtDistance(m_route, m_progressMeters);
    const qreal riderY = rider.hasElevation ? toY(rider.elevationMeters) : plot.center().y();
    painter.setPen(QPen(QColor("#ffffff"), m_compact ? 1.5 : 2.0));
    painter.drawLine(QPointF(riderX, plot.top()), QPointF(riderX, plot.bottom()));
    painter.setBrush(QColor("#ffffff"));
    painter.drawEllipse(QPointF(riderX, riderY), m_compact ? 4.0 : 6.0, m_compact ? 4.0 : 6.0);

    if (!m_compact) {
        QFont labelFont = painter.font();
        labelFont.setPixelSize(11);
        labelFont.setWeight(QFont::DemiBold);
        painter.setFont(labelFont);
        painter.setPen(QColor("#9ea9ba"));
        painter.drawText(QRectF(bounds.left() + 8, plot.top(), leftPad - 12, 18),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("%1 m").arg(qRound(m_route.maxElevationMeters)));
        painter.drawText(QRectF(bounds.left() + 8, plot.bottom() - 18, leftPad - 12, 18),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("%1 m").arg(qRound(m_route.minElevationMeters)));
        painter.drawText(QRectF(plot.left(), plot.bottom() + 5, plot.width() / 2, 18),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("0 km"));
        painter.drawText(QRectF(plot.left() + plot.width() / 2, plot.bottom() + 5, plot.width() / 2, 18),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("%1 km").arg(m_route.distanceMeters / 1000.0, 0, 'f', 1));
    }
}
