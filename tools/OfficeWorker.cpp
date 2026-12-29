// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
// One preflighted document per process. The controller supplies private, local
// staging paths and may terminate this worker on cancellation or timeout.
#define NOMINMAX
#include <windows.h>

#include <tlhelp32.h>
#include <wrl/client.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;

enum ExitCode { Invalid = 2, Protected = 3, Unavailable = 4, Failed = 5, Unsupported = 6 };
struct Failure {
    ExitCode code;
    const wchar_t *step;
    HRESULT hr;
};

void check(HRESULT hr, const wchar_t *step, ExitCode code = Failed)
{
    if (FAILED(hr)) {
        if (hr == HRESULT_FROM_WIN32(ERROR_INVALID_PASSWORD) || hr == STG_E_ACCESSDENIED
            || hr == HRESULT(0x800a1520)) // Word: incorrect document password
            code = Protected;
        throw Failure{ code, step, hr };
    }
}

struct Office {
    const wchar_t *exe;
    const wchar_t *clsid;
    const wchar_t *collection;
};

constexpr Office word{ L"WINWORD.EXE", L"{000209FF-0000-0000-C000-000000000046}", L"Documents" };
constexpr Office excel{ L"EXCEL.EXE", L"{00024500-0000-0000-C000-000000000046}", L"Workbooks" };
constexpr Office powerpoint{ L"POWERPNT.EXE", L"{91493441-5A91-11CF-8700-00AA0060263B}",
                             L"Presentations" };

struct Format {
    const wchar_t *ext;
    const Office *app;
    int saveAs;
};

const Format &format(const fs::path &path)
{
    // WdSaveFormat, XlFileFormat and PpSaveAsFileType, respectively.
    static constexpr Format formats[] = {
        { L".docx", &word, 12 },       { L".doc", &word, 0 },       { L".rtf", &word, 6 },
        { L".odt", &word, 23 },        { L".txt", &word, 7 },       { L".xlsx", &excel, 51 },
        { L".xls", &excel, 56 },       { L".ods", &excel, 60 },     { L".csv", &excel, 62 },
        { L".pptx", &powerpoint, 24 }, { L".ppt", &powerpoint, 1 }, { L".odp", &powerpoint, 35 },
        { L".pdf", nullptr, 32 }
    };
    const auto ext = path.extension();
    for (const auto &f : formats)
        if (_wcsicmp(f.ext, ext.c_str()) == 0)
            return f;
    throw Failure{ Unsupported, L"extension", E_INVALIDARG };
}

// nullptr is an omitted argument. Invoke borrows each argument for one call.
struct Value : VARIANT {
    Value()
    {
        VariantInit(this);
    }
    Value(std::nullptr_t)
        : Value()
    {
        vt = VT_ERROR;
        scode = DISP_E_PARAMNOTFOUND;
    }
    Value(bool value)
        : Value()
    {
        vt = VT_BOOL;
        boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
    }
    Value(int value)
        : Value()
    {
        vt = VT_I4;
        lVal = value;
    }
    Value(const wchar_t *value)
        : Value()
    {
        vt = VT_BSTR;
        bstrVal = SysAllocString(value);
        if (!bstrVal)
            throw std::bad_alloc();
    }
    explicit Value(SAFEARRAY *array)
        : Value()
    {
        if (!array)
            throw std::bad_alloc();
        vt = VT_ARRAY | VT_VARIANT;
        parray = array;
    }
    Value(Value &&other) noexcept
        : VARIANT(other)
    {
        VariantInit(&other);
    }
    ~Value()
    {
        VariantClear(this);
    }

    long number()
    {
        Value result;
        check(VariantChangeType(&result, this, 0, VT_I4), L"number");
        return result.lVal;
    }
};

class Dispatch {
public:
    ComPtr<IDispatch> ptr;

    Value invoke(const wchar_t *name, WORD flags, std::initializer_list<Value> args = {}) const
    {
        DISPID id = DISPID_UNKNOWN;
        auto member = const_cast<wchar_t *>(name);
        check(ptr->GetIDsOfNames(IID_NULL, &member, 1, LOCALE_USER_DEFAULT, &id), name);
        std::vector<VARIANT> reversed(args.begin(), args.end());
        std::reverse(reversed.begin(), reversed.end());
        DISPID put = DISPID_PROPERTYPUT;
        DISPPARAMS params{ reversed.data(), nullptr, UINT(args.size()), 0 };
        if (flags == DISPATCH_PROPERTYPUT) {
            params.rgdispidNamedArgs = &put;
            params.cNamedArgs = 1;
        }
        Value result;
        EXCEPINFO info{};
        UINT argIndex = UINT_MAX;
        auto hr = ptr->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &params, &result, &info,
                              &argIndex);
        if (hr == DISP_E_TYPEMISMATCH && argIndex < args.size())
            std::wcout << name << L" argument " << (args.size() - argIndex) << std::endl;
        if (hr == DISP_E_EXCEPTION) {
            if (info.pfnDeferredFillIn)
                info.pfnDeferredFillIn(&info);
            if (FAILED(info.scode))
                hr = info.scode;
        }
        SysFreeString(info.bstrSource);
        SysFreeString(info.bstrDescription);
        SysFreeString(info.bstrHelpFile);
        check(hr, name);
        return result;
    }

    Dispatch object(const wchar_t *name, std::initializer_list<Value> args = {},
                    WORD flags = DISPATCH_PROPERTYGET) const
    {
        auto result = invoke(name, flags, args);
        if (result.vt != VT_DISPATCH || !result.pdispVal)
            throw Failure{ Failed, name, E_NOINTERFACE };
        return Dispatch{ result.pdispVal };
    }

    long number(const wchar_t *name) const
    {
        return invoke(name, DISPATCH_PROPERTYGET).number();
    }
    template <class T> void set(const wchar_t *name, T value) const
    {
        invoke(name, DISPATCH_PROPERTYPUT, { value });
    }
    void call(const wchar_t *name, std::initializer_list<Value> args = {}) const
    {
        invoke(name, DISPATCH_METHOD, args);
    }
};

// Never attach to an interactive Office session, including PowerPoint's
// single-instance server. Ambiguous process identity means no local engine.
DWORD launcherPid()
{
    using Service =
        std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, decltype(&CloseServiceHandle)>;
    Service manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT), CloseServiceHandle);
    if (!manager)
        return 0;
    Service launcher(OpenServiceW(manager.get(), L"DcomLaunch", SERVICE_QUERY_STATUS),
                     CloseServiceHandle);
    SERVICE_STATUS_PROCESS status{};
    DWORD bytes = 0;
    if (!launcher
        || !QueryServiceStatusEx(launcher.get(), SC_STATUS_PROCESS_INFO,
                                 reinterpret_cast<BYTE *>(&status), sizeof(status), &bytes))
        return 0;
    return status.dwProcessId;
}

DWORD officePid(const Office &office, DWORD launcher = 0)
{
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session))
        throw Failure{ Unavailable, L"session", HRESULT_FROM_WIN32(GetLastError()) };
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), CloseHandle);
    if (snapshot.get() == INVALID_HANDLE_VALUE) {
        snapshot.release();
        throw Failure{ Unavailable, L"snapshot", HRESULT_FROM_WIN32(GetLastError()) };
    }
    PROCESSENTRY32W item{};
    item.dwSize = sizeof(item);
    DWORD pid = 0;
    if (!Process32FirstW(snapshot.get(), &item))
        throw Failure{ Unavailable, L"snapshot", HRESULT_FROM_WIN32(GetLastError()) };
    do {
        if (_wcsicmp(item.szExeFile, office.exe) != 0)
            continue;
        DWORD owner = 0;
        if (!ProcessIdToSessionId(item.th32ProcessID, &owner))
            throw Failure{ Unavailable, L"owner", HRESULT_FROM_WIN32(GetLastError()) };
        if (owner == session) {
            if (pid || (launcher && item.th32ParentProcessID != launcher))
                throw Failure{ Unavailable, L"multiple sessions", HRESULT_FROM_WIN32(ERROR_BUSY) };
            pid = item.th32ProcessID;
        }
    } while (Process32NextW(snapshot.get(), &item));
    if (GetLastError() != ERROR_NO_MORE_FILES)
        throw Failure{ Unavailable, L"snapshot", HRESULT_FROM_WIN32(GetLastError()) };
    return pid;
}

class Session {
    const Office &office;
    Handle lock{ nullptr, CloseHandle };
    Handle job{ nullptr, CloseHandle };
    Handle server{ nullptr, CloseHandle };
    bool owned = false;
    int alerts = 0;
    int security = 0;
    bool events = false;

    bool idle() const
    {
        return !app.number(L"Visible") && !app.object(office.collection).number(L"Count")
               && !app.object(L"ProtectedViewWindows").number(L"Count");
    }

public:
    Dispatch app;
    Dispatch doc;

    explicit Session(const Office &o)
        : office(o)
    {
    }
    void start()
    {
        auto name = std::wstring(L"Local\\engineer_office_") + office.exe;
        lock.reset(CreateMutexW(nullptr, FALSE, name.c_str()));
        if (!lock || GetLastError() == ERROR_ALREADY_EXISTS || officePid(office))
            throw Failure{ Unavailable, L"Office busy", HRESULT_FROM_WIN32(ERROR_BUSY) };
        const DWORD launcher = launcherPid();
        if (!launcher)
            throw Failure{ Unavailable, L"COM launcher", E_ACCESSDENIED };
        CLSID id{};
        check(CLSIDFromString(office.clsid, &id), L"CLSID", Unavailable);
        FILETIME before{};
        GetSystemTimeAsFileTime(&before);
        check(CoCreateInstance(id, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&app.ptr)),
              L"CoCreateInstance", Unavailable);
        const DWORD pid = officePid(office, launcher);
        server.reset(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_QUOTA
                                     | PROCESS_TERMINATE | SYNCHRONIZE,
                                 FALSE, pid));
        FILETIME created{}, exit{}, kernel{}, user{};
        if (!server || !GetProcessTimes(server.get(), &created, &exit, &kernel, &user)
            || CompareFileTime(&created, &before) < 0 || !idle()
            || pid != officePid(office, launcher))
            throw Failure{ Unavailable, L"Office ownership", E_ACCESSDENIED };

        // Local COM servers are started by Windows outside the controller's
        // process tree. A private job also handles a hung call or killed worker.
        owned = true;
        job.reset(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job
            || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits,
                                        sizeof(limits))
            || !AssignProcessToJobObject(job.get(), server.get()))
            throw Failure{ Unavailable, L"Office job", HRESULT_FROM_WIN32(GetLastError()) };
        std::wcout << L"PID=" << pid << std::endl;
        alerts = app.number(L"DisplayAlerts");
        security = app.number(L"AutomationSecurity");
        if (&office == &excel) {
            events = app.number(L"EnableEvents") != 0;
            app.set(L"DisplayAlerts", false);
            app.set(L"EnableEvents", false);
        } else {
            app.set(L"DisplayAlerts", &office == &word ? 0 : 1); // wdAlertsNone, ppAlertsNone
        }
        app.set(L"AutomationSecurity", 3); // msoAutomationSecurityForceDisable
    }

    ~Session()
    {
        if (!owned)
            return;
        try {
            if (doc.ptr) {
                if (&office == &word)
                    doc.call(L"Close", { 0 });
                else if (&office == &excel)
                    doc.call(L"Close", { false });
                else {
                    doc.set(L"Saved", -1);
                    doc.call(L"Close");
                }
                doc.ptr.Reset();
            }
            if (!idle()) {
                // The user opened another document while conversion ran.
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
                SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits,
                                        sizeof(limits));
                if (security) {
                    app.set(L"AutomationSecurity", security);
                    if (&office == &excel) {
                        app.set(L"EnableEvents", events);
                        app.set(L"DisplayAlerts", alerts != 0);
                    } else
                        app.set(L"DisplayAlerts", alerts);
                }
                return;
            }
            app.call(L"Quit");
        } catch (...) {
            // The process may already have exited.
        }
        doc.ptr.Reset();
        app.ptr.Reset();
        DWORD index = 0;
        HANDLE process = server.get();
        const auto hr = CoWaitForMultipleHandles(COWAIT_DEFAULT, 4500, 1, &process, &index);
        if (hr != S_OK) {
            job.reset();
            WaitForSingleObject(server.get(), 1500);
        }
    }
};

void convertWord(Session &s, const fs::path &input, const fs::path &output, const Format &from,
                 const Format &to)
{
    const bool text = from.saveAs == 7;
    // Read-only, no recent files, no encoding or conversion dialogs. Explicit
    // UTF-8 is required for a text input without a BOM.
    s.doc =
        s.app.object(L"Documents")
            .object(L"Open",
                    { input.c_str(), false, true, false, L"", L"", false, L"", L"", text ? 5 : 0,
                      text ? Value(65001) : Value(nullptr), false, false, 0, true },
                    DISPATCH_METHOD);
    // Word's ODT importer otherwise serializes a spurious external link to
    // Normal.dotm. Detach it only on the staged document before DOCX export.
    if (from.saveAs == 23 && to.saveAs == 12)
        s.doc.set(L"AttachedTemplate", L"");
    if (!to.app)
        s.doc.call(L"ExportAsFixedFormat", { output.c_str(), 17, false });
    else
        s.doc.call(L"SaveAs2",
                   { output.c_str(), to.saveAs, false, L"", false, L"", false, nullptr, nullptr,
                     nullptr, nullptr, to.saveAs == 7 ? Value(65001) : Value(nullptr) });
}

// Excel normally guesses types (and executes formula cells) for .csv files.
// OpenText honors explicit xlTextFormat for .txt. Count delimiters as an upper
// bound on columns and pass one (column, format) pair per field.
Value textColumns(const fs::path &input)
{
    std::ifstream stream(input, std::ios::binary);
    ULONG fields = 1;
    char c;
    while (fields < 16384 && stream.get(c))
        if (c == ',')
            ++fields;
    if (!stream.is_open() || stream.bad())
        throw Failure{ Failed, L"CSV fields", E_FAIL };
    Value list(SafeArrayCreateVector(VT_VARIANT, 0, fields));
    auto *items = static_cast<VARIANT *>(list.parray->pvData);
    for (ULONG i = 0; i < fields; ++i) {
        auto *pair = SafeArrayCreateVector(VT_VARIANT, 0, 2);
        if (!pair)
            throw std::bad_alloc();
        items[i].vt = VT_ARRAY | VT_VARIANT;
        items[i].parray = pair;
        auto *values = static_cast<VARIANT *>(pair->pvData);
        values[0].vt = values[1].vt = VT_I4;
        values[0].lVal = LONG(i + 1);
        values[1].lVal = 2;
    }
    return list;
}

void convertExcel(Session &s, const fs::path &input, const fs::path &output, const Format &from,
                  const Format &to)
{
    const auto books = s.app.object(L"Workbooks");
    if (from.saveAs == 62) {
        books.call(L"OpenText", { input.c_str(), 65001, 1, 1, 1, false, false, false, true, false,
                                  false, nullptr, textColumns(input) });
        auto book = books.object(L"Item", { input.filename().c_str() });
        const auto path = book.invoke(L"FullName", DISPATCH_PROPERTYGET);
        if (path.vt != VT_BSTR || !path.bstrVal || !fs::equivalent(path.bstrVal, input))
            throw Failure{ Unavailable, L"CSV workbook", E_ACCESSDENIED };
        s.doc = book;
    } else {
        // UpdateLinks=0, ReadOnly=true, no passwords, notifications or MRU entry.
        s.doc = books.object(L"Open",
                             { input.c_str(), 0, true, nullptr, L"", L"", true, nullptr, nullptr,
                               false, false, nullptr, false, false },
                             DISPATCH_METHOD);
    }
    if (!to.app) {
        s.doc.call(L"ExportAsFixedFormat", { 0, output.c_str() });
    } else {
        if (to.saveAs == 62)
            s.doc.object(L"Worksheets").object(L"Item", { 1 }).call(L"Activate");
        s.doc.call(L"SaveAs", { output.c_str(), to.saveAs, nullptr, nullptr, false, false, 1,
                                nullptr, false });
    }
}

void convertPowerPoint(Session &s, const fs::path &input, const fs::path &output, const Format &to)
{
    // msoTrue (read only), msoFalse (untitled), msoFalse (no window).
    s.doc = s.app.object(L"Presentations")
                .object(L"Open", { input.c_str(), -1, 0, 0 }, DISPATCH_METHOD);
    const bool openDocument = _wcsicmp(input.extension().c_str(), L".odp") == 0;
    if (openDocument) {
        // PowerPoint can report a successful ODP open but fail to create a
        // slide's shape collection, then silently export an empty placeholder.
        // Query each slide before saving. An intentionally blank slide has
        // a valid collection with Count == 0 and should still be exported.
        const auto slides = s.doc.object(L"Slides");
        const auto count = slides.number(L"Count");
        if (count <= 0)
            throw Failure{ Unsupported, L"Slides", E_FAIL };
        for (long i = 0; i < count; ++i)
            slides.object(L"Item", { int(i + 1) }, DISPATCH_METHOD)
                .object(L"Shapes")
                .number(L"Count");
    }
    s.doc.call(L"SaveCopyAs", { output.c_str(), to.saveAs });
    if (openDocument && to.app) {
        // The ODP importer can produce a structurally valid PowerPoint file
        // that PowerPoint itself cannot reopen. Verify it in this private
        // instance so the controller can still fall back to LibreOffice.
        const auto count = s.doc.object(L"Slides").number(L"Count");
        s.doc.set(L"Saved", -1);
        s.doc.call(L"Close");
        s.doc.ptr.Reset();
        s.doc = s.app.object(L"Presentations")
                    .object(L"Open", { output.c_str(), -1, 0, 0 }, DISPATCH_METHOD);
        if (s.doc.object(L"Slides").number(L"Count") != count)
            throw Failure{ Unsupported, L"Exported slides", E_FAIL };
    }
}

void convert(fs::path input, fs::path output, bool managed)
{
    input.make_preferred();
    output.make_preferred();
    auto local = [](const fs::path &p) {
        return p.is_absolute() && p.native()[0] != L'\\'
               && p.native().find(L':', 2) == std::wstring::npos;
    };
    if (!local(input) || !local(output) || !fs::is_regular_file(input) || fs::exists(output))
        throw Failure{ Invalid, L"path", E_INVALIDARG };
    const auto &from = format(input);
    const auto &to = format(output);
    if (!from.app || (to.app && to.app != from.app))
        throw Failure{ Unsupported, L"format pair", E_INVALIDARG };

    struct TemporaryCopy {
        fs::path path;
        ~TemporaryCopy()
        {
            if (!path.empty())
                DeleteFileW(path.c_str());
        }
    } csv;
    if (from.app == &excel && from.saveAs == 62) {
        auto text = input;
        text += L".txt";
        if (!CopyFileW(input.c_str(), text.c_str(), TRUE))
            throw Failure{ Failed, L"CSV input", HRESULT_FROM_WIN32(GetLastError()) };
        csv.path = std::move(text);
        input = csv.path;
    }
    Session session(*from.app);
    try {
        session.start();
    } catch (const Failure &failure) {
        throw Failure{ Unavailable, failure.step, failure.hr };
    }
    if (managed) {
        // A closed pipe means the controller canceled while COM was starting.
        // Let the session release its private instance without opening a file.
        char confirmation = 0;
        DWORD size = 0;
        if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), &confirmation, 1, &size, nullptr) || size != 1
            || confirmation != '1')
            return;
    }
    if (from.app == &word)
        convertWord(session, input, output, from, to);
    else if (from.app == &excel)
        convertExcel(session, input, output, from, to);
    else
        convertPowerPoint(session, input, output, to);
    if (!fs::is_regular_file(output) || !fs::file_size(output))
        throw Failure{ Failed, L"output", E_FAIL };
}
} // namespace

int wmain(int argc, wchar_t **argv)
{
    try {
        const bool managed = argc == 4 && wcscmp(argv[3], L"--managed") == 0;
        if (argc != 3 && !managed)
            throw Failure{ Invalid, L"arguments", E_INVALIDARG };
        check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE),
              L"CoInitializeEx", Unavailable);
        struct Cleanup {
            ~Cleanup()
            {
                CoUninitialize();
            }
        } cleanup;
        convert(argv[1], argv[2], managed);
        return 0;
    } catch (const Failure &failure) {
        std::wcout << failure.step << L" HRESULT=0x" << std::hex << DWORD(failure.hr) << std::endl;
        return failure.code;
    } catch (...) {
        std::wcout << L"conversion HRESULT=0x80004005" << std::endl;
        return Failed;
    }
}
