#include "app/Journal.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#include <stdlib.h>
#else
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace e360 {
namespace {

constexpr int kRuns = 6;        // files kept
constexpr int kLines = 5000;    // of one run; a fault that repeats itself must not fill the disk
constexpr int kFrames = 48;     // of a crash
const char kCrash[] = "CRASHED";

std::mutex g_mutex;
QString g_last;
int g_lines = 0;
QtMessageHandler g_before = nullptr;
std::atomic_flag g_crashing;

// The file is written without Qt or the C library's buffers, because after a crash nothing else can be relied on.
#ifdef _WIN32
HANDLE g_file = INVALID_HANDLE_VALUE;
bool isOpen() { return g_file != INVALID_HANDLE_VALUE; }
void put(const char* s, size_t n) {
    DWORD done = 0;
    if (isOpen()) WriteFile(g_file, s, DWORD(n), &done, nullptr);
}
bool openFile(const QString& path) {
    // Others may read it, and tidy it away, while this run goes on.
    g_file = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    return isOpen();
}
void closeFile() {
    if (isOpen()) CloseHandle(g_file);
    g_file = INVALID_HANDLE_VALUE;
}
#else
int g_file = -1;
bool isOpen() { return g_file >= 0; }
void put(const char* s, size_t n) {
    if (isOpen()) [[maybe_unused]] const auto done = ::write(g_file, s, n);
}
bool openFile(const QString& path) {
    g_file = ::open(QFile::encodeName(path).constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    return isOpen();
}
void closeFile() {
    if (isOpen()) ::close(g_file);
    g_file = -1;
}
#endif
void put(const char* s) { put(s, std::strlen(s)); }

// ---- Crashes. Each frame is a file of the program and a place in it, which the symbols of that build turn into a line of code.

void putFrame(const char* file, unsigned long long offset) {
    const char* name = file;
    for (const char* c = file; *c; ++c)
        if (*c == '/' || *c == '\\') name = c + 1;
    char line[320];
    std::snprintf(line, sizeof line, "  %.200s+0x%llx\n", name, offset);
    put(line);
}

void putHead(const char* what, unsigned long long code) {
    char line[160];
    std::snprintf(line, sizeof line, "%s: %.80s 0x%llx\n", kCrash, what, code);
    put(line);
}

#ifdef _WIN32
void putStack(CONTEXT at) {
    for (int i = 0; i < kFrames && at.Rip; ++i) {
        HMODULE module = nullptr;
        char file[MAX_PATH] = "?";
        // The return address may be the first byte of the next function, so look just before it.
        const DWORD64 place = i ? at.Rip - 1 : at.Rip;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(place), &module))
            GetModuleFileNameA(module, file, sizeof file);
        putFrame(file, place - reinterpret_cast<DWORD64>(module));
        DWORD64 base = 0;
        if (PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(at.Rip, &base, nullptr)) {
            void* data = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, at.Rip, f, &at, &data, &frame, nullptr);
        } else {  // a function that keeps nothing on the stack
            if (IsBadReadPtr(reinterpret_cast<void*>(at.Rsp), 8)) return;
            at.Rip = *reinterpret_cast<DWORD64*>(at.Rsp);
            at.Rsp += 8;
        }
    }
}

LONG WINAPI onException(EXCEPTION_POINTERS* e) {
    if (!g_crashing.test_and_set()) {
        putHead("exception", e->ExceptionRecord->ExceptionCode);
        putStack(*e->ContextRecord);
    }
    return EXCEPTION_EXECUTE_HANDLER;  // ends the program
}

void onAbort(int) {
    if (g_crashing.test_and_set()) return;
    putHead("abort", 0);
    CONTEXT here;
    RtlCaptureContext(&here);
    putStack(here);
}

void onBadArgument(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) { std::abort(); }

void catchCrashes() {
    SetUnhandledExceptionFilter(onException);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_invalid_parameter_handler(onBadArgument);
    std::signal(SIGABRT, onAbort);
    ULONG room = 32 * 1024;  // for the handler itself, when the stack is what ran out
    SetThreadStackGuarantee(&room);
}
#else
void onSignal(int signal) {
    if (!g_crashing.test_and_set()) {
        putHead("signal", unsigned(signal));
        void* frames[kFrames];
        const int n = backtrace(frames, kFrames);
        for (int i = 0; i < n; ++i) {
            Dl_info where{};
            if (dladdr(frames[i], &where) && where.dli_fname) putFrame(where.dli_fname, static_cast<unsigned long long>(static_cast<char*>(frames[i]) - static_cast<char*>(where.dli_fbase)));
        }
    }
    std::signal(signal, SIG_DFL);
    std::raise(signal);
}

void catchCrashes() {
    void* warm[1];
    backtrace(warm, 1);  // loads what it needs now, not in the middle of a crash
    static char stack[64 * 1024];
    stack_t other{};
    other.ss_sp = stack;
    other.ss_size = sizeof stack;
    sigaltstack(&other, nullptr);
    struct sigaction how {};
    how.sa_handler = onSignal;
    how.sa_flags = SA_ONSTACK;
    for (int s : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) sigaction(s, &how, nullptr);
}
#endif

void onMessage(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    static const char* const kNames[] = {"debug", "warning", "critical", "fatal", "info"};
    if (type != QtDebugMsg) Journal::note(QString("%1: %2").arg(QLatin1String(kNames[int(type)]), message));
#ifdef _WIN32
    if (type == QtFatalMsg) onAbort(0);  // Qt ends the program in a way that nothing else gets to see
#endif
    if (g_before) g_before(type, context, message);
}

QString readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

}  // namespace

Journal::Journal(QObject* parent) : QObject(parent) {}

Journal::~Journal() {
    if (m_folder.isEmpty()) return;
    note("Closed.");
    qInstallMessageHandler(g_before);
    const std::scoped_lock lock(g_mutex);
    closeFile();
}

QStringList Journal::runs() const { return QDir(m_folder).entryList({"run-*.txt"}, QDir::Files, QDir::Name); }

void Journal::start(const QString& folder, const QString& about) {
    if (!m_folder.isEmpty() || !QDir().mkpath(folder)) return;
    m_folder = folder;
    const QDir dir(folder);
    QStringList names = runs();
    if (!names.isEmpty() && readAll(dir.filePath(names.last())).contains(QString('\n') + kCrash) && readAll(dir.filePath("told.txt")) != names.last())
        m_crashed = names.last();
    while (names.size() >= kRuns) QFile::remove(dir.filePath(names.takeFirst()));
    {
        const std::scoped_lock lock(g_mutex);
        g_lines = 0;
        // The newest run is the one whose name comes last, also after the clock was put back.
        const QString form = "yyyyMMdd-HHmmss-zzz";
        QDateTime now = QDateTime::currentDateTime();
        if (const auto before = names.isEmpty() ? QDateTime() : QDateTime::fromString(names.last().mid(4, form.size()), form); before.isValid() && before >= now)
            now = before.addMSecs(1);
        if (!openFile(dir.filePath(QString("run-%1-%2.txt").arg(now.toString(form)).arg(QCoreApplication::applicationPid())))) return;
    }
    note(about);
    note(QString("%1, %2, Qt %3").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(), QString::fromLatin1(qVersion())));
    g_before = qInstallMessageHandler(onMessage);
    catchCrashes();
    emit changed();
}

void Journal::note(const QString& line) {
    const std::scoped_lock lock(g_mutex);
    if (!isOpen() || g_lines > kLines || line == g_last) return;
    g_last = line;
    const QString end = ++g_lines > kLines ? QString("\n(Too much to write down. The rest is left out.)") : QString();
    const QByteArray text = (QTime::currentTime().toString("HH:mm:ss.zzz ") + line + end + '\n').toUtf8();
    put(text.constData(), size_t(text.size()));
}

void Journal::told() {
    if (m_crashed.isEmpty()) return;
    QSaveFile f(QDir(m_folder).filePath("told.txt"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(m_crashed.toUtf8());
        f.commit();
    }
    m_crashed.clear();
    emit changed();
}

QUrl Journal::suggestedFile() const {
    return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/360Editor report " +
                               QDate::currentDate().toString(Qt::ISODate) + ".txt");
}

QString Journal::report() const {
    QString out = tr("What 360Editor wrote down in its last runs, the newest first. Nothing here has been sent anywhere.\n"
                     "It names your clips and folders, but holds none of your footage.\n");
    QStringList names = runs();
    while (!names.isEmpty()) {
        const QString name = names.takeLast();
        out += "\n==== " + name + "\n" + readAll(QDir(m_folder).filePath(name));
    }
    const QString home = QDir::homePath();
    if (home.size() > 3)
        for (const QString& way : {home, QDir::toNativeSeparators(home)}) out.replace(way, "~", Qt::CaseInsensitive);
    static const QRegularExpression address("(https?://[^\\s?\"']+)\\?[^\\s\"']*");
    return out.replace(address, "\\1?...");
}

bool Journal::save(const QUrl& url) const {
    QSaveFile f(url.toLocalFile());
    return f.open(QIODevice::WriteOnly) && f.write(report().toUtf8()) >= 0 && f.commit();
}

}  // namespace e360
