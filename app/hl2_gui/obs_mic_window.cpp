#include "window_placement.hpp"
#include "window_options_menu.hpp"
#include "obs_mic_window.hpp"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>
#endif

#include "obs_mic.hpp"

namespace hl2::gui {

namespace {

QString PasswordFile() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + "/obs_key.dat";
}

#ifdef _WIN32
constexpr const char* kEntropy = "Transmission One SDR OBS password";

bool Protect(const QByteArray& plain, QByteArray& blob) {
    DATA_BLOB in{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plain.constData()))};
    DATA_BLOB entropy{static_cast<DWORD>(std::char_traits<char>::length(kEntropy)), reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy))};
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"OBS password", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    blob = QByteArray(reinterpret_cast<const char*>(out.pbData), static_cast<qsizetype>(out.cbData));
    LocalFree(out.pbData);
    return true;
}

bool Unprotect(const QByteArray& blob, QByteArray& plain) {
    DATA_BLOB in{static_cast<DWORD>(blob.size()), reinterpret_cast<BYTE*>(const_cast<char*>(blob.constData()))};
    DATA_BLOB entropy{static_cast<DWORD>(std::char_traits<char>::length(kEntropy)), reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy))};
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    plain = QByteArray(reinterpret_cast<const char*>(out.pbData), static_cast<qsizetype>(out.cbData));
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}
#endif

}  // namespace

QString ObsMicWindow::StoredPassword() {
#ifdef _WIN32
    QFile file(PasswordFile());
    if (!file.open(QIODevice::ReadOnly)) return {};
    QByteArray plain;
    if (!Unprotect(QByteArray::fromHex(file.readAll().trimmed()), plain)) return {};   // another user's file, or damaged: no password
    return QString::fromUtf8(plain);
#else
    return {};
#endif
}

bool ObsMicWindow::StorePassword(const QString& password, QString* error) {
#ifdef _WIN32
    if (password.isEmpty()) {
        QFile::remove(PasswordFile());
        return true;
    }
    QByteArray blob;
    if (!Protect(password.toUtf8(), blob)) {
        if (error) *error = "Windows could not encrypt the password";
        return false;
    }
    QFile file(PasswordFile());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = "the password file could not be written";
        return false;
    }
    file.write(blob.toHex());
    return true;
#else
    if (error) *error = "saving the password is not available on Linux yet";
    return false;
#endif
}

ObsMicWindow::ObsMicWindow(ObsMic& obs, QWidget* parent) : QWidget(parent), _obs(obs) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true});   // right-click: this window's tick boxes and drop-downs
    setWindowTitle("OBS microphone");
    setWindowFlags(Qt::Window);
    RememberPlacement(this, "obsMicWindow/geometry");   // the same place, on the same screen, next time
    auto* root = new QVBoxLayout(this);
    auto* intro = new QLabel(
        "Keeps a microphone in OBS Studio muted until you key up: the mic opens when you transmit and closes a moment after you stop, so your stream does not carry the room while you listen. "
        "In OBS turn on Tools > WebSocket Server Settings > Enable WebSocket server, then enter the same port and password here.", this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* form = new QFormLayout();
    _enabled = new QCheckBox("Control the microphone in OBS", this);
    _enabled->setObjectName("obsEnabled");
    _host = new QLineEdit(this);
    _host->setObjectName("obsHost");
    _port = new QSpinBox(this);
    _port->setObjectName("obsPort");
    _port->setRange(1, 65535);
    _password = new QLineEdit(this);
    _password->setObjectName("obsPassword");
    _password->setEchoMode(QLineEdit::Password);
    _password->setPlaceholderText("(none)");
    _input = new QLineEdit(this);
    _input->setObjectName("obsInput");
    _input->setPlaceholderText("for example Mic/Aux");
    _hold = new QSpinBox(this);
    _hold->setObjectName("obsHold");
    _hold->setRange(0, 5000);
    _hold->setSingleStep(100);
    _hold->setSuffix(" ms");
    form->addRow(_enabled);
    form->addRow("OBS address", _host);
    form->addRow("Port", _port);
    form->addRow("Password", _password);
    form->addRow("Microphone input", _input);
    form->addRow("Stay open after unkey", _hold);
    root->addLayout(form);

    _status = new QLabel(this);
    _status->setObjectName("obsStatus");
    _status->setWordWrap(true);
    root->addWidget(_status);

    auto* buttons = new QHBoxLayout();
    auto* save = new QPushButton("Save and connect", this);
    save->setObjectName("obsSave");
    auto* test = new QPushButton("Test: open the mic for 2 seconds", this);
    test->setObjectName("obsTest");
    auto* close = new QPushButton("Close", this);
    buttons->addWidget(save);
    buttons->addWidget(test);
    buttons->addStretch(1);
    buttons->addWidget(close);
    root->addLayout(buttons);

    const ObsMic::Settings now = ObsMic::Load();
    _enabled->setChecked(now.enabled);
    _host->setText(now.host);
    _port->setValue(now.port);
    _input->setText(now.input);
    _hold->setValue(now.holdMs);
    _password->setText(StoredPassword());
    _status->setText(_obs.Status());
    connect(&_obs, &ObsMic::StatusChanged, _status, &QLabel::setText);
    connect(save, &QPushButton::clicked, this, [this] {
        ObsMic::Settings s;
        s.enabled = _enabled->isChecked();
        s.host = _host->text().trimmed().isEmpty() ? QString("127.0.0.1") : _host->text().trimmed();
        s.port = _port->value();
        s.input = _input->text().trimmed();
        s.holdMs = _hold->value();
        ObsMic::Save(s);
        QString error;
        if (!StorePassword(_password->text(), &error)) _status->setText("The password could not be kept: " + error);
        _obs.Apply(s, _password->text());
    });
    connect(test, &QPushButton::clicked, this, [this] {
        if (!_obs.Connected()) return;
        _obs.SetKeyed(true);
        QTimer::singleShot(2000, &_obs, [obs = &_obs] { obs->SetKeyed(false); });
    });
    connect(close, &QPushButton::clicked, this, &QWidget::close);
}

}  // namespace hl2::gui
