// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Drawing.h"

#include <QRegularExpression>
#include <QXmlStreamReader>
#include <cmath>

using namespace Qt::StringLiterals;

namespace vectorTool {
namespace {

bool externalCss(QStringView text)
{
    // Only local paint-server references are needed. Forbid escape sequences
    // and comments that could split URL tokens in style declarations.
    static const QRegularExpression url(uR"(url\s*\(\s*(?!\s*#[\w.:-]+\s*\)))"_s,
                                        QRegularExpression::CaseInsensitiveOption);
    return text.contains(u'@') || text.contains(u'\\') || text.contains(u"/*")
           || url.matchView(text).hasMatch();
}

double pixels(QStringView length)
{
    static const QRegularExpression exact(
        uR"(^\s*((?:\d+(?:\.\d*)?|\.\d+)(?:[eE][-+]?\d+)?)\s*(px|pt|mm|cm|in|pc|Q)?\s*$)"_s);
    const auto match = exact.matchView(length);
    if (!match.hasMatch())
        return -1;
    const auto unit = match.capturedView(2);
    const double scale = unit == u"pt"   ? 96.0 / 72
                         : unit == u"pc" ? 16.0
                         : unit == u"mm" ? 96.0 / 25.4
                         : unit == u"cm" ? 96.0 / 2.54
                         : unit == u"in" ? 96.0
                         : unit == u"Q"  ? 96.0 / 101.6
                                         : 1.0;
    return match.capturedView(1).toDouble() * scale;
}
} // namespace

Error svg(const QByteArray &bytes, Drawing &out)
{
    QXmlStreamReader xml(bytes);
    xml.setEntityExpansionLimit(512);
    int depth = 0, nodes = 0, uses = 0;
    bool root = false, drawable = false, style = false;
    QString css;
    double width = -1, height = -1;
    while (!xml.atEnd()) {
        const auto tok = xml.readNext();
        if (tok == QXmlStreamReader::DTD || tok == QXmlStreamReader::EntityReference
            || tok == QXmlStreamReader::ProcessingInstruction)
            return Error::Unsupported;
        if (tok == QXmlStreamReader::EndElement) {
            --depth;
            if (style) {
                if (externalCss(css))
                    return Error::Unsupported;
                style = false;
                css.clear();
            }
        } else if (tok == QXmlStreamReader::Characters && style) {
            css += xml.text();
            if (css.size() > 524288)
                return Error::TooLarge;
        } else if (tok == QXmlStreamReader::StartElement) {
            if (++depth > 96 || ++nodes > 100000 || xml.attributes().size() > 256)
                return Error::TooLarge;
            const auto tag = xml.name();
            if (!root) {
                if (tag != u"svg"
                    || (!xml.namespaceUri().isEmpty()
                        && xml.namespaceUri() != u"http://www.w3.org/2000/svg"))
                    return Error::Invalid;
                root = true;
                width = pixels(xml.attributes().value(u"width"));
                height = pixels(xml.attributes().value(u"height"));
                if (width > 32768 || height > 32768 || width == 0 || height == 0)
                    return Error::TooLarge;
            }
            if (style || tag == u"script" || tag == u"image" || tag == u"feImage"
                || tag == u"foreignObject" || tag == u"audio" || tag == u"video" || tag == u"set"
                || tag.startsWith(u"animate") || tag == u"animation" || tag == u"discard")
                return Error::Unsupported;
            if (tag == u"use" && ++uses > 8192)
                return Error::TooLarge;
            style = tag == u"style";
            drawable |= tag == u"path" || tag == u"text" || tag == u"rect" || tag == u"circle"
                        || tag == u"ellipse" || tag == u"line" || tag == u"polygon"
                        || tag == u"polyline" || tag == u"use";
            for (const auto &attr : xml.attributes()) {
                const auto name = attr.name();
                const auto value = attr.value().trimmed();
                if (name.startsWith(u"on", Qt::CaseInsensitive) || name == u"base" || name == u"src"
                    || (name == u"href" && !value.startsWith(u'#'))
                    || (name == u"style" && externalCss(value))
                    || (value.contains(u"url", Qt::CaseInsensitive) && externalCss(value)))
                    return Error::Unsupported;
            }
        }
    }
    if (xml.hasError() || !root || !drawable)
        return Error::Invalid;
    auto renderer = std::make_unique<QSvgRenderer>();
    renderer->setOptions(QtSvg::DisableAnimations);
    renderer->setAnimationEnabled(false);
    if (!renderer->load(bytes) || !renderer->isValid())
        return Error::Invalid;
    auto size = renderer->defaultSize();
    if (width > 0)
        size.setWidth(qMax(1, qRound(width)));
    if (height > 0)
        size.setHeight(qMax(1, qRound(height)));
    if (!validSize(size))
        return Error::TooLarge;
    out.size = size;
    out.svg = std::move(renderer);
    return Error::None;
}
} // namespace vectorTool
