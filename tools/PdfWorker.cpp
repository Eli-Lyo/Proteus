// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
// Keep the PDF parser out of the GUI process. Input and output paths are supplied
// by the controller, and outputs must be new files in its private staging directory.
#define NOMINMAX
#include <windows.h>

#include <fpdf_text.h>
#include <fpdfview.h>

#include "pdf/PdfTools.h"

#include <QCoreApplication>
#include <QScopeGuard>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace {

int readPdf(const std::vector<char> &data, const wchar_t *textPath)
{
    const auto doc = FPDF_LoadMemDocument64(data.data(), data.size(), nullptr);
    if (!doc)
        return FPDF_GetLastError() == FPDF_ERR_PASSWORD ? 3 : 1;
    const std::unique_ptr<std::remove_pointer_t<FPDF_DOCUMENT>, decltype(&FPDF_CloseDocument)>
        owner(doc, FPDF_CloseDocument);
    const int count = FPDF_GetPageCount(doc);
    if (count < 1 || count > 10000)
        return 1;
    if (!textPath) {
        std::cout << count;
        return 0;
    }
    if (!(FPDF_GetDocPermissions(doc) & 0x10))
        return 3;

    std::string utf8;
    bool visible = false;
    for (int i = 0; i < count; ++i) {
        const auto page = FPDF_LoadPage(doc, i);
        if (!page)
            return 1;
        const auto text = FPDFText_LoadPage(page);
        const int size = text ? FPDFText_CountChars(text) : -1;
        std::vector<unsigned short> chars;
        int copied = 0;
        if (size > 0 && size <= 2000000) {
            chars.resize(size_t(size) + 1);
            copied = FPDFText_GetText(text, 0, size, chars.data());
        }
        if (text)
            FPDFText_ClosePage(text);
        FPDF_ClosePage(page);
        if (size < 0 || (size && copied <= 0))
            return 1;
        if (!size)
            continue;
        if (copied && chars[copied - 1] == 0)
            --copied;
        if (!copied)
            continue;
        for (int n = 0; n < copied; ++n) {
            if (!chars[n])
                chars[n] = 0xfffd;
            visible |= chars[n] > 32;
        }
        const auto *source = reinterpret_cast<const wchar_t *>(chars.data());
        const int length =
            WideCharToMultiByte(CP_UTF8, 0, source, copied, nullptr, 0, nullptr, nullptr);
        if (length < 1 || utf8.size() + length > 32 * 1024 * 1024)
            return 1;
        if (!utf8.empty())
            utf8 += "\r\n\r\n";
        const auto pos = utf8.size();
        utf8.resize(pos + length);
        if (!WideCharToMultiByte(CP_UTF8, 0, source, copied, utf8.data() + pos, length, nullptr,
                                 nullptr))
            return 1;
    }
    if (!visible)
        return 4;
    const auto file = CreateFileW(textPath, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return 5;
    DWORD written = 0;
    const bool ok = WriteFile(file, utf8.data(), DWORD(utf8.size()), &written, nullptr)
                    && written == utf8.size() && FlushFileBuffers(file);
    CloseHandle(file);
    return ok ? 0 : 5;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 2 && args.size() != 3)
        return 2;
    FPDF_InitLibrary();
    const auto cleanup = qScopeGuard(FPDF_DestroyLibrary);
    if (args.at(1) == QStringLiteral("--job"))
        return args.size() == 3 ? runPdfJob(args.at(2)) : 2;
    std::ifstream file(std::filesystem::path(args.at(1).toStdWString()),
                       std::ios::binary | std::ios::ate);
    const auto bytes = file.tellg();
    if (bytes < 8 || bytes > 256 * 1024 * 1024)
        return 1;
    std::vector<char> data(static_cast<size_t>(bytes));
    if (!file.seekg(0).read(data.data(), bytes))
        return 1;
    return readPdf(data, args.size() == 3 ? args.at(2).toStdWString().c_str() : nullptr);
}
