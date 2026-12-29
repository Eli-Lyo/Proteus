// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
// Studio reads font containers in a separate process without registering them.
#include "../StudioRead.h"
#include "Sfnt.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <cstdio>

using namespace Qt::StringLiterals;
using namespace engineer::fontTool;

namespace {
Font readFont(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isAbsolute() || !info.isFile())
        throw Error::Read;
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly))
        throw Error::Read;
    QByteArray data;
    const auto status = engineer::studio::readFile(input, MaxBytes, data);
    if (status == engineer::studio::ReadStatus::TooLarge)
        throw Error::TooLarge;
    if (status != engineer::studio::ReadStatus::Ok)
        throw Error::Read;
    return decodeFont(data, info.suffix().toLower());
}

void convert(const Font &source, const QString &path)
{
    const QFileInfo dest(path);
    if (!dest.isAbsolute() || dest.exists() || dest.isSymLink())
        throw Error::Write;
    const auto output = encodeFont(source, dest.suffix().toLower());
    if (output.size() > MaxBytes)
        throw Error::TooLarge;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        throw Error::Write;
    auto discard = qScopeGuard([&] { file.remove(); });
    if (file.write(output) != output.size() || !file.flush())
        throw Error::Write;
    file.close();
    if (!source.matches(readFont(path)))
        throw Error::Verify;
    discard.dismiss();
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    const bool probe = args.size() == 3 && args[1] == u"--probe";
    if (!probe && !(args.size() == 5 && args[1] == u"--convert"))
        return int(Error::Unsupported);
    try {
        const auto source = readFont(args[2]);
        if (probe) {
            const auto json =
                QJsonDocument(QJsonObject{ { u"suffix"_s, QFileInfo(args[2]).suffix().toLower() },
                                           { u"outline"_s, source.outline() },
                                           { u"family"_s, source.family() } })
                    .toJson(QJsonDocument::Compact);
            std::fwrite(json.constData(), 1, size_t(json.size()), stdout);
        } else {
            if (source.outline() != args.at(4))
                throw Error::Mismatch;
            convert(source, args.at(3));
            std::puts("verified");
        }
        return 0;
    } catch (Error error) {
        return int(error);
    } catch (const std::bad_alloc &) {
        return int(Error::TooLarge);
    } catch (...) {
        return int(Error::Invalid);
    }
}
