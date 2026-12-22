#pragma once

#include "route.h"

#include <QWidget>

class RouteProfileWidget final : public QWidget {
    Q_OBJECT
public:
    explicit RouteProfileWidget(QWidget *parent = nullptr);
    void setRoute(const GpxRoute &route);
    void setProgress(double distanceMeters);
    void setHighlightedSegment(int segmentIndex);
    void setCompact(bool compact);
    QSize minimumSizeHint() const override;

signals:
    void segmentClicked(int segmentIndex);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    int axisFontPixelSize() const;
    QRectF plotRect() const;
    GpxRoute m_route;
    double m_progressMeters = 0.0;
    int m_highlightedSegment = -1;
    bool m_hoverActive = false;
    double m_hoverDistanceMeters = 0.0;
    bool m_compact = false;
};
