// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Drawing.h"

#include <QHash>
#include <QRegularExpression>
#include <cmath>

using namespace Qt::StringLiterals;

namespace vectorTool {
namespace {
struct State {
    QTransform transform;
    QPen pen = QPen(Qt::black, 1.0, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
    QPainterPath path;
};
bool reasonable(const QTransform &t)
{
    for (double v : { t.m11(), t.m12(), t.m21(), t.m22(), t.dx(), t.dy() })
        if (!qIsFinite(v) || qAbs(v) > 1e7)
            return false;
    return t.isInvertible();
}
} // namespace

// This is deliberately a path data reader. No PostScript source is executed.
// Only numbers, explicit drawing operators and single-name aliases are accepted.
Error eps(const QByteArray &bytes, Drawing &out)
{
    if (!bytes.startsWith("%!PS-Adobe-") || !bytes.left(100).split('\n').first().contains("EPSF-"))
        return Error::Invalid;
    if (bytes.contains('\0') || bytes.contains("%%BeginBinary") || bytes.contains("%%BeginData"))
        return Error::Unsupported;
    const auto text = QString::fromLatin1(bytes);
    static const QRegularExpression box(
        uR"((?:^|[\r\n])%%(?:HiRes)?BoundingBox:\s*([^\s]+)\s+([^\s]+)\s+([^\s]+)\s+([^\s]+))"_s);
    auto matches = box.globalMatch(text);
    QRectF frame;
    while (matches.hasNext()) {
        const auto m = matches.next();
        if (m.capturedView(1) == u"(atend)")
            continue;
        double p[4];
        for (int i = 0; i < 4; ++i) {
            bool ok = false;
            p[i] = m.capturedView(i + 1).toDouble(&ok);
            if (!ok || !qIsFinite(p[i]) || qAbs(p[i]) > 1e6)
                return Error::Invalid;
        }
        frame = QRectF(p[0], p[1], p[2] - p[0], p[3] - p[1]);
        if (!frame.isValid())
            return Error::Invalid;
    }
    if (!frame.isValid())
        return Error::Invalid;
    out.size = (frame.size() * (96.0 / 72)).toSize();
    if (!validSize(out.size))
        return Error::TooLarge;
    State s;
    s.transform.scale(out.size.width() / frame.width(), -out.size.height() / frame.height());
    s.transform.translate(-frame.left(), -frame.bottom());
    QList<State> stack;
    QList<double> a;
    QHash<QString, QString> aliases;
    static const QRegularExpression token(uR"(%[^\r\n]*|[^\s%{}\[\]]+|[{}\[\]])"_s);
    auto it = token.globalMatch(text);
    int tokens = 0, dash = -1;
    while (it.hasNext()) {
        if (++tokens > 1500000 || s.path.elementCount() > 1000000)
            return Error::TooLarge;
        auto op = it.next().captured();
        if (op.startsWith(u'%'))
            continue;
        if (op.size() > 128)
            return Error::Unsupported;
        if (op.startsWith(u'/')) {
            if (aliases.size() > 128 || !it.hasNext() || it.next().captured() != u"{"
                || !it.hasNext())
                return Error::Unsupported;
            const auto name = it.next().captured();
            if (!it.hasNext() || it.next().captured() != u"}" || !it.hasNext())
                return Error::Unsupported;
            auto end = it.next().captured();
            if (end == u"bind" && it.hasNext())
                end = it.next().captured();
            if (end != u"def" || name.startsWith(u'/'))
                return Error::Unsupported;
            aliases.insert(op.mid(1), name);
            continue;
        }
        if (aliases.contains(op))
            op = aliases.value(op);
        bool numeric = false;
        const double v = op.toDouble(&numeric);
        if (numeric) {
            if (!qIsFinite(v) || qAbs(v) > 1e7 || a.size() >= 48)
                return Error::TooLarge;
            a.append(v);
            continue;
        }
        const int n = int(a.size());
        if (op == u"[" && !n && dash < 0) {
            dash = -2;
            continue;
        }
        if (op == u"]" && dash == -2) {
            dash = n;
            continue;
        }
        if (dash != -1 && op != u"setdash")
            return Error::Unsupported;
        const auto draw = [&](QPainterPath path, bool stroke, Qt::FillRule rule = Qt::WindingFill) {
            path.setFillRule(rule);
            return out.add(std::move(path), stroke ? s.pen : QPen(Qt::NoPen),
                           stroke ? QBrush(Qt::NoBrush) : s.pen.brush(), s.transform);
        };
        if (op == u"gsave" && n == 0 && stack.size() < 48)
            stack.append(s);
        else if (op == u"grestore" && n == 0 && !stack.isEmpty())
            s = stack.takeLast();
        else if (op == u"newpath" && n == 0)
            s.path.clear();
        else if (op == u"closepath" && n == 0)
            s.path.closeSubpath();
        else if ((op == u"moveto" || op == u"rmoveto") && n == 2)
            s.path.moveTo(QPointF(a[0], a[1])
                          + (op == u"rmoveto" ? s.path.currentPosition() : QPointF()));
        else if ((op == u"lineto" || op == u"rlineto") && n == 2)
            s.path.lineTo(QPointF(a[0], a[1])
                          + (op == u"rlineto" ? s.path.currentPosition() : QPointF()));
        else if ((op == u"curveto" || op == u"rcurveto") && n == 6) {
            const auto origin = op == u"rcurveto" ? s.path.currentPosition() : QPointF();
            s.path.cubicTo(QPointF(a[0], a[1]) + origin, QPointF(a[2], a[3]) + origin,
                           QPointF(a[4], a[5]) + origin);
        } else if ((op == u"arc" || op == u"arcn") && n == 5 && a[2] > 0) {
            const auto r = a[2];
            const QRectF rect(a[0] - r, a[1] - r, r * 2, r * 2);
            double sweep = a[4] - a[3];
            if (qAbs(sweep) > 360)
                return Error::Unsupported;
            if (op == u"arc" && sweep < 0)
                sweep += 360;
            if (op == u"arcn" && sweep > 0)
                sweep -= 360;
            if (!s.path.elementCount())
                s.path.arcMoveTo(rect, -a[3]);
            s.path.arcTo(rect, -a[3], -sweep);
        } else if ((op == u"rectfill" || op == u"rectstroke") && n == 4) {
            QPainterPath path;
            path.addRect(QRectF(a[0], a[1], a[2], a[3]).normalized());
            if (!draw(path, op == u"rectstroke"))
                return Error::TooLarge;
        } else if ((op == u"stroke" || op == u"fill" || op == u"eofill") && n == 0) {
            if (!s.path.isEmpty()
                && !draw(s.path, op == u"stroke",
                         op == u"eofill" ? Qt::OddEvenFill : Qt::WindingFill))
                return Error::TooLarge;
            s.path = QPainterPath{};
        } else if (op == u"setlinewidth" && n == 1 && a[0] >= 0 && a[0] < 32768)
            s.pen.setWidthF(a[0]);
        else if (op == u"setmiterlimit" && n == 1 && a[0] >= 1 && a[0] <= 1000)
            s.pen.setMiterLimit(a[0]);
        else if (op == u"setlinecap" && n == 1 && a[0] >= 0 && a[0] <= 2)
            s.pen.setCapStyle(a[0] == 0 ? Qt::FlatCap : a[0] == 1 ? Qt::RoundCap : Qt::SquareCap);
        else if (op == u"setlinejoin" && n == 1 && a[0] >= 0 && a[0] <= 2)
            s.pen.setJoinStyle(a[0] == 0   ? Qt::MiterJoin
                               : a[0] == 1 ? Qt::RoundJoin
                                           : Qt::BevelJoin);
        else if (op == u"setdash" && dash >= 0 && n == dash + 1) {
            const auto offset = a.takeLast();
            if (!dash)
                s.pen.setStyle(Qt::SolidLine);
            else {
                const double unit = s.pen.widthF() > 0 ? s.pen.widthF() : 1;
                for (auto &d : a) {
                    if (d < 0.01 || d > 10000)
                        return Error::Unsupported;
                    d /= unit;
                }
                if (dash % 2)
                    a += QList<double>(a);
                s.pen.setDashPattern(a);
                s.pen.setDashOffset(offset / unit);
            }
            dash = -1;
        } else if ((op == u"setrgbcolor" && n == 3) || (op == u"setgray" && n == 1)
                   || (op == u"setcmykcolor" && n == 4)) {
            for (double d : a)
                if (d < 0 || d > 1)
                    return Error::Invalid;
            if (n == 1)
                s.pen.setColor(QColor::fromRgbF(float(a[0]), float(a[0]), float(a[0])));
            if (n == 3)
                s.pen.setColor(QColor::fromRgbF(float(a[0]), float(a[1]), float(a[2])));
            if (n == 4)
                s.pen.setColor(
                    QColor::fromCmykF(float(a[0]), float(a[1]), float(a[2]), float(a[3])));
        } else if (op == u"showpage" && n == 0) {
        } else if (s.path.elementCount() == 0 && op == u"translate" && n == 2)
            s.transform.translate(a[0], a[1]);
        else if (s.path.elementCount() == 0 && op == u"scale" && n == 2)
            s.transform.scale(a[0], a[1]);
        else if (s.path.elementCount() == 0 && op == u"rotate" && n == 1)
            s.transform.rotate(a[0]);
        else
            return Error::Unsupported;
        if (!reasonable(s.transform))
            return Error::TooLarge;
        a.clear();
    }
    if (!a.isEmpty() || !stack.isEmpty() || dash != -1 || out.shapes.isEmpty())
        return Error::Invalid;
    return Error::None;
}
} // namespace vectorTool
