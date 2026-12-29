#include "system_info_dialog.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QList>
#include <QPushButton>
#include <QScreen>
#include <QSysInfo>
#include <QThread>
#include <QVBoxLayout>

#include "gpu_detection.hpp"
#include "theme.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace hl2::gui {

namespace {

#ifdef _WIN32
QString RegistryString(HKEY root, const wchar_t* subKey, const wchar_t* name) {
    wchar_t buffer[512] = {};
    DWORD size = sizeof(buffer);
    if (RegGetValueW(root, subKey, name, RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS) return {};
    return QString::fromWCharArray(buffer).trimmed();
}

QString RegistryDword(HKEY root, const wchar_t* subKey, const wchar_t* name) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(root, subKey, name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS) return {};
    return QString::number(value);
}
#endif

QString Gigabytes(unsigned long long bytes) { return QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 1) + " GB"; }

struct Row {
    QString label;
    QString value;
};

QList<Row> CollectRows() {
    QList<Row> rows;
    rows << Row{"Device name", QSysInfo::machineHostName()};

#ifdef _WIN32
    const QString maker = RegistryString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemManufacturer");
    const QString model = RegistryString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName");
    if (!maker.isEmpty() || !model.isEmpty()) rows << Row{"Manufacturer and model", (maker + " " + model).trimmed()};
    const QString bios = RegistryString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BIOSVersion");
    if (!bios.isEmpty()) rows << Row{"BIOS", bios};

    QString cpu = RegistryString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
    const QString mhz = RegistryDword(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz");
    if (cpu.isEmpty()) cpu = "not reported";
    rows << Row{"Processor", cpu + (mhz.isEmpty() ? QString() : QString("  (%1 GHz)").arg(mhz.toDouble() / 1000.0, 0, 'f', 2))};
    rows << Row{"Logical processors", QString::number(QThread::idealThreadCount())};

    ULONGLONG installedKb = 0;
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    const bool haveMem = GlobalMemoryStatusEx(&mem) != 0;
    QString ram;
    if (GetPhysicallyInstalledSystemMemory(&installedKb) && installedKb > 0) {
        ram = Gigabytes(installedKb * 1024ull);
        if (haveMem) ram += "  (" + Gigabytes(mem.ullTotalPhys) + " usable)";
    } else if (haveMem) {
        ram = Gigabytes(mem.ullTotalPhys);
    }
    rows << Row{"Installed memory (RAM)", ram.isEmpty() ? QString("not reported") : ram};
#else
    rows << Row{"Processor", QSysInfo::currentCpuArchitecture()};
    rows << Row{"Logical processors", QString::number(QThread::idealThreadCount())};
#endif

    // Graphics: every real adapter (Windows always also lists its own software renderer, which is not a card).
    const GpuReport graphics = DetectGpus();
    int shown = 0;
    for (const auto& a : graphics.adapters) {
        if (a.isSoftware && graphics.hasRealAdapter) continue;
        QString text = QString::fromStdString(a.name);
        if (!a.driverVersion.empty()) text += ", driver " + QString::fromStdString(a.driverVersion);
        if (a.isSoftware) text += " - no graphics driver installed";
        else if (a.dedicatedVideoMemoryBytes > 0) text += ", " + Gigabytes(a.dedicatedVideoMemoryBytes) + " dedicated";
        if (!a.isSoftware && a.sharedSystemMemoryBytes > 0) text += ", " + Gigabytes(a.sharedSystemMemoryBytes) + " shared";
        if (!a.isSoftware) text += a.isIntegrated ? " (integrated)" : " (dedicated card)";
        rows << Row{shown == 0 ? QString("Graphics") : QString("Graphics %1").arg(shown + 1), text};
        ++shown;
    }
    if (shown == 0) rows << Row{"Graphics", "no adapter found"};
    rows << Row{"Direct3D 11", graphics.d3d11Hardware ? QString("hardware, feature level ") + QString::fromStdString(graphics.d3d11FeatureLevel)
                                                       : QString("not available")};

    rows << Row{"System type", QString("%1-bit operating system, %2 processor").arg(QSysInfo::WordSize).arg(QSysInfo::currentCpuArchitecture())};
    rows << Row{"Operating system", QSysInfo::prettyProductName()};
#ifdef _WIN32
    const wchar_t* ver = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    const QString version = RegistryString(HKEY_LOCAL_MACHINE, ver, L"DisplayVersion");
    const QString build = RegistryString(HKEY_LOCAL_MACHINE, ver, L"CurrentBuild");
    const QString revision = RegistryDword(HKEY_LOCAL_MACHINE, ver, L"UBR");
    if (!version.isEmpty()) rows << Row{"Windows version", version};
    if (!build.isEmpty()) rows << Row{"OS build", build + (revision.isEmpty() ? QString() : "." + revision)};
#else
    rows << Row{"Kernel", QSysInfo::kernelVersion()};
#endif

    int index = 0;
    for (QScreen* screen : QGuiApplication::screens()) {
        const QSize px = screen->size() * screen->devicePixelRatio();
        rows << Row{index == 0 ? QString("Display") : QString("Display %1").arg(index + 1),
                    QString("%1 x %2, %3 Hz, scale %4 percent%5")
                        .arg(px.width()).arg(px.height()).arg(screen->refreshRate(), 0, 'f', 0)
                        .arg(static_cast<int>(screen->devicePixelRatio() * 100))
                        .arg(screen == QGuiApplication::primaryScreen() ? QString(" (main)") : QString())};
        ++index;
    }
    return rows;
}

} // namespace

void ShowSystemInformation(QWidget* parent) {
    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("System information");
    MarkAsPanel(dialog);
    dialog->setStyleSheet(PanelStyleSheet());

    const QList<Row> rows = CollectRows();
    auto* layout = new QVBoxLayout(dialog);
    auto* heading = new QLabel("About this PC", dialog);
    QFont headingFont = heading->font();
    headingFont.setPointSize(headingFont.pointSize() + 4);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    QString plain;
    auto* grid = new QWidget(dialog);
    auto* gridLayout = new QVBoxLayout(grid);
    gridLayout->setContentsMargins(0, 4, 0, 4);
    gridLayout->setSpacing(6);
    for (const Row& row : rows) {
        auto* line = new QWidget(grid);
        auto* lineLayout = new QHBoxLayout(line);
        lineLayout->setContentsMargins(0, 0, 0, 0);
        auto* label = new QLabel(row.label, line);
        label->setMinimumWidth(190);
        label->setStyleSheet("color: #9a9a9e;");
        label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        auto* value = new QLabel(row.value, line);
        value->setWordWrap(true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lineLayout->addWidget(label);
        lineLayout->addWidget(value, 1);
        gridLayout->addWidget(line);
        plain += row.label + ": " + row.value + "\n";
    }
    layout->addWidget(grid);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* copy = new QPushButton("Copy to clipboard", dialog);
    QObject::connect(copy, &QPushButton::clicked, dialog, [plain] { QGuiApplication::clipboard()->setText(plain); });
    auto* close = new QPushButton("Close", dialog);
    QObject::connect(close, &QPushButton::clicked, dialog, &QDialog::accept);
    buttons->addWidget(copy);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    dialog->resize(640, dialog->sizeHint().height());
    dialog->show();
}

} // namespace hl2::gui
