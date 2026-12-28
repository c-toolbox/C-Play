/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "utils/crashhandler.h"
#include "buildinfo.h"
#include "utils/logfilewriter.h"

#include <sgct/log.h>

#include <QCoreApplication>
#include <QString>
#include <QtGlobal>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <csignal>
#include <cwchar>
#include <intrin.h>
#endif

namespace {

// The text of the exception that is being handled, or empty.
std::string currentExceptionText() {
    const std::exception_ptr exception = std::current_exception();
    if (!exception)
        return {};
    try {
        std::rethrow_exception(exception);
    } catch (const std::exception &e) {
        return e.what();
    } catch (...) {
        return "unknown exception";
    }
}

#ifdef _WIN32

constexpr size_t KeptReports = 10;

using MiniDumpWriteDumpFunction = decltype(&MiniDumpWriteDump);
MiniDumpWriteDumpFunction writeDump = nullptr;

// Written by the thread that crashed, read by the report thread. Static, as the heap or the
// stack can be what broke.
struct Crash {
    DWORD threadId = 0;
    EXCEPTION_POINTERS *exception = nullptr;
    char reason[512] = {};
};
Crash crash;
std::atomic_flag crashed;
HANDLE crashEvent = nullptr;
HANDLE reportedEvent = nullptr;

std::filesystem::path reportFolder() {
    std::wstring exe(32768, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
    return std::filesystem::path(exe).parent_path() / "data" / "log";
}

std::string moduleAndOffset(const void *address) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(address), &module))
        return std::format("{}", address);
    char path[MAX_PATH] = {};
    GetModuleFileNameA(module, path, MAX_PATH);
    const std::string_view name(path);
    return std::format("{}+{:#x}", name.substr(name.find_last_of('\\') + 1),
                       static_cast<const char *>(address) - reinterpret_cast<const char *>(module));
}

HANDLE createReport(const std::filesystem::path &folder, const std::wstring &name) {
    return CreateFileW((folder / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

void writeReport() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    const std::wstring name = std::format(L"crash_{:04}-{:02}-{:02}_{:02}-{:02}-{:02}_{}",
        t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, GetCurrentProcessId());
    std::error_code ec;
    std::filesystem::path folder = reportFolder();
    std::filesystem::create_directories(folder, ec);

    HANDLE dump = createReport(folder, name + L".dmp");
    if (dump == INVALID_HANDLE_VALUE) {
        folder = std::filesystem::temp_directory_path(ec);
        dump = createReport(folder, name + L".dmp");
    }
    if (dump != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION info{crash.threadId, crash.exception, FALSE};
        if (writeDump) {
            writeDump(GetCurrentProcess(), GetCurrentProcessId(), dump,
                      static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules
                                                 | MiniDumpWithIndirectlyReferencedMemory),
                      crash.exception ? &info : nullptr, nullptr, nullptr);
        }
        CloseHandle(dump);
    }

    std::string text = std::format("C-Play {} ({} {}) ended unexpectedly", CPLAY_VERSION, BuildInfo::gitBranch(),
                                   BuildInfo::gitSha());
    // With a reason, the address is only the one of the handler in here.
    if (!crash.reason[0] && crash.exception && crash.exception->ExceptionRecord) {
        const EXCEPTION_RECORD &record = *crash.exception->ExceptionRecord;
        text += std::format(": error {:#010x} in {}", record.ExceptionCode, moduleAndOffset(record.ExceptionAddress));
    }
    if (crash.reason[0])
        text += std::format(". {}", crash.reason);
    const HANDLE file = createReport(folder, name + L".txt");
    if (file != INVALID_HANDLE_VALUE) {
        const std::string content = text + "\r\nCommand line: " + QString::fromWCharArray(GetCommandLineW()).toStdString() + "\r\n";
        DWORD written = 0;
        WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
        CloseHandle(file);
    }
    std::fprintf(stderr, "%s\n", text.c_str());
    std::fflush(stderr);
    LogFileWriter::writeOnCrash(text);
}

DWORD WINAPI reportThread(void *) {
    WaitForSingleObject(crashEvent, INFINITE);
    // A second error in here must not keep the program from ending.
#ifdef _MSC_VER
    __try {
        writeReport();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
#else
    writeReport();
#endif
    SetEvent(reportedEvent);
    return 0;
}

// Another thread writes the report, as this one can be out of stack.
void report(EXCEPTION_POINTERS *exception, const char *reason) {
    if (crashed.test_and_set()) {
        // Another thread crashed first: let it finish.
        WaitForSingleObject(reportedEvent, 30000);
        return;
    }
    crash.threadId = GetCurrentThreadId();
    crash.exception = exception;
    if (reason)
        strncpy_s(crash.reason, reason, _TRUNCATE);
    SetEvent(crashEvent);
    WaitForSingleObject(reportedEvent, 30000);
}

LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;

LONG WINAPI onUnhandledException(EXCEPTION_POINTERS *exception) {
    report(exception, nullptr);
    return previousFilter ? previousFilter(exception) : EXCEPTION_CONTINUE_SEARCH;
}

// For errors that do not come as a structured exception: the place is the caller of this.
void reportHere(const char *reason) {
    CONTEXT context{};
    RtlCaptureContext(&context);
    EXCEPTION_RECORD record{};
    record.ExceptionCode = 0x40000015 /* STATUS_FATAL_APP_EXIT */;
    record.ExceptionAddress = _ReturnAddress();
    EXCEPTION_POINTERS pointers{&record, &context};
    report(&pointers, reason);
}

// std::terminate() ends here too, in every thread; its own handler is set per thread.
void onAbort(int) {
    const std::string exception = currentExceptionText();
    reportHere(exception.empty() ? "Aborted, probably by an uncaught exception" : exception.c_str());
}

void onInvalidParameter(const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t) {
    reportHere("Invalid parameter in a C library function");
    TerminateProcess(GetCurrentProcess(), 0xC0000417 /* STATUS_INVALID_CRUNTIME_PARAMETER */);
}

void onPureCall() {
    reportHere("Pure virtual function called");
    std::abort();
}

void removeOldReports() {
    std::error_code ec;
    std::vector<std::filesystem::path> reports;
    for (const auto &entry : std::filesystem::directory_iterator(reportFolder(), ec)) {
        const std::wstring name = entry.path().filename().wstring();
        if (name.starts_with(L"crash_") && name.ends_with(L".dmp"))
            reports.push_back(entry.path());
    }
    if (reports.size() <= KeptReports)
        return;
    std::ranges::sort(reports); // by the date in the name
    for (size_t i = 0; i < reports.size() - KeptReports; ++i) {
        std::filesystem::remove(reports[i], ec);
        std::filesystem::remove(reports[i].replace_extension(".txt"), ec);
    }
}

#endif // _WIN32

QtMessageHandler defaultQtHandler = nullptr;

void onQtMessage(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    if (type == QtDebugMsg || type == QtInfoMsg) {
        if (defaultQtHandler)
            defaultQtHandler(type, context, message);
        return;
    }
    {
        // A QML binding can warn the same thing every frame.
        static std::mutex mutex;
        static QString lastMessage;
        static std::chrono::steady_clock::time_point lastTime{};
        const std::lock_guard<std::mutex> lock(mutex);
        const auto now = std::chrono::steady_clock::now();
        if (message == lastMessage && now - lastTime < std::chrono::seconds(10))
            return;
        lastMessage = message;
        lastTime = now;
    }
    const std::string text = "Qt: " + message.toStdString();
    if (type == QtWarningMsg)
        sgct::Log::Warning(text);
    else
        sgct::Log::Error(text);
}

} // namespace

namespace CrashHandler {

void install() {
#ifdef _WIN32
    if (const HMODULE dbghelp = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
        writeDump = reinterpret_cast<MiniDumpWriteDumpFunction>(GetProcAddress(dbghelp, "MiniDumpWriteDump"));
    crashEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    reportedEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HANDLE thread = CreateThread(nullptr, 0, reportThread, nullptr, 0, nullptr);
    if (!crashEvent || !reportedEvent || !thread)
        return;
    CloseHandle(thread);
    previousFilter = SetUnhandledExceptionFilter(onUnhandledException);
    std::signal(SIGABRT, onAbort);
    _set_invalid_parameter_handler(onInvalidParameter);
    _set_purecall_handler(onPureCall);
    removeOldReports();
#else
    std::set_terminate([] {
        const std::string exception = currentExceptionText();
        const std::string text = "C-Play ended unexpectedly: " + (exception.empty() ? std::string("terminated") : exception);
        std::fprintf(stderr, "%s\n", text.c_str());
        LogFileWriter::writeOnCrash(text);
        std::abort();
    });
#endif
}

void logQtMessages() {
    defaultQtHandler = qInstallMessageHandler(onQtMessage);
}

} // namespace CrashHandler
