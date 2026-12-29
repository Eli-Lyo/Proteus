// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "Protocol.h"
#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>
#include <memory>

namespace vectorTool {
// Dimensions are always logical canvas pixels at 96 DPI.
inline bool validSize(QSize size)
{
    return !size.isEmpty() && size.width() <= 32768 && size.height() <= 32768
           && qint64(size.width()) * size.height() <= MaxPixels;
}
struct Shape {
    QPainterPath geometry;
    QPen pen;
    QBrush brush;
    QTransform transform;
};
struct Drawing {
    QSize size;
    std::unique_ptr<QSvgRenderer> svg;
    QList<Shape> shapes;
    int elements = 0;
    bool add(QPainterPath path, const QPen &pen, const QBrush &brush, const QTransform &transform)
    {
        if (shapes.size() >= 65536 || (elements += path.elementCount()) > 1000000)
            return false;
        const auto bounds = transform.mapRect(path.controlPointRect());
        for (const auto v :
             { bounds.left(), bounds.right(), bounds.top(), bounds.bottom(), pen.widthF() })
            if (!qIsFinite(v) || qAbs(v) > 10000000)
                return false;
        shapes.append({ std::move(path), pen, brush, transform });
        return true;
    }
    void paint(QPainter &p, const QSize &canvas) const
    {
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing
                         | QPainter::SmoothPixmapTransform);
        if (svg) {
            svg->render(&p, QRectF(QPointF(), canvas));
            return;
        }
        p.scale(qreal(canvas.width()) / size.width(), qreal(canvas.height()) / size.height());
        for (const auto &s : shapes) {
            p.save();
            p.setWorldTransform(s.transform, true);
            p.setBrush(s.brush);
            p.setPen(s.pen);
            p.drawPath(s.geometry);
            p.restore();
        }
    }
};
Error svg(const QByteArray &bytes, Drawing &out);
Error eps(const QByteArray &bytes, Drawing &out);
Error meta(QByteArrayView bytes, bool enhanced, Drawing &out);
} // namespace vectorTool
