#include "custom_meters_window.hpp"
#include "window_reset.hpp"
#include <QPointer>
#include <QAbstractScrollArea>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>
#include <QFile>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include "view_menu_layout.hpp"
#include "saved_layouts.hpp"
#include "setup_notice.hpp"
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTabWidget>
#include <QMessageBox>
#include <QTimer>

// WIN32_LEAN_AND_MEAN before windows.h - this app's own asio-based
// radio_session.hpp (pulled in transitively via main_window.hpp) needs
// winsock2.h, and a plain windows.h include pulls in the old winsock.h
// first, which hard-errors ("WinSock.h has already been included") the
// moment asio's own socket_types.hpp is processed later. Same fix as any
// other Windows+asio project.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX // keep windows.h from defining min()/max() macros that break std::min/std::max in later headers
#endif
#include <windows.h>
#include <psapi.h>
#include <dbghelp.h>
#pragma comment(lib, "Dbghelp.lib")

// Asks hybrid-graphics laptops (NVIDIA Optimus / AMD PowerXpress) to run this program on the high-performance GPU.
// Harmless on a desktop card. The NVIDIA app's per-program "optimise" list is NVIDIA's own game database and cannot
// be joined from here; Windows Settings > Graphics (or NVIDIA Control Panel > Program Settings) can pin this program
// to the card by hand.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

#else
#include <QDockWidget>
#include <QWindow>
#ifdef Q_OS_LINUX
#include <xcb/xcb.h>
#endif
#include <QMainWindow>
#include <QDir>
#include <QLockFile>
#include <QMessageBox>
#include <unistd.h>
#include "frame_pacer.hpp"
#ifdef Q_OS_LINUX
#include "freeze_recorder.hpp"
#endif
#ifdef __GLIBC__
#include <malloc.h>
#endif
#endif
#include <cstdio>

#include "hl2/wdsp/wdsp_channel.hpp"
#include <QElapsedTimer>
#include <QSpinBox>
#include "eq_style_widget.hpp"
#include "gpu_detection.hpp"
#include "main_window.hpp"
#include "front_guard.hpp"
#ifndef _WIN32
#include "linux/device_watch.hpp"
#endif
#include "accessibility_auto_namer.hpp"
#include "tooltip_catalog.hpp"
#include <QDesktopServices>
#include <QUrl>
#include "loupedeck_setup.hpp"
#include "radio_constants.hpp"

namespace {

#ifdef _WIN32
// Shared by DiagnosticMessageHandler and NvidiaDriverPresentThreadCrashFilter's
// own new diagnostic branch (see its remarks) - writes a symbolized call
// stack for the CALLING thread (CaptureStackBackTrace always captures the
// stack of whichever thread calls it - fine here, since a Qt fatal message
// handler and a vectored exception handler both always run ON the thread
// that triggered them, never a different one) to an already-open file.
// Writes "module.dll+0xOFFSET" for an address (which DLL it is inside), or "?" when it is in no module. Names the library a crash is in
// when the exported-name symbolizer below can only guess.
void WriteModuleOffset(FILE* f, DWORD64 addr) {
    HMODULE mod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(addr), &mod) && mod) {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(mod, path, MAX_PATH);
        const wchar_t* name = wcsrchr(path, L'\\');
        fprintf(f, "%ls+0x%llx", name ? name + 1 : path, static_cast<unsigned long long>(addr - reinterpret_cast<DWORD64>(mod)));
    } else {
        fprintf(f, "?");
    }
}

// The crashed thread's own call stack (from the exception's saved registers), each frame as module+offset, then every loaded module.
void WriteCrashContextTrace(FILE* f, EXCEPTION_POINTERS* info) {
    fprintf(f, "Fault in: ");
    WriteModuleOffset(f, reinterpret_cast<DWORD64>(info->ExceptionRecord->ExceptionAddress));
    if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2) {
        fprintf(f, "  (%s address 0x%llx)", info->ExceptionRecord->ExceptionInformation[0] == 0 ? "read of" : info->ExceptionRecord->ExceptionInformation[0] == 1 ? "write to" : "execute at",
                static_cast<unsigned long long>(info->ExceptionRecord->ExceptionInformation[1]));
    }
    fprintf(f, "\n\nCrashed thread's stack (module+offset):\n");
    HANDLE process = GetCurrentProcess();
    HANDLE thread = GetCurrentThread();
    CONTEXT ctx = *info->ContextRecord;
    STACKFRAME64 sf = {};
    sf.AddrPC.Offset = ctx.Rip;    sf.AddrPC.Mode = AddrModeFlat;
    sf.AddrFrame.Offset = ctx.Rbp; sf.AddrFrame.Mode = AddrModeFlat;
    sf.AddrStack.Offset = ctx.Rsp; sf.AddrStack.Mode = AddrModeFlat;
    SymInitialize(process, nullptr, TRUE);
    for (int i = 0; i < 40; i++) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &sf, &ctx, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
        if (sf.AddrPC.Offset == 0) break;
        fprintf(f, "%2d: ", i);
        WriteModuleOffset(f, sf.AddrPC.Offset);
        fprintf(f, "\n");
    }
    fprintf(f, "\nLoaded modules:\n");
    HMODULE mods[1024];
    DWORD needed = 0;
    if (EnumProcessModules(process, mods, sizeof(mods), &needed)) {
        for (DWORD i = 0; i < needed / sizeof(HMODULE) && i < 1024; i++) {
            wchar_t path[MAX_PATH] = {};
            GetModuleFileNameW(mods[i], path, MAX_PATH);
            fprintf(f, "%p %ls\n", static_cast<void*>(mods[i]), path);
        }
    }
}

void WriteSymbolizedStackTrace(FILE* f) {
    HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    SymInitialize(process, nullptr, TRUE);
    void* stack[64];
    WORD frames = CaptureStackBackTrace(0, 64, stack, nullptr);
    char symBuf[sizeof(SYMBOL_INFO) + 256 * sizeof(char)];
    SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(symBuf);
    symbol->MaxNameLen = 255;
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    IMAGEHLP_LINE64 line;
    line.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
    DWORD displacement = 0;
    for (WORD i = 0; i < frames; i++) {
        DWORD64 addr = reinterpret_cast<DWORD64>(stack[i]);
        fprintf(f, "%2d: ", i);
        if (SymFromAddr(process, addr, nullptr, symbol)) {
            fprintf(f, "%s", symbol->Name);
            if (SymGetLineFromAddr64(process, addr, &displacement, &line)) {
                fprintf(f, " (%s:%lu)", line.FileName, line.LineNumber);
            }
        } else {
            fprintf(f, "0x%016llx (no symbol)", addr);
        }
        fprintf(f, "\n");
    }
}

// TEMPORARY diagnostic handler, 2026-09-07 - see this session's own
// investigation of the pre-existing Debug-only cross-thread startup
// crash. Qt's internal Q_ASSERT_X (which is exactly what's firing -
// "ASSERT failure in QCoreApplication::sendEvent") routes through
// QMessageLogger::fatal(), which routes through any installed
// qInstallMessageHandler BEFORE Qt calls abort() - so this captures a
// real symbolized call stack at the actual crash point instead of just
// re-observing the same generic assert dialog with no stack. Remove once
// the underlying cross-thread bug is fully root-caused.
// Where crash diagnostics are written: the current user's own temp folder (2026-09-25 - these used to be hard-coded
// to one developer's profile path, which cannot exist on any other machine).
std::string DiagnosticFilePath(const char* fileName) {
    char dir[MAX_PATH + 1] = {};
    const DWORD length = GetTempPathA(MAX_PATH, dir);
    return std::string(dir, length) + fileName;
}

void DiagnosticMessageHandler(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    if (type != QtFatalMsg) return;
    FILE* f = nullptr;
    fopen_s(&f, DiagnosticFilePath("TransmissionOneSDR_stacktrace.txt").c_str(), "w");
    if (f) {
        fprintf(f, "FATAL: %s\n\n", msg.toUtf8().constData());
        WriteSymbolizedStackTrace(f);
        fclose(f);
    }
    abort();
}
#endif

#ifdef _WIN32
// Workaround for a genuine, unfixable-from-here NVIDIA driver bug, 2026-09-04
// - see a project note for
// the full investigation. Real, 100%-reproducible-on-this-hardware access
// violation: a NULL-pointer READ deep inside nvoglv64.dll's own internal
// present/swap-chain worker thread (every single crash's own call stack
// traced back to ntdll!RtlUserThreadStart -> kernel32!BaseThreadInitThunk
// directly into nvoglv64.dll, with ZERO frames belonging to this
// application - this is a thread the DRIVER spawns and owns, not one this
// app creates, joins, or depends on for correctness). Two real, confirmed
// triggers were found and root-caused: MainWindow::RestoreWindowLayout()
// reparenting a floating dock too early at startup (fixed properly, see
// MainWindow::showEvent), and - still open - ANY live QDockWidget
// float/dock transition (dragging RX1/RX2 to re-dock or float), which goes
// through the exact same Qt qSendWindowChangeToTextureChildrenRecursively
// native-window-reparenting machinery and still crashes even with zero
// custom OpenGL/QRhi widgets constructed - meaning this is a more
// fundamental interaction between Qt's window reparenting and this
// specific driver, independent of whether this app uses GPU-accelerated
// rendering at all. Since the driver itself is closed-source and this
// exact fault (READ of address 0, inside nvoglv64.dll, same instruction
// every time) is not something this app can fix at the source, this
// vectored exception handler narrowly targets ONLY that one signature and
// ends just the one driver-internal thread that faulted (ExitThread, not
// TerminateProcess) rather than letting Windows tear down the entire
// application - the standard workaround for a crash isolated to a
// third-party driver's own background thread. Anything that doesn't
// exactly match (wrong exception code, a write instead of a read, a
// non-null-ish faulting address, or an address outside nvoglv64.dll) falls
// through to EXCEPTION_CONTINUE_SEARCH, so a genuine bug in THIS app's own
// code is never masked by this handler.
// True if `module` is loaded and `address` falls inside its mapped image.
bool AddressInModule(const wchar_t* moduleName, const void* address) {
    HMODULE module = GetModuleHandleW(moduleName);
    if (!module) return false;
    MODULEINFO moduleInfo{};
    // K32GetModuleInformation, not GetModuleInformation - available
    // directly from kernel32.dll since Windows 7, no Psapi.lib link needed.
    if (!K32GetModuleInformation(GetCurrentProcess(), module, &moduleInfo, sizeof(moduleInfo))) return false;
    const auto* base = static_cast<const std::byte*>(moduleInfo.lpBaseOfDll);
    const auto* addr = static_cast<const std::byte*>(address);
    return addr >= base && addr < base + moduleInfo.SizeOfImage;
}

// Set once, at the very top of main(), on the thread that calls it (always
// the real GUI thread). Read-only from then on, so no synchronization
// needed - see NvidiaDriverPresentThreadCrashFilter's own new diagnostic
// branch below for why this matters (ExitThread is only ever safe on a
// thread this app doesn't depend on - never this one).
DWORD g_mainThreadId = 0;

LONG WINAPI NvidiaDriverPresentThreadCrashFilter(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD* rec = info->ExceptionRecord;
    if (rec->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    if (rec->NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
    // ExceptionInformation[0]: 0 = read, 1 = write, 8 = DEP - every crash
    // seen (both known signatures) was a read.
    if (rec->ExceptionInformation[0] != 0) return EXCEPTION_CONTINUE_SEARCH;

    // Signature 1: nvoglv64.dll's own internal present/swap-chain worker
    // thread - a thread the DRIVER spawns and owns, not one this app
    // creates or depends on (every crash's own stack traced back to
    // ntdll!RtlUserThreadStart -> kernel32!BaseThreadInitThunk directly
    // into nvoglv64.dll, zero application frames). Always a genuine NULL
    // pointer (address 0, or a null-plus-small-offset struct-field read).
    // Safe to end just this one thread - ExitThread, not TerminateProcess.
    if (rec->ExceptionInformation[1] <= 0xFFFF && AddressInModule(L"nvoglv64.dll", rec->ExceptionAddress)) {
        ExitThread(0);
    }

    // Signature 2: opengl32.dll!MakeAnyCurrent, hit on THIS APPLICATION'S
    // OWN main/GUI thread (confirmed via a real stack trace - QCoreApplication::
    // exec -> QEventLoop -> Qt's own OpenGL context management), triggered
    // by live-docking/floating RX1 or RX2. ExitThread here would kill the
    // whole UI, not just a driver-owned background thread - not safe to use
    // the same fix. Instead: verify the exact 2-byte instruction at the
    // fault address is really `mov eax,[rax]` (8B 00) before touching
    // anything, so a different opengl32.dll build (this instruction's
    // exact bytes/offset could shift on a driver/OS update) safely falls
    // through to a normal crash instead of corrupting execution on a
    // pattern that no longer matches. If it matches: skip the 2-byte
    // instruction (so the bad dereference never happens) and set its
    // destination register to 0 rather than leaving it as whatever
    // uninitialized/stale value it already held - this function's real
    // semantic meaning (a context id? a success flag?) isn't known from
    // here, but 0 is the one value almost every calling convention treats
    // as "null/false/absent," making it the safest available guess for
    // whatever code reads this register next.
    if (AddressInModule(L"opengl32.dll", rec->ExceptionAddress)) {
        auto* instructionBytes = static_cast<const unsigned char*>(rec->ExceptionAddress);
        if (instructionBytes[0] == 0x8B && instructionBytes[1] == 0x00) {  // mov eax,[rax]
            info->ContextRecord->Rax = 0;
            info->ContextRecord->Rip += 2;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }

    // Diagnostic-only widening, 2026-09-07 (a real user-reported crash:
    // resizing RX1, then closing Settings, then a hang and this exact
    // access-violation-read - matching this whole bug class's own
    // "live QDockWidget float/dock transition" trigger from Signature 2's
    // remarks, but this time faulting inside ntdll.dll instead of
    // nvoglv64.dll or opengl32.dll directly - a third variant of the same
    // underlying driver instability, not covered by either signature
    // above). Deliberately does NOT attempt to recover execution or end a
    // thread here - unlike Signature 1 (a driver-owned thread, safe to
    // ExitThread) this fault's thread identity isn't known without
    // capturing it, and unlike Signature 2 (one exact, byte-verified
    // instruction) the real faulting instruction here isn't known either -
    // guessing at either would risk exactly what this file's own top
    // remarks warn against: masking a genuine bug in this app's own code,
    // or corrupting execution further on a pattern that doesn't actually
    // match. Instead: if this thread's own call stack shows nvoglv64.dll
    // anywhere in it (the actual positive signal that ties this fault to
    // the same driver, not just "it happened somewhere in ntdll", which
    // would be far too broad - ntdll hosts the heap manager every thread
    // in the process calls into constantly), capture a full symbolized
    // stack, whether this is the app's own main/GUI thread
    // (g_mainThreadId) or some other thread, and the fault's own
    // address/module - then fall through to EXCEPTION_CONTINUE_SEARCH
    // exactly as before, so behavior (the app still crashes) is completely
    // unchanged. This exists purely so the NEXT occurrence finally has the
    // real evidence needed to add a proper, safe Signature 3 - WER's own
    // dump retention has proven unreliable for this app across multiple
    // sessions (rate-limited, cleaned up before it could be read).
    {
        void* stack[64];
        WORD frames = CaptureStackBackTrace(0, 64, stack, nullptr);
        bool nvoglv64InStack = false;
        for (WORD i = 0; i < frames; i++) {
            if (AddressInModule(L"nvoglv64.dll", stack[i])) {
                nvoglv64InStack = true;
                break;
            }
        }
        if (nvoglv64InStack) {
            FILE* f = nullptr;
            fopen_s(&f, DiagnosticFilePath("TransmissionOneSDR_nvidia_crash_diag.txt").c_str(), "w");
            if (f) {
                fprintf(
                    f, "ACCESS VIOLATION (read) - nvoglv64.dll present in this thread's own call stack\n");
                fprintf(f, "Faulting address: 0x%p\n", rec->ExceptionAddress);
                fprintf(f, "Faulting thread is main/GUI thread: %s\n",
                    (GetCurrentThreadId() == g_mainThreadId) ? "YES" : "no");
                fprintf(f, "Faulting module: %s\n",
                    AddressInModule(L"ntdll.dll", rec->ExceptionAddress)      ? "ntdll.dll"
                    : AddressInModule(L"nvoglv64.dll", rec->ExceptionAddress) ? "nvoglv64.dll"
                                                                               : "(other/unknown)");
                fprintf(f, "\nFull stack:\n");
                WriteSymbolizedStackTrace(f);
                fclose(f);
            }
        }
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

// Last-resort crash log (2026-10-13, audit): when an exception reaches the end of the line with nothing to handle it, write what
// happened and where (a symbolised stack of the faulting thread) to TransmissionOneSDR_crash.txt in the temp folder, then let Windows carry on
// and end the program as usual. Help > Save diagnostic report mentions the file so a tester knows to send it.
LONG WINAPI UnhandledCrashLogFilter(EXCEPTION_POINTERS* info) {
    FILE* f = nullptr;
    fopen_s(&f, DiagnosticFilePath("TransmissionOneSDR_crash.txt").c_str(), "w");
    if (f) {
        fprintf(f, "UNHANDLED EXCEPTION code 0x%08lX at %p\n", info->ExceptionRecord->ExceptionCode, info->ExceptionRecord->ExceptionAddress);
        fprintf(f, "Faulting thread is main/GUI thread: %s\n\n", (GetCurrentThreadId() == g_mainThreadId) ? "YES" : "no");
        WriteCrashContextTrace(f, info);
        fprintf(f, "\nFilter's own stack (names are the nearest exports, not exact):\n");
        WriteSymbolizedStackTrace(f);
        fclose(f);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

#endif
}  // namespace

namespace {

// Seeds this machine's registry with the installer's bundled defaults.reg on
// a genuinely fresh install, 2026-08-29. Originally attempted entirely inside
// CPack/NSIS (CPACK_NSIS_EXTRA_INSTALL_COMMANDS `reg.exe import` at install
// time) but that path had two real, confirmed bugs: CPack's own NSIS
// template substitutes CPACK_NSIS_EXTRA_INSTALL_COMMANDS as a single string,
// so a second `set(x "${x}" "new")` argument built a CMake LIST instead of a
// concatenated string, and NSIS's `;` list separator became a line-comment
// that silently ate the ExecWait; fixing that then hit a SECOND bug where
// CPack's own CMakeLists.txt-cache-to-CPackConfig.cmake round trip doesn't
// re-escape a literal `"` inside the variable's value, corrupting the
// generated project.nsi's own quoting around `$INSTDIR` no matter how
// correctly it was escaped in CMakeLists.txt. Moving this into C++ sidesteps
// both: the command line is built once, here, in a normal argument list (no
// NSIS/CPack string-serialization layer to corrupt it), and it runs on the
// app's own first launch rather than at install time, so it needs no
// elevation at all (HKCU-only).
// Rebrand migration, 2026-09-22 (user: "everything should be named Transmission One SDR going forward", after the
// app's own display name/window titles/installer branding were already renamed from "NN-SDR" a few commits back) -
// extended 2026-10-03 (user: "folders labeled 68CT080... should now reflect the app name") to also migrate the
// ORGANIZATION name off "68CT080", not just the application name. Every setting this app has ever persisted - CAT
// ports, TX EQ, RX1/RX2 colours, the radio model override, literally everything - lives under one of two OLD
// QSettings identities (whichever org/app string this function's own caller used to set at the time): the original
// ("68CT080", "NN-SDR-CPP23") or the intermediate one from the 2026-09-22 app-name-only rename ("68CT080",
// "Transmission One SDR"). Simply renaming the org string again would leave the new identity's own registry location
// empty - not because anything was deleted, but because the renamed app would be reading from a brand-new location
// nothing has ever written to. Tries the intermediate identity FIRST (most likely to hold the user's real current
// data for anyone who installed since 09-22), falling back to the original. Copies every key across, ONCE, only when
// the new identity has no settings of its own yet (so this never overwrites something the user has already
// configured under the new name) and an old identity actually has something to migrate (so a genuinely fresh install
// doesn't create an empty old-identity registry key for no reason). Never touches or deletes either old location -
// harmless to leave them there afterward.
// True when the registry key Software\<org>\<app> under HKCU exists. Read-only: opens the key without creating it.
#ifdef _WIN32
bool OldSettingsKeyExists(const char* org, const char* app) {
    const std::wstring path = QString("Software\\%1\\%2").arg(QString::fromLatin1(org), QString::fromLatin1(app)).toStdWString();
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    RegCloseKey(key);
    return true;
}
#else
bool OldSettingsKeyExists(const char*, const char*) { return false; }   // Linux: there is no earlier copy to move settings from
#endif

void MigrateSettingsFromOldAppName() {
    QSettings newSettings; // org/app already set by the caller, right before this runs
    if (!newSettings.allKeys().isEmpty()) return; // the new identity already has its own settings - never overwrite

    for (const auto& [oldOrg, oldApp] : {std::pair{"68CT080", "Transmission One SDR"}, std::pair{"68CT080", "NN-SDR-CPP23"}}) {
        // Constructing a QSettings for a registry key that does not exist CREATES it (an empty old-identity tree under HKCU
        // reappeared on every run of a fresh machine), so look first and only open an old identity that is really there.
        if (!OldSettingsKeyExists(oldOrg, oldApp)) continue;
        QSettings oldSettings(oldOrg, oldApp);
        const QStringList oldKeys = oldSettings.allKeys();
        if (oldKeys.isEmpty()) continue; // nothing under this old identity - try the next one
        for (const QString& key : oldKeys) newSettings.setValue(key, oldSettings.value(key));
        newSettings.sync();
        return; // migrated from the first old identity that actually had something
    }
}

// Graphics safety check (2026-10-13, user: the app must run on every Windows 11 PC and know its graphics): when a GPU spectrum / 3D option
// is switched on but this PC cannot do it (no real graphics driver, no OpenGL 3.3, a remote session or virtual machine) the spectrum and
// waterfall would come up blank. Switch those options off for this run - remembering them under gui/gpuSafetyPrev - and return a plain
// explanation to show once the window is up. If they were switched off by an earlier run and the PC can do it now (a driver was
// installed, the remote session ended), switch them back on. The OpenGL check costs a moment, so it only runs when a GPU option is on
// or was switched off by this check - a PC on the plain CPU spectrum never pays for it.
// Uses the graphics card by default (2026-10-24, user: "have our app use whatever it can to get more performance using the graphics card").
// The first time the program starts on a computer with a real dedicated GPU that can render, and the operator has never chosen a
// renderer (none of the GPU options is saved, Low power mode is not on), the GPU-accelerated spectrum for both receivers is switched on and the
// spectrum frame rate raised to 60 - exactly what Settings > Display > Optimize for This PC recommends for a dedicated card. Integrated
// graphics, a missing driver or any earlier choice leave everything as it was. Done once (gui/autoOptimizedGpu); returns a note to show, or empty.
QString AutoOptimizeGpuOnce() {
    QSettings s;
    if (s.value("gui/autoOptimizedGpu", false).toBool()) return {};
    static const char* const kChoiceKeys[] = {"useOpenGLRenderer", "useOpenGLRenderer2", "useQRhiRenderer", "useQRhiRenderer2", "rendererBackend", "spectrumFps"};
    bool chosenBefore = s.value("gui/lowPowerMode", false).toBool();
    for (const char* key : kChoiceKeys) chosenBefore = chosenBefore || s.contains(QStringLiteral("gui/") + QLatin1String(key));
    s.setValue("gui/autoOptimizedGpu", true);   // decided once, either way
    if (chosenBefore) return {};
    const auto gpu = hl2::gui::DetectPrimaryGpu();
    std::string reason;
    if (!gpu.detected || gpu.isIntegrated || !hl2::gui::GpuRenderingUsable(0, &reason)) return {};
    s.setValue("gui/useOpenGLRenderer", true);
    s.setValue("gui/useOpenGLRenderer2", true);
    s.setValue("gui/spectrumFps", 60);
    s.sync();
    return QStringLiteral("Your graphics card (%1) is now used to draw the spectrum and waterfall, at 60 frames a second.\n\nYou can change this any time in "
                          "Settings > Display (GPU-Accelerated Spectrum, Spectrum FPS, Optimize for This PC, Low power mode).")
        .arg(QString::fromStdString(gpu.name));
}

QString ApplyGpuSafety() {
    static const char* const kGpuKeys[] = {
        "useOpenGLRenderer", "useOpenGLRenderer2", "useQRhiRenderer", "useQRhiRenderer2",
        "waterfall3DEnabled", "waterfall3DEnabledRx2", "waterfall3DQRhiEnabled", "waterfall3DQRhiEnabledRx2",
    };
    QSettings s;
    bool anyOn = false;
    for (const char* key : kGpuKeys) anyOn = anyOn || s.value(QStringLiteral("gui/") + QLatin1String(key), false).toBool();
    s.beginGroup("gui/gpuSafetyPrev");
    const QStringList previous = s.childKeys();
    s.endGroup();
    if (!anyOn && previous.isEmpty()) return {};

    std::string reason;
    const bool usable = hl2::gui::GpuRenderingUsable(s.value("gui/rendererBackend", 0).toInt(), &reason);
    if (anyOn && !usable) {
        for (const char* key : kGpuKeys) {
            const QString full = QStringLiteral("gui/") + QLatin1String(key);
            if (!s.value(full, false).toBool()) continue;
            s.setValue(QStringLiteral("gui/gpuSafetyPrev/") + QLatin1String(key), true);
            s.setValue(full, false);
        }
        s.sync();
        return QStringLiteral("This computer cannot use the GPU-accelerated spectrum or the 3D views: %1.\n\nThey have been switched off so the spectrum and "
                              "waterfall show normally. They will be switched back on automatically if that changes (for example after a graphics driver "
                              "is installed).").arg(QString::fromStdString(reason));
    }
    if (!anyOn && usable) {
        // Switch them back on only if the operator has not since chosen Low power mode (which keeps the GPU options off on purpose).
        if (!s.value("gui/lowPowerMode", false).toBool()) {
            for (const QString& key : previous) s.setValue(QStringLiteral("gui/") + key, true);
        }
        s.remove("gui/gpuSafetyPrev");
        s.sync();
    }
    return {};
}

#ifndef Q_OS_WIN
// Linux has no reg.exe: the same defaults.reg (the Hermes Lite 2 radio options only) is read here.
void ImportDefaultsFile(const QString& path, QSettings& settings) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return;
    QTextStream in(&file);   // takes UTF-8, or UTF-16 with its byte order mark
    const QString root = QStringLiteral("\\Transmission One SDR\\Transmission One SDR\\");
    QString group;
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith('[') && line.endsWith(']')) {
            const int at = line.indexOf(root);
            group = at < 0 ? QString() : line.mid(at + root.size()).chopped(1).replace('\\', '/');
            continue;
        }
        const int split = line.indexOf(QStringLiteral("\"="));
        if (group.isEmpty() || !line.startsWith('"') || split < 0) continue;
        const QString key = group + '/' + line.mid(1, split - 1);
        const QString value = line.mid(split + 2);
        if (value.startsWith(QStringLiteral("dword:"))) settings.setValue(key, static_cast<int>(value.mid(6).toUInt(nullptr, 16)));
        else if (value.size() >= 2 && value.startsWith('"')) settings.setValue(key, value.mid(1, value.size() - 2));
    }
    settings.sync();
}
#endif

void SeedDefaultSettingsOnFirstLaunch() {
    QSettings settings;
    if (!settings.allKeys().isEmpty()) {
        return;  // real settings already exist - not a fresh install, leave them alone
    }
    // A fresh install opens the TX and RX Meters windows (user, 2026-11-27), showing every meter; Power and SWR are part of TX Meters.
    // Done last, after the bundled defaults are in.
    const auto openDefaults = qScopeGuard([] {
        QSettings fresh;
        hl2::gui::OpenDefaultWindows(fresh);
        hl2::gui::SetFreshInstallMeters(fresh);
    });
    const QString defaultsPath = QCoreApplication::applicationDirPath() + "/defaults.reg";
    if (!QFileInfo::exists(defaultsPath)) {
        return;  // no bundled seed file (e.g. running from a dev build tree)
    }
#ifdef Q_OS_WIN
    QProcess::execute("reg.exe", {"import", QDir::toNativeSeparators(defaultsPath)});
#else
    ImportDefaultsFile(defaultsPath, settings);
#endif

    // 2026-09-24 (user: "Optimize for This PC ... should be reset on install so the user can use it to configure their
    // own computers performance"). defaults.reg is a snapshot of the DEVELOPER'S machine, so it carries that PC's
    // render/performance choices (GPU spectrum on, Ultra Quality on, 100 fps, its 3D Terrain quality/depth). Applying
    // those to another computer would pre-decide exactly what Settings > Display > "Optimize for This PC" exists to
    // work out for that machine. Drop them right after the import so a fresh install starts at the app's own neutral
    // defaults (every one of these has a code default). Done here rather than by editing defaults.reg so it also
    // holds after the snapshot is re-exported. Look-and-feel choices (gradients, lighting, opacity, style) are kept.
    // The list is every setting the Optimize button changes, plus Ultra Quality (HiDPI), which is display-specific.
    static const char* const kMachineSpecificPerformanceKeys[] = {
        "gui/useOpenGLRenderer", "gui/useOpenGLRenderer2", "gui/useQRhiRenderer", "gui/useQRhiRenderer2",
        "gui/ultraQualityRendering", "gui/spectrumFps",
        "gui/waterfall3DEnabled", "gui/waterfall3DEnabledRx2", "gui/waterfall3DQRhiEnabled", "gui/waterfall3DQRhiEnabledRx2",
        "gui/waterfall3DQuality", "gui/waterfall3DQualityRx2",
        "gui/waterfall3DHistoryDepthRows", "gui/waterfall3DHistoryDepthRowsRx2",
        // Personal / machine-specific values (2026-09-25, before publishing): the bundled defaults.reg already has
        // these removed, and they are dropped here too so a future re-export of a developer machine's settings can
        // never seed another PC with someone's COM port, audio devices, callsigns, home location, antenna-switch address or MIDI controller mappings.
        "amplifier/port",
        "audio/outputDeviceId", "audio/inputDeviceId", "audio/rx2OutputDeviceId", "audio/asioDriverName",
        "vac/outputDeviceId", "vac/inputDeviceId", "vac2/outputDeviceId", "vac2/inputDeviceId",
        "dxcluster/hamCallsign", "dxcluster/11mCallsign",
        "midi/lastDeviceName", "midi/enabledDevices", "midi/messagesPerTuneStep", "MidiMappings", "MidiSets", "customGradients",
        "stats/homeLat", "stats/homeLon", "stats/homePostcode", "stats/homeLocator", "antennaSwitch/ip",
        // Transmit safety: a fresh install must start with the program's own safe defaults (hardware PTT input OFF, TX power 0,
        // TUNE power 10), never with another station's live values.
        "tx/hwPttInputEnabled", "tx/txPowerPercent", "tx/tunePowerPercent",
        // Power-meter calibration belongs to one radio and one reference meter: a fresh install starts at trim 1.000 and every band at
        // 0 dB (100%), whatever a developer machine had measured (2026-10-10: an 11m +4.1 dB gain made the meter read over 10 W on a ~5 W radio).
        "tx/wattMeterTrimFactor", "tx/paGainDb", "tx/paGainPercent", "tx/paGainRefWatts",
        // Audio levels and the TX EQ are never seeded either: mic gain 0 dB and a flat, switched-off TX EQ on every fresh install.
        "tx/micGainDb", "txeq",
        // Band Volts takes over the HL2's fan output and needs a hardware change to the radio (user, 2026-11-27: off by default).
        // Dropped here too, so a re-export of a developer machine's settings cannot switch it on for others.
        "hl2/bandVolts",
    };
    QSettings imported; // fresh object: the registry was just changed underneath us by reg.exe
    for (const char* key : kMachineSpecificPerformanceKeys) imported.remove(QString::fromLatin1(key));

    // 2026-10-12 (user: "the graphics settings should all be reset to default fresh installs"): the spectrum/waterfall look that was
    // seeded here from the developer build (2026-10-10) is gone again - a fresh install starts at the program's own display defaults.
    imported.sync();
}

// Developer aid, written beside the tooltip audit (2026-11-28, screen scaling): the least room each open window, and each page of its
// tabs, will go down to. In Qt's units these do not change with the Windows scale, so they can be set against any screen: 1080p has
// about 1920x1040 usable units at 100 %, 960x500 at 200 %.
void WriteWindowSizeReport(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream out(&file);
    out << "kind\tclass\ttitle\tminW\tminH\twidth\theight\n";
    const auto row = [&out](const char* kind, QWidget* w, const QString& title, const QSize& least) {
        out << kind << '\t' << w->metaObject()->className() << '\t' << title << '\t' << least.width() << '\t' << least.height() << '\t' << w->width() << '\t'
            << w->height() << '\n';
    };
    // The Touch Console takes a different layout with its shape: try it at some sizes, and keep a picture of each.
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (!top->isVisible() || QByteArray(top->metaObject()->className()) != "hl2::gui::TouchConsoleWindow") continue;
        top->showNormal();
        for (const QSize& wanted : {QSize(2048, 1060), QSize(1000, 700), QSize(960, 1060), QSize(960, 680)}) {
            for (int pass = 0; pass < 2; ++pass) {   // the second pass settles what the first one's new layout asks for
                top->resize(wanted);
                QApplication::processEvents();
            }
            const QString name = QString("%1x%2").arg(wanted.width()).arg(wanted.height());
            row("tried", top, name, top->minimumSizeHint().expandedTo(top->minimumSize()));
            top->grab().save(path + "." + name + ".png");
        }
    }
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (!top->isVisible()) continue;
        row("window", top, top->windowTitle(), top->minimumSizeHint().expandedTo(top->minimumSize()));
        for (QTabWidget* tabs : top->findChildren<QTabWidget*>()) {
            for (int i = 0; i < tabs->count(); ++i) {
                QWidget* page = tabs->widget(i);
                row("page", page, top->windowTitle() + " > " + tabs->tabText(i), page->minimumSizeHint().expandedTo(page->minimumSize()));
            }
        }
    }
}

// Developer aid, with the tooltip audit: HL2_GRAB_ALL=<folder> saves a picture of every open window, every page of its tabs and every HUD.
void SaveAllWindowPictures(const QString& folder) {
    int n = 0;
    QFile index(folder + "/index.txt");
    if (!index.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream out(&index);
    const auto save = [&](QWidget* w, const QString& what) {
        const QString name = QString("%1.png").arg(++n, 3, 10, QChar('0'));
        out << "next " << w->metaObject()->className() << " " << what << Qt::endl;   // if drawing it crashes, this says which
        if (qEnvironmentVariable("HL2_GRAB_SKIP").split(',', Qt::SkipEmptyParts).contains(w->metaObject()->className())) return;
        w->grab().save(folder + "/" + name);
        out << name << '\t' << w->metaObject()->className() << '\t' << what << '\t' << w->width() << 'x' << w->height() << Qt::endl;
        out.flush();
    };
    QList<QWidget*> widgets = QApplication::allWidgets();
    const auto isHud = [](QWidget* w) { return dynamic_cast<hl2::gui::CustomMeterGroupWindow*>(w) != nullptr; };
    std::stable_partition(widgets.begin(), widgets.end(), isHud);
    QList<QPointer<QWidget>> live;   // showing a page can rebuild widgets, so one in the list may be gone by its turn
    for (QWidget* w : widgets) live << w;
    for (const QPointer<QWidget>& w : live) {
        if (!w) continue;
        const bool hud = isHud(w);
        if (!w->isVisible() || !(hud || w->isWindow()) || w->width() < 40) continue;
        save(w, (hud ? "HUD " : "window ") + w->windowTitle());
        if (hud) continue;
        // Outer tabs come first in the list, so choosing a page of an inner one also needs its outer page shown.
        for (QTabWidget* tabs : w->findChildren<QTabWidget*>()) {
            const int was = tabs->currentIndex();
            for (int i = 0; i < tabs->count(); ++i) {
                QStringList path{tabs->tabText(i)};
                for (QWidget* child = tabs; child && child != w; child = child->parentWidget()) {
                    for (QWidget* up = child->parentWidget(); up && up != w; up = up->parentWidget()) {
                        if (auto* outer = qobject_cast<QTabWidget*>(up); outer && outer->indexOf(child) >= 0) {
                            outer->setCurrentWidget(child);
                            path.prepend(outer->tabText(outer->indexOf(child)));
                        }
                    }
                }
                tabs->setCurrentIndex(i);
                QApplication::processEvents();
                save(w, "page " + w->windowTitle() + " > " + path.join(" > "));
            }
            tabs->setCurrentIndex(was);
        }
    }
}

}  // namespace

#ifdef Q_OS_LINUX
namespace {
// The floating receivers are kept above the main window, and with it above the other windows opened from there, so
// Settings and the rest could not be seen (user, 2026-12-27). Each window is told it belongs in front of the receiver
// it covers most, and again whenever a receiver is shown or clicked: a window may be moved from one to the other, or
// have opened before there was a receiver. The receivers themselves are left alone: changing them gave a black window.
class InFrontOfReceivers : public QObject {
public:
    explicit InFrontOfReceivers(QObject* parent) : QObject(parent) {
        // At start-up windows open before the receivers float, with no event to say when they do.
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [] {
            for (QWidget* widget : QApplication::topLevelWidgets())
                if (widget->isVisible() && Belongs(widget)) Place(widget, nullptr, false);
        });
        timer->start(500);
    }
    bool eventFilter(QObject* object, QEvent* event) override {
        const QEvent::Type what = event->type();
        if ((what != QEvent::Show && what != QEvent::WindowActivate) || !object->isWidgetType()) return false;
        auto* widget = static_cast<QWidget*>(object);
        if (!widget->isWindow()) return false;
        // After Qt has finished, so that its own choice of parent is in place.
        if (qobject_cast<QDockWidget*>(widget)) {
            QTimer::singleShot(0, widget, [widget] {
                for (QWidget* other : QApplication::topLevelWidgets())
                    if (Belongs(other)) Place(other, widget);
            });
        } else if (what == QEvent::Show && Belongs(widget)) {
            widget->setProperty(kAppliedFor, QVariant());
            QTimer::singleShot(0, widget, [widget] { Place(widget, nullptr); });
        }
        return false;
    }

private:
    // Windows, dialogs and HUDs. Not menus, tips, overlays clicks pass through, or what already stays on top.
    static bool Belongs(QWidget* widget) {
        const Qt::WindowType type = widget->windowType();
        if (type != Qt::Window && type != Qt::Dialog && type != Qt::Tool) return false;
        if (widget->windowFlags() & (Qt::WindowTransparentForInput | Qt::WindowStaysOnTopHint)) return false;
        return !qobject_cast<QDockWidget*>(widget) && !qobject_cast<hl2::gui::MainWindow*>(widget);
    }

    static bool IsReceiver(QWidget* widget) {
        return qobject_cast<QDockWidget*>(widget) && widget->isWindow() && widget->isVisible() && widget->windowHandle();
    }

    // `clicked`: the receiver just shown or clicked, for the windows lying over it; null picks the one covered most.
    // `again`: also move a window already tied to the other receiver.
    static void Place(QWidget* widget, QWidget* clicked, bool again = true) {
        QWindow* window = widget->windowHandle();
        if (!window || !widget->isVisible()) return;
        QWidget* receiver = nullptr;
        if (clicked) {
            if (!IsReceiver(clicked) || !clicked->geometry().intersects(widget->geometry())) return;
            receiver = clicked;
        }
        const QWindow* parent = window->transientParent();
        bool free = !parent;
        qint64 most = -1;
        for (QWidget* other : QApplication::topLevelWidgets()) {
            if (parent && other->windowHandle() == parent)
                free = (again && qobject_cast<QDockWidget*>(other)) || qobject_cast<hl2::gui::MainWindow*>(other);
            if (clicked || !IsReceiver(other)) continue;
            const QRect common = other->geometry().intersected(widget->geometry());
            const qint64 area = common.isEmpty() ? 0 : qint64(common.width()) * common.height();
            if (area > most) {
                most = area;
                receiver = other;
            }
        }
        // A dialog or web page belonging to some other window stays with that window.
        if (!free || !receiver) {
            // Tied to a receiver already, perhaps by Qt itself: the receiver still has to be refreshed once.
            for (QWidget* other : QApplication::topLevelWidgets())
                if (parent && other->windowHandle() == parent && IsReceiver(other)) Apply(widget, other);
            return;
        }
        window->setTransientParent(receiver->windowHandle());
        // Qt only passes this on when a window is next shown, so an open window is told to the window manager here.
        if (auto* x11 = qApp->nativeInterface<QNativeInterface::QX11Application>()) {
            const xcb_window_t above = static_cast<xcb_window_t>(receiver->winId());
            xcb_change_property(x11->connection(), XCB_PROP_MODE_REPLACE, static_cast<xcb_window_t>(widget->winId()),
                                XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 32, 1, &above);
            xcb_flush(x11->connection());
        }
        Apply(widget, receiver);
    }

    static constexpr const char* kAppliedFor = "t1FrontAppliedFor";
    static constexpr const char* kPending = "t1FrontRefreshPending";

    // GNOME notes which windows belong in front of a receiver but does not reorder them until the receiver's own link to
    // the main window changes (seen on the mini PC, 2026-12-28). So that link is taken off and put straight back, once for
    // each window and receiver. Only the window manager's property is touched: Qt and the receiver's picture are not.
    static void Apply(QWidget* widget, QWidget* receiver) {
        const qulonglong id = static_cast<qulonglong>(receiver->winId());
        if (widget->property(kAppliedFor).toULongLong() == id) return;
        widget->setProperty(kAppliedFor, id);
        if (receiver->property(kPending).toBool()) return;   // several windows at once need only one refresh
        receiver->setProperty(kPending, true);
        QTimer::singleShot(300, receiver, [receiver] {
            receiver->setProperty(kPending, false);
            auto* x11 = qApp->nativeInterface<QNativeInterface::QX11Application>();
            QWindow* window = receiver->windowHandle();
            if (!x11 || !window || !window->transientParent() || !receiver->isVisible()) return;
            const xcb_window_t self = static_cast<xcb_window_t>(receiver->winId());
            xcb_delete_property(x11->connection(), self, XCB_ATOM_WM_TRANSIENT_FOR);
            xcb_flush(x11->connection());
            // A moment apart, or the window manager reads only the final value and sees no change.
            QTimer::singleShot(200, receiver, [receiver] {
                auto* x11 = qApp->nativeInterface<QNativeInterface::QX11Application>();
                QWindow* window = receiver->windowHandle();
                if (!x11 || !window || !window->transientParent()) return;
                const xcb_window_t above = static_cast<xcb_window_t>(window->transientParent()->winId());
                xcb_change_property(x11->connection(), XCB_PROP_MODE_REPLACE, static_cast<xcb_window_t>(receiver->winId()),
                                    XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 32, 1, &above);
                xcb_flush(x11->connection());
            });
        });
    }
};
}  // namespace
#endif

int main(int argc, char** argv) {
    // A restart for a saved layout: wait for the copy that started this one to finish saving and go.
#ifdef _WIN32
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--after-pid") != 0) continue;
        if (HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(std::strtoul(argv[i + 1], nullptr, 10)))) {
            WaitForSingleObject(old, 15000);
            CloseHandle(old);
        }
    }
#endif
    // One copy at a time (2026-09-25): two copies of the program would both try to run the same radio, sound cards and
    // PTT/TX logic, with each one sending its own commands and audio to the Hermes Lite 2 - a real risk of unwanted
    // transmitting. The second copy tells the operator and exits. Developer tools that start a helper copy on purpose
    // (HL2_ALLOW_MULTIPLE_INSTANCES, HL2_GRAB_WINDOW, HL2_TOOLTIP_AUDIT) are exempt.
#ifdef _WIN32
    if (!qEnvironmentVariableIsSet("HL2_ALLOW_MULTIPLE_INSTANCES") && !qEnvironmentVariableIsSet("HL2_GRAB_WINDOW") &&
        !qEnvironmentVariableIsSet("HL2_TOOLTIP_AUDIT")) {
        static HANDLE instanceMutex = CreateMutexW(nullptr, FALSE, L"Local\\68CT080.TransmissionOneSDR.SingleInstance");
        if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            // Bring the running copy to the front if we can find its window, then explain.
            struct Finder {
                static BOOL CALLBACK Visit(HWND hwnd, LPARAM found) {
                    wchar_t title[256] = {};
                    GetWindowTextW(hwnd, title, 255);
                    if (IsWindowVisible(hwnd) && wcsncmp(title, L"Transmission One SDR", 20) == 0) {
                        *reinterpret_cast<HWND*>(found) = hwnd;
                        return FALSE;
                    }
                    return TRUE;
                }
            };
            HWND existing = nullptr;
            EnumWindows(&Finder::Visit, reinterpret_cast<LPARAM>(&existing));
            if (existing) {
                if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
                SetForegroundWindow(existing);
            }
            MessageBoxW(nullptr,
                        L"Transmission One SDR is already running.\n\nOnly one copy can control the radio at a time. "
                        L"Use the window that is already open (check the taskbar), or close it first.",
                        L"Transmission One SDR", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
    }
#else
    // Linux: the same one-copy rule, held by a lock file that is freed when the program ends, however it ends.
    static QLockFile instanceLock(QDir::tempPath() + QStringLiteral("/TransmissionOneSDR-%1.lock").arg(getuid()));
    instanceLock.setStaleLockTime(0);
    if (!qEnvironmentVariableIsSet("HL2_ALLOW_MULTIPLE_INSTANCES") && !qEnvironmentVariableIsSet("HL2_GRAB_WINDOW") &&
        !qEnvironmentVariableIsSet("HL2_TOOLTIP_AUDIT") && !instanceLock.tryLock(100)) {
        QApplication second(argc, argv);
        QMessageBox::information(nullptr, QStringLiteral("Transmission One SDR"),
                                 QStringLiteral("Transmission One SDR is already running.\n\nOnly one copy can control the radio at a time."));
        return 0;
    }
#endif

    // Real bug found live, 2026-09-10 (user: "spectrum is back but now
    // the audio has stopped working" - RX audio specifically, right
    // after QtWebEngine's own multi-hour build finally finished and the
    // Weather Radar overlay started embedding a real Windy page).
    // WasapiPlayer's own real EXCLUSIVE-mode WASAPI open
    // (wasapi_player.cpp) can only succeed if NO other process is using
    // the default output device at all - Chromium's own audio service
    // (spun up by QtWebEngineProcess.exe the moment ANY page loads, even
    // one with no sound of its own like Windy's embed) opens that same
    // device the instant it starts, which is exactly the kind of silent
    // contention that would block HL2's own exclusive-mode request.
    // Set BEFORE QApplication/QWebEngineView ever exist - QtWebEngine
    // reads this env var once, at its own lazy first-use init, but
    // setting it this early is the standard, always-safe convention.
    // The Weather Radar map has no legitimate use for ANY audio (Windy's
    // embed is silent), so disabling Chromium's whole audio pipeline
    // outright costs nothing and removes this entire conflict class
    // rather than trying to time/reorder device opens against it.
    //
    // Real follow-on bug found live, 2026-09-10 (user: "spectrum scope
    // is just blank" - confirmed via screenshot: the GPU-accelerated
    // Spectrum trace panel specifically renders solid black, no grid, no
    // trace, no frequency labels, while the waterfall/Coverage Map below
    // it - a different rendering path - still worked fine). Same real
    // mechanism as the audio conflict above, one layer up the stack:
    // this user's own real settings have useOpenGLRenderer=true (the
    // GPU-accelerated spectrum path, OpenGLSpectrumRenderer), and
    // Chromium spins up its OWN GPU process the moment any QWebEngineView
    // actually loads a page - a well-documented source of GPU-context/
    // driver-level contention with a host app's own separate OpenGL
    // rendering, especially on the SAME physical GPU. Reproduced directly
    // against the real installed build (not just theorized): the Spectrum
    // panel was blank while Weather Radar/Coverage Map's own overlay
    // rendered correctly - i.e. this app's own GL contexts other than the
    // spectrum trace's were fine, pointing specifically at
    // OpenGLSpectrumRenderer's own GL state getting disrupted once
    // Chromium's GPU process came up.
    //
    // --disable-gpu (full disable) was tried first and reverted - fixed
    // the spectrum but broke Windy's own page rendering (confirmed live:
    // blank white page even after a long wait) - this Qt/Chromium build
    // apparently has no working software-GL fallback (SwiftShader) to
    // paint with once real GPU access is fully removed.
    // --disable-gpu-compositing is the lighter-touch fix used instead -
    // Chromium keeps GPU access for page decode/raster (so it can still
    // actually paint Windy's map) but skips the specific GPU-COMPOSITING
    // step, which is the actual point of contention with this app's own
    // OpenGLSpectrumRenderer context.
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--mute-audio --disable-audio-input --disable-gpu-compositing");

    // Installed before anything else - see NvidiaDriverPresentThreadCrashFilter's
    // own remarks just above for the full reasoning. 1 = call this handler
    // first, ahead of any other vectored handler (there are none registered
    // elsewhere in this app), so it always gets first look at the specific
    // known-bad instruction before Windows' own default unhandled-exception
    // path (which would otherwise tear down the whole process) ever runs.
#ifdef _WIN32
    g_mainThreadId = GetCurrentThreadId();  // main() always runs on the real GUI thread
    AddVectoredExceptionHandler(1, NvidiaDriverPresentThreadCrashFilter);
    SetUnhandledExceptionFilter(UnhandledCrashLogFilter);
#endif

#ifdef _WIN32
    qInstallMessageHandler(DiagnosticMessageHandler);  // TEMPORARY, see its own remarks above
#endif

#ifdef __linux__
    // The desktop's own colour and file pickers can open where they cannot be seen or used, leaving the program waiting behind
    // them with nothing that responds (2026-12-26, the spectrum gradient's colour picker). Qt's own stay with their window.
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
#endif
#ifdef __GLIBC__
    // With a GPU view, Qt takes a fresh copy of the whole window on every redraw (33 MB at 4K). glibc handed that memory back
    // to the system each time, so every redraw faulted it in again: about 190,000 page faults a second and 43 ms a redraw on a
    // 4K Radeon 680M, against 16 ms once the memory is kept for reuse (measured 2026-12-27).
    mallopt(M_MMAP_THRESHOLD, 128 * 1024 * 1024);
    mallopt(M_TRIM_THRESHOLD, 256 * 1024 * 1024);
    mallopt(M_TOP_PAD, 128 * 1024 * 1024);
#endif
    QApplication app(argc, argv);
#ifndef Q_OS_WIN
    // A window with a GPU view is copied whole on every redraw, so redraws are gathered (frame_pacer.hpp).
    app.installEventFilter(new FramePacer(&app));
#ifdef Q_OS_LINUX
    app.installEventFilter(new InFrontOfReceivers(&app));
#endif
    // Windows hands the app a dark palette; here a few plain dialogs would otherwise come up white.
    QPalette dark;
    for (const auto& [role, colour] : {std::pair{QPalette::Window, 0x0d0e11}, {QPalette::WindowText, 0xe6e6e6}, {QPalette::Base, 0x141519},
             {QPalette::AlternateBase, 0x1a1c21}, {QPalette::Text, 0xe6e6e6}, {QPalette::Button, 0x1f2127}, {QPalette::ButtonText, 0xe6e6e6},
             {QPalette::ToolTipBase, 0x1f2127}, {QPalette::ToolTipText, 0xe6e6e6}, {QPalette::PlaceholderText, 0x8a8d93}})
        dark.setColor(role, QColor(colour));
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) dark.setColor(QPalette::Disabled, role, QColor(0x6b6e74));
    app.setPalette(dark);
#endif
#ifdef Q_OS_LINUX
    FreezeRecorder freezeRecorder;   // declared before the window, so it still watches while that closes
#endif
    // No vertical scroll bars anywhere (user, 2026-10-30): every scrolling list, table, text box and panel is moved with the mouse wheel instead (a hidden
    // scroll bar still scrolls). Done as each scroll area is first shown. Drop-down list popups are left alone.
    class HideVerticalScrollBars : public QObject {
    public:
        using QObject::QObject;
        bool eventFilter(QObject* watched, QEvent* event) override {
            if (event->type() == QEvent::Show) {
                auto* area = qobject_cast<QAbstractScrollArea*>(watched);
                if (area && area->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff
                    && !(area->parent() && QByteArray(area->parent()->metaObject()->className()) == "QComboBoxPrivateContainer"))
                    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            }
            return QObject::eventFilter(watched, event);
        }
    };
    app.installEventFilter(new HideVerticalScrollBars(&app));
    hl2::gui::InstallTooltipCatalog(&app); // hover help for every control - see tooltip_catalog.hpp
    hl2::gui::InstallAccessibilitySupport(&app); // names for screen readers, readable frequency display - see accessibility_auto_namer.hpp
    // Org renamed 2026-10-03 from "68CT080" (user: "folders labeled 68CT080...
    // should now reflect the app name") - matches ApplicationName below, same
    // as ApplicationName's own 2026-09-22 rename, and for the same reason:
    // every %APPDATA%/registry path this app ever creates is derived from
    // these two strings (QStandardPaths::AppDataLocation, QSettings()'s
    // default constructor) - see MigrateSettingsFromOldAppName's own remarks
    // for why that's safe without losing existing settings.
    QCoreApplication::setOrganizationName("Transmission One SDR");
    QCoreApplication::setApplicationName("Transmission One SDR");

    MigrateSettingsFromOldAppName();
    SeedDefaultSettingsOnFirstLaunch();
    {   // The installer's "reset the window layout and HUDs" choice: done before any window reads where it was (see window_reset.hpp).
        QSettings settings;
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(folder);
        QSettings backup(folder + "/window_layout_before_reset.ini", QSettings::IniFormat);
        hl2::gui::ApplyRequestedWindowReset(settings, &backup);
        QSettings noiseBackup(folder + "/noise_settings_before_reset.ini", QSettings::IniFormat);
        hl2::gui::ApplyRequestedNoiseReset(settings, &noiseBackup);
        hl2::gui::RunLayoutRequest(settings);   // a saved layout to record or to put back (saved_layouts.hpp)
    }

    // Wisdom cache directory computed at RUNTIME, not baked in at compile
    // time - the old WDSP_WISDOM_DIR define pointed at this dev machine's
    // own build tree (CMAKE_BINARY_DIR), which doesn't exist on an end
    // user's machine after a real install (the installer deliberately
    // ships no wisdom files, see root CMakeLists.txt's own CPack remarks -
    // every fresh install must regenerate its own cache). AppDataLocation
    // resolves to the same per-user AppData root QSettings already uses
    // (organization/application name set just above), guaranteed to exist
    // and be writable regardless of where hl2_gui.exe itself is installed.
    QString wisdomDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/wisdom/";
    QDir().mkpath(wisdomDir);
    const std::string wisdomPath = wisdomDir.toStdString();
    if (hl2::wdsp::WisdomSaved(wisdomPath)) {
        hl2::wdsp::LoadOrCreateWisdom(wisdomPath);
    } else {   // a first start: this takes a while, so say what is happening
        hl2::gui::RunWithSetupNotice(
            "Transmission One SDR - first start",
            "Setting up the signal processing for this computer. This happens once and can take several minutes; the program opens by "
            "itself when it is done. A second, black window shows the same work: please leave it open, as closing it stops the program.",
            [&wisdomPath] { hl2::wdsp::LoadOrCreateWisdom(wisdomPath); },
            [] { return QString::fromStdString(hl2::wdsp::WisdomStatus()); });
    }

    for (int slot = 0; slot < 2; ++slot) {   // the operator's own neural noise reduction model files, if any
        const QString file = QSettings().value(QString("nnr/modelFile%1").arg(slot)).toString();
        if (!file.isEmpty()) hl2::wdsp::SetNeuralNoiseReductionModelFile(slot, file.toLocal8Bit().toStdString());
    }
    hl2::wdsp::StartFilterCache(wisdomPath);   // filters already worked out are reused, this run and the next

    const QString gpuAutoNote = AutoOptimizeGpuOnce();
    QString gpuSafetyNote = ApplyGpuSafety();   // checked after the automatic choice, so a card that cannot render is switched straight back off
    if (gpuSafetyNote.isEmpty()) gpuSafetyNote = gpuAutoNote;
    // The installer's "set up a Loupedeck CT" choice (see loupedeck_setup.hpp): the settings go in before the main window, so that
    // it opens with the CT's MIDI actions and TCI settings already in place; the message follows once the window is up.
    QString loupedeckProfile, loupedeckPlugin, loupedeckMessage;
    {
        QSettings request(R"(HKEY_CURRENT_USER\Software\Transmission One SDR Installer)", QSettings::NativeFormat);
        if (request.value("loupedeckSetup", 0).toInt() == 1) {
            QStringList bandNames;
            for (const auto& band : hl2::gui::kBands) bandNames << band.Name;
            QSettings settings;
            const auto plan = hl2::gui::PrepareLoupedeckSetup(
                QCoreApplication::applicationDirPath() + "/loupedeck",
                QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Logi/LogiPluginService", settings, bandNames);
            if (plan.softwareFound) request.remove("loupedeckSetup");   // otherwise it is tried again at the next start
            loupedeckMessage = hl2::gui::LoupedeckSetupMessage(plan);
            loupedeckPlugin = plan.pluginPackage;
            loupedeckProfile = plan.profilePackage;
        }
    }
    hl2::gui::MainWindow window;
    window.show();
#ifndef _WIN32
    new hl2::gui::DeviceWatch(&window);
#endif
    new hl2::gui::FrontGuard(&window);   // HUDs and the like never lie over a menu, or over Settings and other windows in use
    if (!loupedeckMessage.isEmpty()) {   // before the other start-up notices are timed, so two dialogs never stack
        QMessageBox::information(&window, "Loupedeck CT set-up", loupedeckMessage);
        // Opening these hands them to the Loupedeck software, which installs them itself.
        if (!loupedeckPlugin.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(loupedeckPlugin));
    }
    if (!loupedeckProfile.isEmpty()) {   // after the dial screens the profile uses have had time to install
        QTimer::singleShot(12000, &window, [loupedeckProfile] { QDesktopServices::openUrl(QUrl::fromLocalFile(loupedeckProfile)); });
    }
    // First-run set-up wizard: after the graphics notice (if any) so the two never stack, and only on a fresh install.
    if (!gpuSafetyNote.isEmpty()) {
        // The notice first; the wizard follows only after it has been dismissed, so two dialogs never stack.
        QTimer::singleShot(1500, &window, [&window, gpuSafetyNote] {
            QMessageBox::information(&window, "Graphics", gpuSafetyNote);
            window.ApplyDigitalSetupsAtStart();
            window.MaybeShowFirstRunWizard();
            window.MaybeShowWhatsNew();
        });
    } else {
        QTimer::singleShot(2500, &window, [&window] { window.ApplyDigitalSetupsAtStart(); window.MaybeShowFirstRunWizard(); window.MaybeShowWhatsNew(); });
    }
    // The spoken welcome, once the window is up (not while a developer aid is driving the app).
    if (!qEnvironmentVariableIsSet("HL2_TOOLTIP_AUDIT") && !qEnvironmentVariableIsSet("HL2_GRAB_WINDOW") && !qEnvironmentVariableIsSet("HL2_GRAB_EQ_STYLES")) {
        QTimer::singleShot(4000, &window, [&window] { window.SpeakWelcome(); });
    }

    // Developer aid: HL2_TOOLTIP_AUDIT=<file> opens every window from the View menu, then lists the controls that
    // still have no tooltip (see WriteTooltipAudit) and quits.
    if (qEnvironmentVariableIsSet("HL2_TOOLTIP_AUDIT")) {
        const QString auditPath = qEnvironmentVariable("HL2_TOOLTIP_AUDIT");
        QTimer::singleShot(6000, &window, [&window, auditPath] {
            for (QAction* menuAction : window.menuBar()->actions()) {
                if (menuAction->text().remove('&') != "View" || !menuAction->menu()) continue;
                for (QAction* item : hl2::gui::ViewMenuEntries(menuAction->menu())) {
                    if (!item->isCheckable() && !item->text().startsWith("Zero beat") && !item->text().startsWith("Spot to")) item->trigger();   // only open windows: never flip a switch
                }
            }
            // Settings > Display > Custom Meters builds its controls only when first shown.
            window.ShowSettingsLink({QString(), {"Display", "Custom Meters"}, QString()});
            QTimer::singleShot(6000, &window, [auditPath] {
                hl2::gui::WriteTooltipAudit(auditPath);
                WriteWindowSizeReport(auditPath + ".sizes.txt");
                if (qEnvironmentVariableIsSet("HL2_GRAB_ALL")) SaveAllWindowPictures(qEnvironmentVariable("HL2_GRAB_ALL"));
                QCoreApplication::quit();
            });
        });
    }

    // Developer aid: HL2_GRAB_EQ_STYLES=<folder> draws every EqStyleWidget look (flat and gradient) with sample band gains, using stand-in spin
    // boxes (no real setting is read or written), saves a picture of each and quits.
    if (qEnvironmentVariableIsSet("HL2_GRAB_EQ_STYLES")) {
        const QString dir = qEnvironmentVariable("HL2_GRAB_EQ_STYLES");
        QTimer::singleShot(1500, &window, [dir] {
            int sample[10] = {6, 0, -1, -1, -2, -3, 0, -3, -4, 6};
            if (qEnvironmentVariableIsSet("HL2_GRAB_EQ_GAINS")) {
                const QStringList parts = qEnvironmentVariable("HL2_GRAB_EQ_GAINS").split(',');
                for (int i = 0; i < 10 && i < parts.size(); ++i) sample[i] = parts[i].toInt();
            }
            std::vector<QSpinBox*> spins;
            QWidget holder;
            for (int i = 0; i < 10; ++i) {
                auto* spin = new QSpinBox(&holder);
                spin->setRange(-20, 20);
                spin->setValue(sample[i]);
                spins.push_back(spin);
            }
            for (int gradient = 0; gradient < 2; ++gradient) {
                for (int s = 0; s < hl2::gui::EqStyleWidget::kStyleCount; ++s) {
                    hl2::gui::EqStyleWidget view;
                    view.resize(640, 320);
                    view.SetFrequencies({32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000});
                    view.SetSpins(spins);
                    view.SetStyle(static_cast<hl2::gui::EqStyleWidget::Style>(s));
                    view.SetGradientFills(gradient != 0);
                    if (qEnvironmentVariableIsSet("HL2_GRAB_EQ_ANIMATE")) {
                        // Animated look: a made-up speech-shaped level per band, shown for a moment so the glide and levels have run.
                        view.SetLevelSource([] { return std::vector<double>{-60, -48, -40, -34, -38, -44, -52, -58, -70, -80}; }, [](bool) {});
                        view.SetAnimate(true);
                        view.show();
                        QElapsedTimer settle;
                        settle.start();
                        while (settle.elapsed() < 400) QCoreApplication::processEvents();
                    }
                    view.grab().save(QString("%1/eq_%2_%3.png").arg(dir).arg(QChar('A' + s)).arg(gradient ? "gradient" : "flat"));
                }
            }
            QCoreApplication::quit();
        });
    }

    // Developer aid: HL2_GRAB_WINDOW="<View menu item>|<title fragment>|<file.png>" opens that window from the View menu,
    // saves a picture of it (rendered by Qt itself, so no screen capture is involved) and quits. Used for documentation.
    if (qEnvironmentVariableIsSet("HL2_GRAB_WINDOW")) {
        const QStringList parts = qEnvironmentVariable("HL2_GRAB_WINDOW").split('|');
        if (parts.size() == 3) {
            QTimer::singleShot(6000, &window, [&window, parts] {
                for (QAction* menuAction : window.menuBar()->actions()) {
                    if (menuAction->text().remove('&') != "View" || !menuAction->menu()) continue;
                    for (QAction* item : hl2::gui::ViewMenuEntries(menuAction->menu())) {
                        if (item->text().remove('&') == parts[0]) item->trigger();
                    }
                }
                // HL2_GRAB_BGIMAGE=<picture> shows that picture behind both spectrums for this run only (nothing is saved), to check the drawing.
                if (qEnvironmentVariableIsSet("HL2_GRAB_BGIMAGE")) {
                    qApp->setProperty("SpectrumBgImagePath", qEnvironmentVariable("HL2_GRAB_BGIMAGE"));
                    qApp->setProperty("SpectrumBgImagePathRx2", qEnvironmentVariable("HL2_GRAB_BGIMAGE"));
                    qApp->setProperty("SpectrumBgImageOpacity", 70);
                    qApp->setProperty("SpectrumBgImageOpacityRx2", 70);
                }
                // HL2_GRAB_3D="<style index>,<camera index>" switches RX1's 3D terrain on with that style and camera for this run
                // only (the settings it changes are saved like any other change, so use it on a throw-away profile).
                if (qEnvironmentVariableIsSet("HL2_GRAB_3D")) {
                    const QStringList picks = qEnvironmentVariable("HL2_GRAB_3D").split(',');
                    for (QWidget* top : QApplication::topLevelWidgets()) {
                        for (QCheckBox* box : top->findChildren<QCheckBox*>()) {
                            if (box->text() == "RX1 3D Waterfall (experimental)") box->setChecked(true);
                        }
                        for (QComboBox* combo : top->findChildren<QComboBox*>()) {
                            if (picks.size() == 2 && combo->findText("Holographic") >= 0 && combo->objectName().isEmpty() && combo->count() == 3) combo->setCurrentIndex(picks[0].toInt());
                            if (picks.size() == 2 && combo->findText("Overhead") >= 0 && combo->count() == 3) combo->setCurrentIndex(picks[1].toInt());
                        }
                    }
                }
                // HL2_GRAB_SIZE="WxH" resizes the window being grabbed first (to see a layout at another screen shape).
                if (qEnvironmentVariableIsSet("HL2_GRAB_SIZE")) {
                    const QStringList size = qEnvironmentVariable("HL2_GRAB_SIZE").split('x');
                    if (size.size() == 2) {
                        for (QWidget* top : QApplication::topLevelWidgets()) {
                            if (top->isVisible() && top->windowTitle().contains(parts[1])) top->resize(size[0].toInt(), size[1].toInt());
                        }
                    }
                }
                // HL2_GRAB_TAB="Receive/RX" selects that chain of tabs (outer first) in the window before the picture is taken.
                if (qEnvironmentVariableIsSet("HL2_GRAB_TAB")) {
                    for (QWidget* top : QApplication::topLevelWidgets()) {
                        if (!top->isVisible() || !top->windowTitle().contains(parts[1])) continue;
                        for (const QString& title : qEnvironmentVariable("HL2_GRAB_TAB").split('/')) {
                            for (QTabWidget* tabWidget : top->findChildren<QTabWidget*>()) {
                                for (int i = 0; i < tabWidget->count(); ++i) {
                                    if (tabWidget->tabText(i) == title) tabWidget->setCurrentIndex(i);
                                }
                            }
                        }
                    }
                }
                // HL2_GRAB_SEARCH="word" types that into the Settings search box (so the jump to the match can be checked).
                if (qEnvironmentVariableIsSet("HL2_GRAB_SEARCH")) {
                    for (QWidget* top : QApplication::topLevelWidgets()) {
                        if (!top->isVisible() || !top->windowTitle().contains(parts[1])) continue;
                        for (QLineEdit* edit : top->findChildren<QLineEdit*>()) {
                            if (edit->accessibleName() == "Search settings") edit->setText(qEnvironmentVariable("HL2_GRAB_SEARCH"));
                        }
                    }
                }
                QTimer::singleShot(3000, &window, [parts] {
                    for (QWidget* top : QApplication::topLevelWidgets()) {
                        if (top->isVisible() && top->windowTitle().contains(parts[1])) top->grab().save(parts[2]);
                    }
                    QCoreApplication::quit();
                });
            });
        }
    }

    const int exitCode = app.exec();
    hl2::wdsp::SaveFilterCache();
    return exitCode;
}
