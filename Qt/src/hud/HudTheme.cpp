#include "HudTheme.h"
#include <algorithm>

namespace HudUi {
double Theme::radius(Shape shape, const QRectF &bounds) const {
    switch (shape) {
    case Shape::Panel:
        return panelRadius;
    case Shape::Group:
        return corners.group;
    case Shape::Selection:
        return corners.selection;
    case Shape::Artwork:
        return corners.artwork;
    case Shape::Capsule:
        return corners.capsule ? std::min(bounds.width(), bounds.height()) / 2 : 0;
    }
    return 0;
}

QString roundedRectPath(const QRectF &rect, double radius) {
    const double r = std::clamp(radius, 0., std::min(rect.width(), rect.height()) / 2.);
    if (r <= 0.01) {
        return QStringLiteral("M %1 %2 H %3 V %4 H %1 Z")
            .arg(rect.left())
            .arg(rect.top())
            .arg(rect.right())
            .arg(rect.bottom());
    }
    // 四段三次贝塞尔拟合圆角与胶囊两端半圆。
    constexpr double kappa = 0.5522847498;
    const double c = r * kappa;
    const double l = rect.left();
    const double t = rect.top();
    const double rg = rect.right();
    const double b = rect.bottom();
    return QStringLiteral("M %1 %2 H %3 C %4 %2 %5 %6 %5 %7 V %8 C %5 %9 %4 %10 %3 %10 "
                          "H %1 C %11 %10 %12 %9 %12 %8 V %7 C %12 %6 %11 %2 %1 %2 Z")
        .arg(l + r)
        .arg(t)
        .arg(rg - r)
        .arg(rg - r + c)
        .arg(rg)
        .arg(t + r - c)
        .arg(t + r)
        .arg(b - r)
        .arg(b - r + c)
        .arg(b)
        .arg(l + r - c)
        .arg(l);
}
}
