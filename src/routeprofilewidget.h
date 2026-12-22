#pragma once

#include "route.h"

#include <QWidget>

class RouteProfileWidget final : public QWidget {
public:
    explicit RouteProfileWidget(QWidget *parent = nullptr);
    void setRoute(const GpxRoute &route);
    void setProgress(double distanceMeters);
    void setCompact(bool compact);
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    GpxRoute m_route;
    double m_progressMeters = 0.0;
    bool m_compact = false;
};
