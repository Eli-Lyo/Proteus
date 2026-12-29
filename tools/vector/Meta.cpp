// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Drawing.h"

#include <QFontMetricsF>
#include <QHash>
#include <QtEndian>
#include <qt_windows.h>

#include <bit>
#include <cmath>

namespace vectorTool {
namespace {
// Read self-contained drawing records, never pass user-provided metafile
// handles to GDI. Escape, spooler, embedded bitmap and driver operations
// are outside this format subset.
struct Record {
    QByteArrayView data;
    qint64 size() const
    {
        return data.size();
    }
    void require(qint64 offset, qint64 count) const
    {
        if (offset < 0 || count < 0 || offset > size() || count > size() - offset)
            throw Error::Invalid;
    }
    Record slice(qint64 offset, qint64 count) const
    {
        require(offset, count);
        return { data.sliced(offset, count) };
    }
    quint16 u16(int i) const
    {
        require(i, 2);
        return qFromLittleEndian<quint16>(data.data() + i);
    }
    quint32 u32(int i) const
    {
        require(i, 4);
        return qFromLittleEndian<quint32>(data.data() + i);
    }
    int s16(int i) const
    {
        return qint16(u16(i));
    }
    int s32(int i) const
    {
        return qint32(u32(i));
    }
    double scalar(int i) const
    {
        const auto f = std::bit_cast<float>(u32(i));
        if (!qIsFinite(f) || qAbs(f) > 1e6)
            throw Error::Invalid;
        return f;
    }
    QPointF point(int i, bool shortPoints = false) const
    {
        return shortPoints ? QPointF(s16(i), s16(i + 2)) : QPointF(s32(i), s32(i + 4));
    }
    QColor color(int i) const
    {
        const auto c = u32(i);
        return QColor(int(c & 255), int((c >> 8) & 255), int((c >> 16) & 255));
    }
};

struct Object {
    enum Type { Pen, Brush, Font } type;
    QPen pen;
    QBrush brush;
    QFont font;
    explicit Object(Type t = Pen)
        : type(t)
    {
    }
};
struct State {
    QPen pen = QPen(Qt::black);
    QBrush brush = QBrush(Qt::white);
    QFont font;
    QColor textColor = Qt::black;
    Qt::FillRule fill = Qt::OddEvenFill;
    QPointF origin, viewport, current;
    QSizeF extent, viewExtent;
    QTransform world;
    int align = 0;
    int mode = MM_TEXT;
};

QPen makePen(int style, double width, QColor color)
{
    switch (style & 15) {
    case PS_NULL:
        return QPen(Qt::NoPen);
    case PS_SOLID:
    case PS_DASH:
    case PS_DOT:
    case PS_DASHDOT:
    case PS_DASHDOTDOT:
    case PS_INSIDEFRAME:
        break;
    default:
        throw Error::Unsupported;
    }
    if (qAbs(width) > 32767)
        throw Error::TooLarge;
    static const Qt::PenStyle styles[] = { Qt::SolidLine,   Qt::DashLine,       Qt::DotLine,
                                           Qt::DashDotLine, Qt::DashDotDotLine, Qt::NoPen,
                                           Qt::SolidLine };
    return QPen(color, qMax(1.0, qAbs(width)), styles[style & 15],
                (style & PS_ENDCAP_MASK) == PS_ENDCAP_FLAT     ? Qt::FlatCap
                : (style & PS_ENDCAP_MASK) == PS_ENDCAP_SQUARE ? Qt::SquareCap
                                                               : Qt::RoundCap,
                (style & PS_JOIN_MASK) == PS_JOIN_MITER   ? Qt::MiterJoin
                : (style & PS_JOIN_MASK) == PS_JOIN_BEVEL ? Qt::BevelJoin
                                                          : Qt::RoundJoin);
}

QBrush makeBrush(int style, QColor color)
{
    if (style == BS_SOLID)
        return QBrush(color);
    if (style == BS_NULL)
        return Qt::NoBrush;
    throw Error::Unsupported;
}

class Reader {
    Drawing &out;
    State s;
    QList<State> stack;
    QHash<quint32, Object> objects;
    QRectF frame;
    QPainterPath path;
    bool building = false;
    int steps = 0;

    QTransform transform() const
    {
        const double sx = out.size.width() / frame.width();
        const double sy = out.size.height() / frame.height();
        double x = 1, y = 1;
        if ((s.mode == MM_ANISOTROPIC || s.mode == MM_ISOTROPIC) && s.extent.isValid()
            && !s.extent.isEmpty()) {
            if (s.viewExtent.width() != -1 && s.viewExtent.height() != -1) {
                x = s.viewExtent.width() / s.extent.width();
                y = s.viewExtent.height() / s.extent.height();
            }
        } else if (s.mode != MM_TEXT && s.mode != MM_ANISOTROPIC && s.mode != MM_ISOTROPIC)
            throw Error::Unsupported;
        QTransform t;
        t.scale(sx, sy);
        t.translate(-frame.left() + s.viewport.x(), -frame.top() + s.viewport.y());
        t.scale(x, y);
        t.translate(-s.origin.x(), -s.origin.y());
        t = s.world * t;
        if (!t.isInvertible())
            throw Error::Unsupported;
        for (double v : { t.m11(), t.m12(), t.m21(), t.m22(), t.dx(), t.dy() })
            if (!qIsFinite(v) || qAbs(v) > 1e7)
                throw Error::TooLarge;
        return t;
    }
    void setup(const QRectF &rect, QSizeF pixels)
    {
        if (!rect.isValid() || !pixels.isValid() || pixels.width() > 32768
            || pixels.height() > 32768)
            throw Error::TooLarge;
        frame = rect;
        out.size = pixels.toSize().expandedTo(QSize(1, 1));
        if (!validSize(out.size))
            throw Error::TooLarge;
    }
    void save()
    {
        if (stack.size() >= 128)
            throw Error::TooLarge;
        stack.append(s);
    }
    void restore(int index)
    {
        const auto k = index < 0 ? stack.size() + index : index - 1;
        if (k < 0 || k >= stack.size())
            throw Error::Invalid;
        s = stack.at(k);
        stack.resize(k);
    }
    void emitPath(QPainterPath p, bool fill = true, bool stroke = true)
    {
        if (building) {
            path.addPath(p);
            return;
        }
        p.setFillRule(s.fill);
        if (!p.isEmpty()
            && !out.add(std::move(p), stroke ? s.pen : QPen(Qt::NoPen),
                        fill ? s.brush : QBrush(Qt::NoBrush), transform()))
            throw Error::TooLarge;
    }
    void line(QPointF end)
    {
        if (building) {
            if (path.isEmpty())
                path.moveTo(s.current);
            path.lineTo(end);
        } else {
            QPainterPath p(s.current);
            p.lineTo(end);
            emitPath(p, false);
        }
        s.current = end;
    }
    void shape(QPointF a, QPointF b, int kind, QPointF corner = {})
    {
        QPainterPath p;
        const auto rect = QRectF(a, b).normalized();
        if (kind == EMR_ELLIPSE)
            p.addEllipse(rect);
        else if (kind == EMR_ROUNDRECT)
            p.addRoundedRect(rect, corner.x() / 2, corner.y() / 2);
        else
            p.addRect(rect);
        emitPath(p);
    }
    void poly(Record r, int offset, int count, bool shortPoints, bool closed, bool cubic,
              bool append)
    {
        if (count <= 0 || count > 500000)
            throw Error::Invalid;
        const int stride = shortPoints ? 4 : 8;
        r.require(offset, stride * count);
        QPainterPath p;
        const auto first = append ? s.current : r.point(offset, shortPoints);
        p.moveTo(first);
        int i = append ? 0 : 1;
        if (cubic && (count - i) % 3)
            throw Error::Invalid;
        for (; i < count; i += cubic ? 3 : 1) {
            const int pos = offset + i * stride;
            if (cubic)
                p.cubicTo(r.point(pos, shortPoints), r.point(pos + stride, shortPoints),
                          r.point(pos + 2 * stride, shortPoints));
            else
                p.lineTo(r.point(pos, shortPoints));
        }
        if (append)
            s.current = p.currentPosition();
        if (closed)
            p.closeSubpath();
        if (append && building && !path.isEmpty())
            path.connectPath(p);
        else
            emitPath(p, closed);
    }
    void select(quint32 index)
    {
        if (index & 0x80000000u) {
            const auto obj = index & 0x7fffffffu;
            static const int levels[] = { 255, 192, 128, 64, 0 };
            if (obj <= BLACK_BRUSH)
                s.brush = QBrush(QColor(levels[obj], levels[obj], levels[obj]));
            else if (obj == NULL_BRUSH)
                s.brush = Qt::NoBrush;
            else if (obj == NULL_PEN)
                s.pen = Qt::NoPen;
            else if (obj == BLACK_PEN || obj == WHITE_PEN)
                s.pen = QPen(obj == BLACK_PEN ? Qt::black : Qt::white);
            else if (obj >= OEM_FIXED_FONT && obj <= DEFAULT_GUI_FONT)
                s.font = QFont();
            else
                throw Error::Unsupported;
            return;
        }
        const auto it = objects.constFind(index);
        if (it == objects.cend())
            throw Error::Invalid;
        if (it->type == Object::Pen)
            s.pen = it->pen;
        if (it->type == Object::Brush)
            s.brush = it->brush;
        if (it->type == Object::Font)
            s.font = it->font;
    }
    Object font(Record r, bool wide)
    {
        const auto i = wide ? 20 : 10;
        const auto h = qAbs(qint64(wide ? r.s32(0) : r.s16(0)));
        if (h > 4096 || (wide ? r.s32(8) : r.s16(4)) != 0)
            throw Error::Unsupported;
        const auto weight = wide ? r.s32(16) : r.s16(8);
        const auto face = r.slice(i + 8, wide ? 64 : 32);
        Object o(Object::Font);
        const auto name =
            wide ? QString::fromUtf16(reinterpret_cast<const char16_t *>(face.data.data()), 32)
                 : QString::fromLatin1(face.data);
        o.font.setFamily(name.section(QChar::Null, 0, 0));
        if (h)
            o.font.setPixelSize(int(h));
        o.font.setBold(weight >= 600);
        o.font.setItalic((r.u16(i) & 255) != 0);
        return o;
    }
    void text(QPointF anchor, const QString &value)
    {
        if (value.size() > 32768)
            throw Error::TooLarge;
        if (s.align & TA_UPDATECP)
            anchor = s.current;
        const QFontMetricsF fm(s.font);
        const auto width = fm.horizontalAdvance(value);
        if ((s.align & TA_CENTER) == TA_CENTER)
            anchor.rx() -= width / 2;
        else if (s.align & TA_RIGHT)
            anchor.rx() -= width;
        if ((s.align & TA_BASELINE) != TA_BASELINE)
            anchor.ry() += (s.align & TA_BOTTOM) ? -fm.descent() : fm.ascent();
        QPainterPath p;
        p.addText(anchor, s.font, value);
        if (!out.add(std::move(p), Qt::NoPen, s.textColor, transform()))
            throw Error::TooLarge;
        if (s.align & TA_UPDATECP)
            s.current.rx() += width;
    }
    void emfRecord(int type, Record r)
    {
        switch (type) {
        case EMR_SETMAPMODE:
            s.mode = r.s32(8);
            break;
        case EMR_SETWINDOWORGEX:
            s.origin = r.point(8);
            break;
        case EMR_SETWINDOWEXTEX:
            s.extent = QSizeF(r.s32(8), r.s32(12));
            break;
        case EMR_SETVIEWPORTORGEX:
            s.viewport = r.point(8);
            break;
        case EMR_SETVIEWPORTEXTEX:
            s.viewExtent = QSizeF(r.s32(8), r.s32(12));
            break;
        case EMR_SETWORLDTRANSFORM:
        case EMR_MODIFYWORLDTRANSFORM: {
            QTransform t(r.scalar(8), r.scalar(12), r.scalar(16), r.scalar(20), r.scalar(24),
                         r.scalar(28));
            const auto mode = type == EMR_SETWORLDTRANSFORM ? 4 : r.s32(32);
            if (mode == 1)
                s.world.reset();
            else if (mode == 2)
                s.world = t * s.world;
            else if (mode == 3)
                s.world *= t;
            else if (mode == 4)
                s.world = t;
            else
                throw Error::Invalid;
            break;
        }
        case EMR_SETBKMODE:
        case EMR_SETBKCOLOR:
        case EMR_SETSTRETCHBLTMODE:
        case EMR_SETBRUSHORGEX:
        case EMR_SETMITERLIMIT:
        case EMR_SETICMMODE:
            break;
        case EMR_SETROP2:
            if (r.s32(8) != R2_COPYPEN)
                throw Error::Unsupported;
            break;
        case EMR_SETPOLYFILLMODE:
            s.fill = r.s32(8) == WINDING ? Qt::WindingFill : Qt::OddEvenFill;
            break;
        case EMR_SAVEDC:
            save();
            break;
        case EMR_RESTOREDC:
            restore(r.s32(8));
            break;
        case EMR_SELECTOBJECT:
            select(r.u32(8));
            break;
        case EMR_DELETEOBJECT:
            objects.remove(r.u32(8));
            break;
        case EMR_CREATEBRUSHINDIRECT: {
            Object o(Object::Brush);
            o.brush = makeBrush(r.s32(12), r.color(16));
            objects.insert(r.u32(8), o);
            break;
        }
        case EMR_CREATEPEN:
        case EMR_EXTCREATEPEN: {
            const int i = type == EMR_CREATEPEN ? 12 : 28;
            Object o(Object::Pen);
            o.pen = makePen(r.s32(i), r.s32(i + 4), r.color(i + 12));
            objects.insert(r.u32(8), o);
            break;
        }
        case EMR_EXTCREATEFONTINDIRECTW:
            objects.insert(r.u32(8), font(r.slice(12, 92), true));
            break;
        case EMR_SETTEXTCOLOR:
            s.textColor = r.color(8);
            break;
        case EMR_SETTEXTALIGN:
            s.align = r.s32(8);
            break;
        case EMR_EXTTEXTOUTW:
        case EMR_EXTTEXTOUTA: {
            const bool wide = type == EMR_EXTTEXTOUTW;
            const int n = r.s32(44), off = r.s32(48);
            if (n < 0 || n > 32768 || off < 76 || (wide && off % 2)
                || (r.u32(52) & ETO_GLYPH_INDEX))
                throw Error::Unsupported;
            const auto bytes = r.slice(off, n * (wide ? 2 : 1)).data;
            text(r.point(36),
                 wide ? QString::fromUtf16(reinterpret_cast<const char16_t *>(bytes.data()), n)
                      : QString::fromLocal8Bit(bytes));
            break;
        }
        case EMR_MOVETOEX:
            s.current = r.point(8);
            if (building)
                path.moveTo(s.current);
            break;
        case EMR_LINETO:
            line(r.point(8));
            break;
        case EMR_RECTANGLE:
        case EMR_ELLIPSE:
        case EMR_ROUNDRECT:
            shape(r.point(8), r.point(16), type, type == EMR_ROUNDRECT ? r.point(24) : QPointF());
            break;
        case EMR_POLYLINE:
        case EMR_POLYGON:
        case EMR_POLYBEZIER:
        case EMR_POLYLINETO:
        case EMR_POLYBEZIERTO:
        case EMR_POLYLINE16:
        case EMR_POLYGON16:
        case EMR_POLYBEZIER16:
        case EMR_POLYLINETO16:
        case EMR_POLYBEZIERTO16: {
            const bool shortPoints = type >= EMR_POLYBEZIER16;
            const auto k = shortPoints ? type - EMR_POLYBEZIER16 + EMR_POLYBEZIER : type;
            poly(r, 28, r.s32(24), shortPoints, k == EMR_POLYGON,
                 k == EMR_POLYBEZIER || k == EMR_POLYBEZIERTO,
                 k == EMR_POLYLINETO || k == EMR_POLYBEZIERTO);
            break;
        }
        case EMR_BEGINPATH:
            path.clear();
            building = true;
            break;
        case EMR_ABORTPATH:
            path.clear();
            building = false;
            break;
        case EMR_ENDPATH:
            building = false;
            break;
        case EMR_CLOSEFIGURE:
            path.closeSubpath();
            break;
        case EMR_FILLPATH:
        case EMR_STROKEANDFILLPATH:
        case EMR_STROKEPATH:
            if (building)
                throw Error::Invalid;
            emitPath(path, type != EMR_STROKEPATH, type != EMR_FILLPATH);
            path = QPainterPath{};
            break;
        default:
            throw Error::Unsupported;
        }
    }

    void wmfRecord(int type, Record r)
    {
        auto xy = [&](int i) { return QPointF(r.s16(i + 2), r.s16(i)); };
        auto insert = [&](const Object &o) {
            quint32 index = 0;
            while (objects.contains(index))
                ++index;
            if (index >= 4096)
                throw Error::TooLarge;
            objects.insert(index, o);
        };
        switch (type) {
        case META_SETMAPMODE:
            s.mode = r.u16(6);
            break;
        case META_SETWINDOWORG:
            s.origin = xy(6);
            break;
        case META_SETWINDOWEXT: {
            const auto extent = xy(6);
            s.extent = QSizeF(extent.x(), extent.y());
            if (!frame.isValid()) {
                setup(QRectF(0, 0, qAbs(extent.x()), qAbs(extent.y())),
                      QSizeF(qAbs(extent.x()), qAbs(extent.y())));
                s.viewExtent = frame.size();
            }
            break;
        }
        case META_SETVIEWPORTORG:
            s.viewport = xy(6);
            break;
        case META_SETVIEWPORTEXT:
            s.viewExtent = QSizeF(r.s16(8), r.s16(6));
            break;
        case META_SETBKMODE:
        case META_SETBKCOLOR:
        case META_SETSTRETCHBLTMODE:
            break;
        case META_SETROP2:
            if (r.s16(6) != R2_COPYPEN)
                throw Error::Unsupported;
            break;
        case META_SETPOLYFILLMODE:
            s.fill = r.s16(6) == WINDING ? Qt::WindingFill : Qt::OddEvenFill;
            break;
        case META_SAVEDC:
            save();
            break;
        case META_RESTOREDC:
            restore(r.s16(6));
            break;
        case META_SELECTOBJECT: {
            auto idx = r.u16(6);
            select((idx & 0x8000) ? (0x80000000u | (idx & 0x7fff)) : idx);
            break;
        }
        case META_DELETEOBJECT:
            objects.remove(r.u16(6));
            break;
        case META_CREATEBRUSHINDIRECT: {
            Object o(Object::Brush);
            o.brush = makeBrush(r.u16(6), r.color(8));
            insert(o);
            break;
        }
        case META_CREATEPENINDIRECT: {
            Object o(Object::Pen);
            o.pen = makePen(r.u16(6), r.s16(8), r.color(12));
            insert(o);
            break;
        }
        case META_CREATEFONTINDIRECT:
            insert(font(r.slice(6, 50), false));
            break;
        case META_SETTEXTCOLOR:
            s.textColor = r.color(6);
            break;
        case META_SETTEXTALIGN:
            s.align = r.s16(6);
            break;
        case META_TEXTOUT: {
            const int n = r.u16(6);
            text(xy(8 + n + n % 2), QString::fromLocal8Bit(r.slice(8, n).data));
            break;
        }
        case META_EXTTEXTOUT: {
            const int n = r.u16(10), flags = r.u16(12);
            if (flags & ETO_GLYPH_INDEX)
                throw Error::Unsupported;
            text(xy(6), QString::fromLocal8Bit(r.slice((flags & 6) ? 22 : 14, n).data));
            break;
        }
        case META_MOVETO:
            s.current = xy(6);
            break;
        case META_LINETO:
            line(xy(6));
            break;
        case META_ELLIPSE:
        case META_RECTANGLE:
            shape(xy(10), xy(6), type == META_ELLIPSE ? EMR_ELLIPSE : EMR_RECTANGLE);
            break;
        case META_ROUNDRECT:
            shape(xy(14), xy(10), EMR_ROUNDRECT, xy(6));
            break;
        case META_POLYGON:
        case META_POLYLINE:
            poly(r, 8, r.u16(6), true, type == META_POLYGON, false, false);
            break;
        default:
            throw Error::Unsupported;
        }
    }

public:
    explicit Reader(Drawing &drawing)
        : out(drawing)
    {
    }
    void readEmf(Record file)
    {
        const auto header = file.u32(4);
        if (file.u32(0) != EMR_HEADER || header < 88 || header % 4
            || file.u32(40) != ENHMETA_SIGNATURE || file.u32(48) != file.size() || file.u32(52) < 2)
            throw Error::Invalid;
        const QRectF bounds(file.point(8), file.point(16)), paper(file.point(24), file.point(32));
        const auto device = file.point(72), millimeters = file.point(80);
        if (paper.isValid() && device.x() > 0 && device.y() > 0 && millimeters.x() > 0
            && millimeters.y() > 0) {
            const double px = device.x() / millimeters.x() / 100,
                         py = device.y() / millimeters.y() / 100;
            setup(QRectF(paper.x() * px, paper.y() * py, paper.width() * px, paper.height() * py),
                  paper.size() * (96.0 / 2540));
        } else
            setup(bounds, bounds.size());
        for (qint64 pos = header; pos < file.size();) {
            if (++steps > 100000)
                throw Error::TooLarge;
            const auto type = file.u32(int(pos)), length = file.u32(int(pos) + 4);
            if (length < 8 || length % 4)
                throw Error::Invalid;
            const auto record = file.slice(pos, length);
            pos += length;
            if (type == EMR_EOF) {
                if (length < 20 || pos != file.size() || steps + 1 != int(file.u32(52)) || building)
                    throw Error::Invalid;
                return;
            }
            emfRecord(int(type), record);
        }
        throw Error::Invalid;
    }
    void readWmf(Record file)
    {
        if (file.u32(0) == 0x9ac6cdd7u) {
            quint16 checksum = 0;
            for (int j = 0; j < 20; j += 2)
                checksum ^= file.u16(j);
            if (checksum != file.u16(20) || !file.u16(14))
                throw Error::Invalid;
            const QRectF box(file.point(6, true), file.point(10, true));
            setup(QRectF(QPointF(), box.size()), box.size() * (96.0 / file.u16(14)));
            s.origin = box.topLeft();
            s.mode = MM_ANISOTROPIC;
            s.extent = box.size();
            s.viewExtent = box.size();
            file = file.slice(22, file.size() - 22);
        }
        if ((file.u16(0) != 1 && file.u16(0) != 2) || file.u16(2) != 9
            || (file.u16(4) != 0x300 && file.u16(4) != 0x100)
            || qint64(file.u32(6)) * 2 != file.size())
            throw Error::Invalid;
        for (qint64 pos = 18; pos < file.size();) {
            if (++steps > 100000)
                throw Error::TooLarge;
            const auto length = qint64(file.u32(int(pos))) * 2;
            if (length < 6)
                throw Error::Invalid;
            const auto record = file.slice(pos, length);
            const auto type = record.u16(4);
            pos += length;
            if (type == 0) {
                if (pos != file.size() || length != 6 || !frame.isValid())
                    throw Error::Invalid;
                return;
            }
            wmfRecord(type, record);
        }
        throw Error::Invalid;
    }
};
} // namespace

Error meta(QByteArrayView bytes, bool enhanced, Drawing &out)
{
    try {
        Reader reader(out);
        if (enhanced)
            reader.readEmf({ bytes });
        else
            reader.readWmf({ bytes });
        return out.shapes.isEmpty() ? Error::Invalid : Error::None;
    } catch (Error error) {
        return error;
    }
}
} // namespace vectorTool
