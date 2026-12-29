#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "engines/data/DataEngine.h"
#include "engines/data/RecordFormats.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringConverter>
#include <QTemporaryDir>
#include <QTest>

#include <utility>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;
using S = ConversionState;
using I = ImportIssue;

namespace {
class TrackedFile final : public QFile {
public:
    using QFile::QFile;
    qint64 largestRead = 0;
    qint64 reportedSize = 0;

    qint64 size() const override
    {
        return reportedSize ? reportedSize : QFile::size();
    }

protected:
    qint64 readData(char *data, qint64 length) override
    {
        largestRead = qMax(largestRead, length);
        return QFile::readData(data, length);
    }
};

bool save(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray read(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

ConversionResult convert(const FileSource &source, const QDir &out, F target,
                         ConversionOptions options = {}, bool stopped = false)
{
    ConversionBatch batch{ target, out.path(), { { 1, source } }, { source.path }, options };
    return OutputManager(batch).convert(batch.jobs.first(), std::atomic_bool(stopped));
}
} // namespace

class DataTest final : public QObject {
    Q_OBJECT
private slots:
    void boundedReads()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(u"tiny.csv"_s);
        const auto output = dir.filePath(u"out.json"_s);
        const QByteArray csv("x,y,z\n1,2,3\n");
        QVERIFY(save(path, csv));
        TrackedFile input(path);
        QVERIFY(input.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
        FileSource source;
        source.format = F::Csv;
        QCOMPARE(inspectData(input, source, true, {}), I::None);
        QVERIFY(input.largestRead > 0 && input.largestRead <= csv.size() + 1);
        input.largestRead = 0;
        QCOMPARE(convertData(input, F::Csv, F::Json, output, {}, {}), ConversionError::None);
        QVERIFY(input.largestRead > 0 && input.largestRead <= csv.size() + 1);
        QCOMPARE(QJsonValue::fromJson(read(output)),
                 QJsonValue::fromJson(R"([{"x":"1","y":"2","z":"3"}])"));

        // A truncated or growing file must not be accepted as a valid partial table.
        for (const auto delta : { -1, 1 }) {
            input.reportedSize = csv.size() + delta;
            QCOMPARE(inspectData(input, source, true, {}), I::Unreadable);
            QCOMPARE(convertData(input, F::Csv, F::Json, output, {}, {}),
                     ConversionError::Unreadable);
        }
        input.reportedSize = 32 * 1024 * 1024 + 1;
        input.largestRead = 0;
        QCOMPARE(inspectData(input, source, true, {}), I::TooLarge);
        QCOMPARE(convertData(input, F::Csv, F::Json, output, {}, {}), ConversionError::Unreadable);
        QCOMPARE(input.largestRead, 0);
    }

    void streamedTables()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(u"records.csv"_s);
        // A multi-byte code point and a quoted field span the first read boundary.
        QByteArray csv = "z,a,b\r\n\"";
        csv += QByteArray(65535 - csv.size(), 'x');
        csv += u"中😀\"\"end\r\nnext\",,003\r\n"_s.toUtf8();
        csv += QByteArray("plain,\"tab\tvalue\",\"path\\test\"\r\n").repeated(2700);
        QVERIFY(save(path, csv));
        TrackedFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
        FileSource source;
        source.format = F::Csv;
        QCOMPARE(inspectData(file, source, true, {}), I::None);
        QCOMPARE(source.dataRecords, 2701);
        QVERIFY(file.largestRead <= 65536);
        QJsonValue expected;
        QStringList headers;
        QVERIFY(parseRecords(F::Csv, csv, expected, &headers));
        for (auto format : { F::Json, F::Jsonl, F::Tsv }) {
            const auto out = dir.filePath(u"dest."_s + outputSuffix(format));
            QCOMPARE(convertData(file, F::Csv, format, out, {}, {}), ConversionError::None);
            QByteArray original;
            QVERIFY(writeRecords(format, expected, original, headers));
            QCOMPARE(read(out), original);
            const auto next = inspectSource(out);
            QCOMPARE(next.issue, I::None);
            QCOMPARE(next.source.dataRecords, 2701);
            QVERIFY(next.source.dataOutputs.contains(F::Csv));
            const auto back = convert(next.source, QDir(dir.path()), F::Csv);
            QCOMPARE(back.state, S::Succeeded);
            QJsonValue decoded;
            QVERIFY(parseRecords(F::Csv, read(back.output), decoded));
            QCOMPARE(decoded, expected);
        }
        QVERIFY(file.largestRead <= 65536);
        int checks = 0;
        QCOMPARE(inspectData(file, source, true, [&] { return ++checks >= 4; }), I::Canceled);
        const auto stage = dir.filePath(u"cancel.json"_s);
        QCOMPARE(
            convertData(file, F::Csv, F::Json, stage, {}, [&] { return QFileInfo::exists(stage); }),
            ConversionError::None);
        QVERIFY(!QFileInfo::exists(stage));
    }

    void streamedProgress()
    {
        QTemporaryDir dir;
        const auto csv = dir.filePath(u"records.csv"_s);
        QVERIFY(save(csv, QByteArray("id,value\n") + QByteArray("00123,item\n").repeated(15000)));
        auto path = csv;
        for (auto target : { F::Json, F::Tsv }) {
            const auto inspected = inspectSource(path);
            QCOMPARE(inspected.issue, I::None);
            ConversionBatch batch{ target, dir.path(), { { 1, inspected.source } }, { path }, {} };
            QList<int> events;
            const auto result = OutputManager(batch).convert(
                batch.jobs.first(), std::atomic_bool(false), [&](int p) { events.append(p); });
            QCOMPARE(result.state, S::Succeeded);
            QVERIFY(events.size() > 3);
            int previous = 0;
            for (const int p : std::as_const(events)) {
                QVERIFY(p > previous && p < 100);
                previous = p;
            }
            QCOMPARE(previous, 99);
            // JSON to TSV also scans for columns before conversion and readback.
            if (target == F::Tsv)
                QVERIFY(events.contains(33) && events.contains(66));
            path = result.output;
        }

        QFile input(csv);
        QVERIFY(input.open(QIODevice::ReadOnly));
        const auto stage = dir.filePath(u"cancel.json"_s);
        int last = 0;
        QCOMPARE(convertData(input, F::Csv, F::Json, stage, {}, [&] { return last >= 50; },
                             [&](int p) { last = p; }),
                 ConversionError::None);
        QVERIFY(last >= 50 && last < 99);
        QVERIFY(!QFileInfo::exists(stage));
    }

    void streamedEncoding()
    {
        QTemporaryDir dir;
        const auto csv = dir.filePath(u"big.csv"_s);
        const auto tsv = dir.filePath(u"dest.tsv"_s);
        // The UTF-16 high surrogate falls at the end of a 64 KiB block.
        auto text = u"x,y\n"_s;
        text += QString(32766 - text.size(), u'z');
        text += u"😀,b\n"_s + u"甲,乙\n"_s.repeated(9000);
        QStringEncoder encoder(QStringConverter::Utf16LE, QStringConverter::Flag::WriteBom);
        QVERIFY(save(csv, encoder(text)));
        const auto first = inspectSource(csv);
        QCOMPARE(first.issue, I::None);
        QCOMPARE(first.source.textEncoding, u"UTF-16 LE"_s);
        QCOMPARE(first.source.dataRecords, 9001);
        ConversionOptions options;
        options.encoding = TextEncoding::Utf16BE;
        options.lineEnding = LineEnding::LF;
        QFile input(csv);
        QVERIFY(input.open(QIODevice::ReadOnly));
        QCOMPARE(convertData(input, F::Csv, F::Tsv, tsv, options, {}), ConversionError::None);
        const auto second = inspectSource(tsv);
        QCOMPARE(second.issue, I::None);
        QCOMPARE(second.source.textEncoding, u"UTF-16 BE"_s);
        QCOMPARE(second.source.dataRecords, 9001);
        const auto output = read(tsv);
        QStringDecoder decoder(QStringConverter::Utf16);
        QCOMPARE(QString(decoder(output)), text.replace(u',', u'\t'));
    }

    void streamedJsonAndLimits()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(u"rows.json"_s);
        auto array =
            QByteArray("[\n") + QByteArray("{\"z\":\"a\\\"b,]\",\"n\":null},").repeated(3500);
        QVERIFY(save(path, array + "{\"late\":true}]"));
        auto source = inspectSource(path);
        QCOMPARE(source.issue, I::None);
        QCOMPARE(source.source.dataRecords, 3501);
        auto result = convert(source.source, QDir(dir.path()), F::Csv);
        QCOMPARE(result.state, S::Succeeded);
        QVERIFY(read(result.output).startsWith("n,z,late\r\n\"\",\"a\"\"b,]\",\"\"\r\n"));
        QVERIFY(read(result.output).endsWith("\"\",\"\",true\r\n"));
        for (const auto &tail :
             { QByteArray("]"), QByteArray("{\"x\":1,\"\\u0078\":2}]"), QByteArray("{\"x\":1}]x"),
               QByteArray("{\"x\":\"\\ud800\"}]"), QByteArray("{\"\\udfff\":0}]"),
               QByteArray(64, '[') + "0" + QByteArray(65, ']') }) {
            QVERIFY(save(path, array + tail));
            QCOMPARE(inspectSource(path).issue, I::InvalidData);
        }
        QVERIFY(save(path, array + "{\"k\":[{\"z\":[true]}]}]"));
        source = inspectSource(path);
        QCOMPARE(source.issue, I::None);
        QVERIFY(!source.source.dataOutputs.contains(F::Csv));
        QVERIFY(source.source.dataOutputs.contains(F::Jsonl));
          const auto nested = convert(source.source, QDir(dir.path()), F::Jsonl);
          QCOMPARE(nested.state, S::Succeeded);
          QVERIFY(read(nested.output).endsWith("{\"k\":[{\"z\":[true]}]}\n"));
        QVERIFY(save(path, QByteArray("{\"text\":\"") + QByteArray(70000, 't') + "\"}"));
        source = inspectSource(path);
        QCOMPARE(source.issue, I::None);
        QVERIFY(source.source.dataOutputs.contains(F::Toml));
        const auto table = dir.filePath(u"bad.csv"_s);
        QVERIFY(save(table, "x\n" + QByteArray("1\n").repeated(100001)));
        QCOMPARE(inspectSource(table, Category::Data).issue, I::InvalidData);
        QCOMPARE(inspectSource(table, Category::Document).source.dataOutputs, QList<F>{ F::Csv });
        QVERIFY(save(table, QByteArray("x,x\n") + QByteArray(80000, 'x') + "\xf0\x9f"));
        QCOMPARE(inspectSource(table, Category::Document).issue, I::InvalidText);
    }

    void table()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(u"文件.CsV"_s);
        const auto original =
            u"编号,备注,code\r\n001,\"中文,\"\"ok\"\"\n下一行\",=1+2\r\n002,,B\r\n"_s.toUtf8();
        QVERIFY(save(path, original));
        const auto csv = inspectSource(path, Category::Data);
        QCOMPARE(csv.issue, I::None);
        QCOMPARE(csv.source.dataRecords, 2);
        QVERIFY(!csv.source.dataOutputs.contains(F::Toml));
        const QDir out(dir.path());
        auto tsv = convert(csv.source, out, F::Tsv);
        QCOMPARE(tsv.state, S::Succeeded);
        QVERIFY(read(tsv.output).startsWith(u"编号\t备注\tcode\r\n"_s.toUtf8()));
        const auto json = convert(inspectSource(tsv.output).source, out, F::Json);
        QCOMPARE(json.state, S::Succeeded);
        const auto arr = QJsonValue::fromJson(read(json.output)).toArray();
        QCOMPARE(arr.size(), 2);
        QCOMPARE(arr.first().toObject().value(u"编号"_s).toString(), u"001"_s);
        QCOMPARE(arr.first().toObject().value(u"备注"_s).toString(), u"中文,\"ok\"\n下一行"_s);
        QCOMPARE(arr.first().toObject().value(u"code"_s).toString(), u"=1+2"_s);
        for (auto type : { F::Xml, F::Yaml, F::Jsonl }) {
            auto exported = convert(csv.source, out, type);
            QCOMPARE(exported.state, S::Succeeded);
            const auto parsed = inspectSource(exported.output);
            QCOMPARE(parsed.issue, I::None);
            auto back = convert(parsed.source, out, F::Json);
            QCOMPARE(back.state, S::Succeeded);
            QCOMPARE(QJsonValue::fromJson(read(back.output)).toArray(), arr);
        }
        QVERIFY(save(dir.filePath(u"broken.csv"_s), "a,a\n1,2"));
        QCOMPARE(inspectSource(dir.filePath(u"broken.csv"_s), Category::Data).issue,
                 I::InvalidData);
        const auto office = inspectSource(dir.filePath(u"broken.csv"_s), Category::Document);
        QCOMPARE(office.issue, I::None);
        QCOMPARE(office.source.dataOutputs, QList<F>{ F::Csv });
        QCOMPARE(convert(office.source, out, F::Json).error, ConversionError::UnsupportedTarget);
        QCOMPARE(read(path), original);
    }

    void object()
    {
        QTemporaryDir dir;
        const QDir out(dir.path());
        const auto path = dir.filePath(u"data.JSON"_s);
        QByteArray doc =
            R"({"a":{"id":9223372036854775807,"items":[1,2]},"b":true,"title":"北京"})";
        QVERIFY(save(path, doc));
        auto input = inspectSource(path);
        QCOMPARE(input.issue, I::None);
        QVERIFY(!input.source.dataOutputs.contains(F::Csv));
        QCOMPARE(convert(input.source, out, F::Csv).error, ConversionError::UnsupportedTarget);
        for (auto fmt : { F::Toml, F::Yaml, F::Xml }) {
            auto config = convert(input.source, out, fmt);
            QCOMPARE(config.state, S::Succeeded);
            auto decoded = inspectSource(config.output);
            QCOMPARE(decoded.issue, I::None);
            auto roundTrip = convert(decoded.source, out, F::Json);
            QCOMPARE(roundTrip.state, S::Succeeded);
            QCOMPARE(QJsonValue::fromJson(read(roundTrip.output)), QJsonValue::fromJson(doc));
            QVERIFY(read(roundTrip.output).contains("9223372036854775807"));
        }
        auto line = convert(input.source, out, F::Jsonl);
        QCOMPARE(line.state, S::Succeeded);
        QVERIFY(read(line.output).endsWith('\n'));
        QVERIFY(save(path, R"({"missing":null})"));
        QVERIFY(!inspectSource(path).source.dataOutputs.contains(F::Toml));
        QVERIFY(save(path, R"([false,1,"two",null])"));
        input = inspectSource(path);
        QVERIFY(!input.source.dataOutputs.contains(F::Csv));
        QVERIFY(!input.source.dataOutputs.contains(F::Jsonl));
        QVERIFY(!input.source.dataOutputs.contains(F::Toml));
        QCOMPARE(convert(input.source, out, F::Yaml).state, S::Succeeded);
    }

    void externalInput()
    {
        QTemporaryDir dir;
        const QDir out(dir.path());
        for (const auto &entry : QList<QPair<QString, QByteArray>>{
                 { u"source.yml"_s, "name: 'Ada'\nscore: 10\n" },
                 { u"source.toml"_s, "name = 'Ada'\nscore = 10\n" },
                 { u"source.NDJSON"_s, "{\"name\":\"Ada\",\"score\":10}\n" },
                 { u"source.xml"_s, "<rows><row><name>Ada</name><score>10</score></row></rows>" },
                 { u"source.tsv"_s, "name\tscore\nAda\t10\n" } }) {
            const auto path = dir.filePath(entry.first);
            QVERIFY(save(path, entry.second));
            auto source = inspectSource(path);
            QCOMPARE(source.issue, I::None);
            QVERIFY(source.source.dataOutputs.contains(F::Csv));
            auto output = convert(source.source, out, F::Csv);
            QCOMPARE(output.state, S::Succeeded);
            QCOMPARE(read(output.output), QByteArray("name,score\r\nAda,10\r\n"));
        }
    }

    void text()
    {
        QTemporaryDir dir, dest;
        const QDir out(dest.path());
        for (const auto &name : { u"a.txt"_s, u"a.csv"_s, u"a.tsv"_s }) {
            const auto path = dir.filePath(name);
            const auto src = u"编号\n001\n二\r\n"_s;
            QVERIFY(save(path, src.toUtf8()));
            const auto input = inspectSource(path);
            QCOMPARE(input.issue, I::None);
            const auto fmt = input.source.format;
            auto copy = convert(input.source, out, fmt);
            QCOMPARE(copy.state, S::Copied);
            QCOMPARE(read(copy.output), src.toUtf8());
            for (auto encoding :
                 { TextEncoding::Utf16LE, TextEncoding::Utf16BE, TextEncoding::Utf8Bom }) {
                ConversionOptions force;
                force.encoding = encoding;
                force.lineEnding = LineEnding::CRLF;
                auto recoded = convert(input.source, out, fmt, force);
                QCOMPARE(recoded.state, S::Succeeded);
                QVERIFY(recoded.output != copy.output);
                const auto bytes = read(recoded.output);
                QVERIFY(bytes.startsWith(encoding == TextEncoding::Utf16LE   ? "\xff\xfe"
                                         : encoding == TextEncoding::Utf16BE ? "\xfe\xff"
                                                                             : "\xef\xbb\xbf"));
                auto next = inspectSource(recoded.output);
                QCOMPARE(next.issue, I::None);
                force.encoding = TextEncoding::Utf8;
                force.lineEnding = LineEnding::LF;
                auto back = convert(next.source, out, fmt, force);
                QCOMPARE(back.state, S::Succeeded);
                QCOMPARE(read(back.output), u"编号\n001\n二\n"_s.toUtf8());
            }
            QCOMPARE(read(path), src.toUtf8());
        }
    }

    void invalid()
    {
        QTemporaryDir dir;
        for (const auto &entry : QList<QPair<QString, QByteArray>>{
                 { u"x.json"_s, R"({"a":0,"\u0061":1})" },
                 { u"x.json"_s, "9223372036854775808" },
                 { u"x.json"_s, "[1., 2]" },
                 { u"x.json"_s, QByteArray(110, '[') + "0" + QByteArray(110, ']') },
                 { u"x.jsonl"_s, "{\"a\":1}\n\n{}" },
                 { u"x.ndjson"_s, "true\n" },
                 { u"x.tsv"_s, "a\tb\n1\n" },
                 { u"x.xml"_s, "<!DOCTYPE r [<!ENTITY x 'bad'>]><r>&x;</r>" },
                 { u"x.xml"_s, "<r>start<x/>end</r>" },
                 { u"x.yaml"_s, "test: &a [1]\nb: *a" },
                 { u"x.yml"_s, "a: 1\na: 2" },
                 { u"x.toml"_s, "x=1999-01-01" },
                 { u"x.toml"_s, "x=1\nx=2" } }) {
            const auto path = dir.filePath(entry.first);
            QVERIFY(save(path, entry.second));
            QCOMPARE(inspectSource(path).issue, I::InvalidData);
        }
        auto path = dir.filePath(u"bad.json"_s);
        QVERIFY(save(path, QByteArray::fromHex("fffe41")));
        QCOMPARE(inspectSource(path).issue, I::InvalidText);
        QVERIFY(save(path, QByteArray::fromHex("00ff80")));
        QCOMPARE(inspectSource(path).issue, I::InvalidText);
        QVERIFY(save(path, "{}"));
        const auto input = inspectSource(path);
        QCOMPARE(input.issue, I::None);
        QCOMPARE(convert(input.source, QDir(dir.path()), F::Yaml, {}, true).state, S::Canceled);
        QVERIFY(save(path, "{\"x\":1}"));
        QCOMPARE(convert(input.source, QDir(dir.path()), F::Yaml).error,
                 ConversionError::SourceChanged);
        QVERIFY(!QFileInfo::exists(dir.filePath(u"bad.yaml"_s)));
    }
};

QTEST_GUILESS_MAIN(DataTest)
#include "tst_Data.moc"
