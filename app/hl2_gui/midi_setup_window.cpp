#include "midi_setup_window.hpp"

#include <algorithm>
#include <map>
#include <tuple>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "hl2/midi/midi_controller.hpp"
#include "hl2/midi/midi_import.hpp"
#include "hl2/midi/thetis_commands.hpp"

namespace hl2::gui {

using hl2::midi::MidiCommandId;
using hl2::midi::MidiController;
using hl2::midi::MidiControlType;
using hl2::midi::MidiMapping;
using hl2::midi::MidiMessageType;

namespace {

enum Column { kName = 0, kMessage, kType, kCommand, kParameter, kColumns };

QString TypeText(MidiControlType type) {
    switch (type) {
    case MidiControlType::Button: return "Button";
    case MidiControlType::AbsoluteKnob: return "Knob or slider";
    case MidiControlType::RelativeWheel: return "Wheel";
    }
    return {};
}

QString MessageText(const MidiMapping& row) {
    return QString("%1 %2, channel %3")
        .arg(row.messageType == MidiMessageType::ControlChange ? "CC" : "Note")
        .arg(row.ccOrNote)
        .arg(row.channel + 1);
}

QString CommandText(const MidiMapping& row) {
    if (row.command != MidiCommandId::NotMapped) {
        const auto& info = hl2::midi::GetMidiCommandInfo(row.command);
        return QString("%1 - %2").arg(info.category, info.displayName);
    }
    if (row.thetisId > 0) {
        const auto* command = hl2::midi::FindThetisCommand(row.thetisId);
        return QString("%1 (not available in this app)").arg(command ? command->displayName : "Thetis command");
    }
    return "(no command yet)";
}

bool ThetisCommandIsAvailable(int thetisId) {
    return hl2::midi::FindThetisLink(thetisId) != nullptr;
}

struct CommandChoice {
    bool chosen = false;
    MidiCommandId command = MidiCommandId::NotMapped;
};

// The command list for one kind of control. Thetis commands without a matching feature are listed greyed out.
CommandChoice ChooseCommand(QWidget* parent, MidiControlType type, MidiCommandId current) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QString("Commands for a %1").arg(TypeText(type).toLower()));
    dialog.resize(520, 560);
    auto* layout = new QVBoxLayout(&dialog);
    auto* search = new QLineEdit(&dialog);
    search->setPlaceholderText("Type to search");
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    auto* list = new QListWidget(&dialog);
    layout->addWidget(list, 1);
    auto* showUnavailable = new QCheckBox("Also list the Thetis commands this app has no feature for", &dialog);
    layout->addWidget(showUnavailable);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);

    auto fill = [&] {
        list->clear();
        const QString wanted = search->text().trimmed();
        auto add = [&](const QString& text, int id, bool available) {
            if (!wanted.isEmpty() && !text.contains(wanted, Qt::CaseInsensitive)) return;
            auto* item = new QListWidgetItem(text, list);
            item->setData(Qt::UserRole, id);
            if (!available) item->setFlags(Qt::NoItemFlags);
            if (available && id == static_cast<int>(current)) list->setCurrentItem(item);
        };
        add("(nothing)", static_cast<int>(MidiCommandId::NotMapped), true);
        std::vector<std::pair<QString, int>> own;
        for (const auto& info : hl2::midi::AllMidiCommands()) {
            if (info.id == MidiCommandId::NotMapped || info.type != type) continue;
            own.emplace_back(QString("%1 - %2").arg(info.category, info.displayName), static_cast<int>(info.id));
        }
        std::sort(own.begin(), own.end());
        for (const auto& [text, id] : own) add(text, id, true);
        if (showUnavailable->isChecked()) {
            for (const auto& command : hl2::midi::ThetisCommands()) {
                if (command.type != type || ThetisCommandIsAvailable(command.id)) continue;
                add(QString("Not available - %1").arg(command.displayName), -1, false);
            }
        }
    };
    QObject::connect(search, &QLineEdit::textChanged, &dialog, [&] { fill(); });
    QObject::connect(showUnavailable, &QCheckBox::toggled, &dialog, [&] { fill(); });
    QObject::connect(list, &QListWidget::itemDoubleClicked, &dialog, [&](QListWidgetItem* item) {
        if (item->flags() & Qt::ItemIsEnabled) dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    fill();

    CommandChoice choice;
    if (dialog.exec() != QDialog::Accepted || !list->currentItem() || !(list->currentItem()->flags() & Qt::ItemIsEnabled)) return choice;
    choice.chosen = true;
    choice.command = static_cast<MidiCommandId>(list->currentItem()->data(Qt::UserRole).toInt());
    return choice;
}

} // namespace

// One controller's tab.
class MidiDevicePage : public QWidget {
public:
    MidiDevicePage(MidiController* midi, QString device, const QStringList& bandNames, QWidget* parent)
        : QWidget(parent), _midi(midi), _device(std::move(device)), _bandNames(bandNames) {
        BuildUi();
        ReloadRows();
        ShowStatus();
        connect(_midi, &MidiController::devicesChanged, this, [this] { ShowStatus(); });
        connect(_midi, &MidiController::messageLearned, this,
                [this](const QString& name, int channel, MidiMessageType type, int number, int value) {
                    Learned(name, channel, type, number, value);
                });
    }

    [[nodiscard]] const QString& Device() const { return _device; }

    void StopLearning() {
        if (_learnButton->isChecked()) _learnButton->setChecked(false);
    }

private:
    void BuildUi() {
        auto* layout = new QVBoxLayout(this);

        auto* top = new QHBoxLayout();
        _useCheck = new QCheckBox("Use this controller", this);
        _useCheck->setToolTip("The app reads this controller, and opens it again each time it starts.");
        {
            const QString base = hl2::midi::BaseDeviceName(_device);
            const QStringList chosen = MidiController::ChosenDevices();
            _useCheck->setChecked(std::any_of(chosen.begin(), chosen.end(),
                                              [&](const QString& n) { return hl2::midi::BaseDeviceName(n) == base; }));
        }
        connect(_useCheck, &QCheckBox::toggled, this, [this](bool on) {
            if (!on) StopLearning();
            _midi->SetDeviceChosen(_device, on);
            ShowStatus();
        });
        top->addWidget(_useCheck);
        _status = new QLabel(this);
        top->addWidget(_status, 1);
        layout->addLayout(top);

        auto* actions = new QHBoxLayout();
        _learnButton = new QPushButton("Learn controls", this);
        _learnButton->setCheckable(true);
        _learnButton->setToolTip("While this is on, move or press each control to add it to the list. No control does anything while learning.");
        connect(_learnButton, &QPushButton::toggled, this, [this](bool on) {
            if (on && !_midi->IsOpen(_device)) {
                const QSignalBlocker blocker(_learnButton);
                _learnButton->setChecked(false);
                _hint->setText("Tick \"Use this controller\" first (it must be plugged in and not in use by another program).");
                return;
            }
            _midi->SetLearning(on);
            _samples.clear();
            _learnButton->setText(on ? "Stop learning" : "Learn controls");
            _hint->setText(on ? "Learning: move or press a control. Turn a knob or wheel both ways so its kind is recognised. "
                                "No control does anything until you stop."
                              : "Select a control, then choose its command.");
        });
        actions->addWidget(_learnButton);
        auto* commandButton = new QPushButton("Choose command...", this);
        commandButton->setToolTip("Chooses what the selected control does. Double-clicking its row does the same.");
        connect(commandButton, &QPushButton::clicked, this, [this] { ChooseForSelected(); });
        actions->addWidget(commandButton);
        auto* removeButton = new QPushButton("Remove control", this);
        removeButton->setToolTip("Takes the selected control out of the list.");
        connect(removeButton, &QPushButton::clicked, this, [this] {
            const int row = SelectedRow();
            if (row < 0) return;
            _rows.erase(_rows.begin() + row);
            _samples.clear();
            Commit();
            FillTable(std::min(row, static_cast<int>(_rows.size()) - 1));
        });
        actions->addWidget(removeButton);
        actions->addStretch();
        layout->addLayout(actions);

        _hint = new QLabel("Select a control, then choose its command.", this);
        _hint->setWordWrap(true);
        layout->addWidget(_hint);

        _table = new QTableWidget(0, kColumns, this);
        _table->setHorizontalHeaderLabels({"Control name", "MIDI message", "Kind of control", "Command", "Number"});
        _table->setSelectionBehavior(QAbstractItemView::SelectRows);
        _table->setSelectionMode(QAbstractItemView::SingleSelection);
        _table->verticalHeader()->setVisible(false);
        _table->horizontalHeader()->setSectionResizeMode(kCommand, QHeaderView::Stretch);
        _table->setColumnWidth(kName, 150);
        _table->setColumnWidth(kMessage, 150);
        _table->setColumnWidth(kType, 130);
        _table->setColumnWidth(kParameter, 70);
        connect(_table, &QTableWidget::itemSelectionChanged, this, [this] { ShowLights(); });
        connect(_table, &QTableWidget::cellDoubleClicked, this, [this](int, int column) {
            if (column != kName) ChooseForSelected();
        });
        connect(_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            if (item->column() != kName || item->row() >= static_cast<int>(_rows.size())) return;
            _rows[static_cast<size_t>(item->row())].controlName = item->text();
            Commit();
        });
        layout->addWidget(_table, 1);

        _lightsBox = new QGroupBox("Controller lights for the selected control", this);
        auto* lights = new QFormLayout(_lightsBox);
        auto makeLight = [this](const QString& tip) {
            auto* edit = new QLineEdit(_lightsBox);
            edit->setPlaceholderText("for example 90YY01");
            edit->setMaxLength(500);
            edit->setToolTip(tip + " Six characters for each message: status, control, value (hex). SS = the status received, "
                                   "YY = this control, VV = its value, X = its channel.");
            connect(edit, &QLineEdit::editingFinished, this, [this] { SaveLights(); });
            return edit;
        };
        _lightDown = makeLight("Sent when the function goes on, or the button is pressed.");
        lights->addRow("On / pressed:", _lightDown);
        _lightUp = makeLight("Sent when the function goes off, or the button is let go.");
        lights->addRow("Off / released:", _lightUp);
        _lightValue = makeLight("Sent with every message from the control.");
        lights->addRow("Every change:", _lightValue);
        auto* testRow = new QHBoxLayout();
        auto* testOn = new QPushButton("Test on", _lightsBox);
        testOn->setToolTip("Sends the On message to the controller.");
        connect(testOn, &QPushButton::clicked, this, [this] { TestLight(_lightDown->text(), 127); });
        auto* testOff = new QPushButton("Test off", _lightsBox);
        testOff->setToolTip("Sends the Off message to the controller.");
        connect(testOff, &QPushButton::clicked, this, [this] { TestLight(_lightUp->text(), 0); });
        testRow->addWidget(testOn);
        testRow->addWidget(testOff);
        _lightsNote = new QLabel(_lightsBox);
        testRow->addWidget(_lightsNote, 1);
        lights->addRow(testRow);
        layout->addWidget(_lightsBox);

        auto* setsBox = new QGroupBox("Saved mapping sets and Thetis files", this);
        auto* sets = new QHBoxLayout(setsBox);
        _setCombo = new QComboBox(setsBox);
        _setCombo->setMinimumWidth(180);
        _setCombo->setToolTip("The mapping sets you have saved.");
        sets->addWidget(_setCombo);
        auto addSetButton = [&](const QString& text, const QString& tip, auto action) {
            auto* button = new QPushButton(text, setsBox);
            button->setToolTip(tip);
            connect(button, &QPushButton::clicked, this, action);
            sets->addWidget(button);
        };
        addSetButton("Load", "Replaces this controller's list with the saved set.", [this] { LoadSet(); });
        addSetButton("Save as...", "Saves this controller's list under a name.", [this] { SaveSetAs(); });
        addSetButton("Rename...", "Gives the saved set another name.", [this] { RenameSet(); });
        addSetButton("Delete", "Deletes the saved set.", [this] { DeleteSet(); });
        sets->addStretch();
        addSetButton("Import .m2c...", "Reads a Thetis MIDI mapping file into this controller's list.", [this] { Import(); });
        addSetButton("Export .m2c...", "Writes this controller's list as a Thetis MIDI mapping file.", [this] { Export(); });
        layout->addWidget(setsBox);
        RefreshSets(QString());
    }

    void ShowStatus() {
        const bool open = _midi->IsOpen(_device);
        const std::vector<QString> present = MidiController::AvailablePorts();
        const bool plugged = std::any_of(present.begin(), present.end(), [this](const QString& n) {
            return hl2::midi::BaseDeviceName(n) == hl2::midi::BaseDeviceName(_device);
        });
        _status->setText(open ? "Connected" : !plugged ? "Not plugged in"
                                : _useCheck->isChecked() ? "Could not be opened - is another program using it?" : "Not in use");
    }

    void ReloadRows() {
        _rows = hl2::midi::MappingsForDevice(_midi->Mappings(), _device);
        FillTable(_rows.empty() ? -1 : 0);
    }

    void Commit() {
        const std::vector<MidiMapping> all = hl2::midi::ReplaceDeviceMappings(_midi->Mappings(), _device, _rows);
        _midi->SetMappings(all);
        hl2::midi::MidiMappingStore::Save(all);
    }

    [[nodiscard]] int SelectedRow() const {
        const auto selected = _table->selectionModel()->selectedRows();
        const int row = selected.isEmpty() ? -1 : selected.first().row();
        return row < static_cast<int>(_rows.size()) ? row : -1;
    }

    void FillTable(int selectRow) {
        const QSignalBlocker blocker(_table);
        _table->clearContents();
        _table->setRowCount(static_cast<int>(_rows.size()));
        for (int row = 0; row < static_cast<int>(_rows.size()); row++) FillRow(row);
        if (selectRow >= 0) _table->selectRow(selectRow);
        else _table->clearSelection();
        ShowLights();
    }

    void FillRow(int row) {
        const MidiMapping& mapping = _rows[static_cast<size_t>(row)];
        _table->setItem(row, kName, new QTableWidgetItem(mapping.controlName));
        auto addFixed = [&](int column, const QString& text) {
            auto* item = new QTableWidgetItem(text);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            _table->setItem(row, column, item);
        };
        addFixed(kMessage, MessageText(mapping));
        addFixed(kCommand, CommandText(mapping));

        auto* typeCombo = new QComboBox(_table);
        for (MidiControlType type : {MidiControlType::Button, MidiControlType::AbsoluteKnob, MidiControlType::RelativeWheel}) {
            typeCombo->addItem(TypeText(type), static_cast<int>(type));
        }
        typeCombo->setCurrentIndex(typeCombo->findData(static_cast<int>(hl2::midi::MappingControlType(mapping))));
        typeCombo->setToolTip("What the control is. The command list follows this; changing it clears a command of another kind.");
        connect(typeCombo, &QComboBox::activated, this, [this, row, typeCombo](int) {
            if (row >= static_cast<int>(_rows.size())) return;
            MidiMapping& changed = _rows[static_cast<size_t>(row)];
            const auto type = static_cast<MidiControlType>(typeCombo->currentData().toInt());
            if (type == hl2::midi::MappingControlType(changed)) return;
            changed.command = MidiCommandId::NotMapped;
            changed.thetisId = 0;
            changed.parameter = 0;
            changed.controlType = type;
            _samples.erase(Key(changed));
            Commit();
            // Rebuilding the table deletes this combo box, so it waits until the box has finished.
            QMetaObject::invokeMethod(this, [this, row] { FillTable(row); }, Qt::QueuedConnection);
        });
        _table->setCellWidget(row, kType, typeCombo);

        if (mapping.command != MidiCommandId::NotMapped && hl2::midi::GetMidiCommandInfo(mapping.command).isParameterized) {
            if (mapping.command == MidiCommandId::BandSelectDirect || mapping.command == MidiCommandId::Rx2BandSelectDirect) {
                auto* bands = new QComboBox(_table);
                bands->addItems(_bandNames);
                bands->setCurrentIndex(mapping.parameter);
                bands->setToolTip("The band this button goes to.");
                connect(bands, &QComboBox::activated, this, [this, row](int index) { SetParameter(row, index); });
                _table->setCellWidget(row, kParameter, bands);
            } else {
                auto* spin = new QSpinBox(_table);
                // The range first: a heading or a replay length can be more than 99.
                int largest = 99;
                QString what = "Which one the command acts on. Favourite (0 to 17) or antenna port: counted from 0.\n"
                               "Amplifier band: 1 (160 m) to 9 (10 m). Amplifier gain: 1 to 4.";
                switch (mapping.command) {
                case MidiCommandId::RotatorGoHeading:
                    largest = 359;
                    what = "The heading in degrees this button turns the rotator to: 0 to 359.";
                    break;
                case MidiCommandId::RotatorTurnRight:
                case MidiCommandId::RotatorTurnLeft:
                    what = "Degrees turned by each press. 0 means 10 degrees. Steps stop at 0 and 359.";
                    break;
                case MidiCommandId::ReplayRecent:
                    largest = 180;
                    what = "How many seconds to replay, up to 180. 0 means 30. Instant Replay must be switched on.";
                    break;
                case MidiCommandId::VoiceKeyerPlay:
                    what = "The Voice Keyer clip to send, counted from 1. This TRANSMITS. Press again to stop.\n"
                           "The Voice Keyer's repeat setting applies, as it does to its own Play button.";
                    break;
                default: break;
                }
                spin->setRange(0, largest);
                spin->setValue(mapping.parameter);
                spin->setToolTip(what);
                connect(spin, &QSpinBox::valueChanged, this, [this, row](int value) { SetParameter(row, value); });
                _table->setCellWidget(row, kParameter, spin);
            }
        } else {
            addFixed(kParameter, QString());
        }
    }

    void SetParameter(int row, int value) {
        if (row >= static_cast<int>(_rows.size())) return;
        _rows[static_cast<size_t>(row)].parameter = value;
        Commit();
    }

    void ChooseForSelected() {
        const int row = SelectedRow();
        if (row < 0) {
            _hint->setText("Select a control in the list first.");
            return;
        }
        StopLearning();
        const MidiMapping before = _rows[static_cast<size_t>(row)];
        const CommandChoice choice = ChooseCommand(this, hl2::midi::MappingControlType(before), before.command);
        if (!choice.chosen || row >= static_cast<int>(_rows.size())) return;
        MidiMapping& mapping = _rows[static_cast<size_t>(row)];
        mapping.controlType = hl2::midi::MappingControlType(before);
        mapping.command = choice.command;
        mapping.thetisId = 0;
        mapping.parameter = 0;
        Commit();
        FillTable(row);
    }

    static std::tuple<int, int, int> Key(const MidiMapping& row) {
        return {row.channel, static_cast<int>(row.messageType), row.ccOrNote};
    }

    void Learned(const QString& name, int channel, MidiMessageType type, int number, int value) {
        if (!_learnButton->isChecked() || hl2::midi::BaseDeviceName(name) != hl2::midi::BaseDeviceName(_device)) return;
        MidiMapping seen;
        seen.channel = channel;
        seen.messageType = type;
        seen.ccOrNote = number;
        const auto key = Key(seen);
        auto at = std::find_if(_rows.begin(), _rows.end(), [&](const MidiMapping& row) { return Key(row) == key; });
        if (at == _rows.end()) {
            seen.deviceName = _device;
            seen.command = MidiCommandId::NotMapped;
            seen.controlType = hl2::midi::GuessControlType(type, {value});
            seen.controlName = QString("%1 %2").arg(type == MidiMessageType::ControlChange ? "Control" : "Button").arg(number);
            _rows.push_back(seen);
            _samples[key] = {value};
            Commit();
            FillTable(static_cast<int>(_rows.size()) - 1);
            return;
        }
        const int row = static_cast<int>(at - _rows.begin());
        // The kind is guessed again as more of a control added in this session is seen.
        const auto sampled = _samples.find(key);
        if (sampled != _samples.end() && at->command == MidiCommandId::NotMapped && sampled->second.size() < 64) {
            sampled->second.push_back(value);
            const MidiControlType guess = hl2::midi::GuessControlType(type, sampled->second);
            if (guess != at->controlType) {
                at->controlType = guess;
                Commit();
                FillTable(row);
                return;
            }
        }
        _table->selectRow(row);
    }

    void ShowLights() {
        const int row = SelectedRow();
        _lightsBox->setEnabled(row >= 0);
        const MidiMapping none;
        const MidiMapping& mapping = row >= 0 ? _rows[static_cast<size_t>(row)] : none;
        _lightDown->setText(mapping.lightDown);
        _lightUp->setText(mapping.lightUp);
        _lightValue->setText(mapping.lightValue);
        _lightsNote->clear();
    }

    [[nodiscard]] static hl2::midi::MidiIncoming IncomingFor(const MidiMapping& mapping, int value) {
        hl2::midi::MidiIncoming in;
        in.channel = mapping.channel;
        in.status = (mapping.messageType == MidiMessageType::ControlChange ? 0xB0 : 0x90) | mapping.channel;
        in.type = mapping.messageType;
        in.number = mapping.ccOrNote;
        in.value = value;
        return in;
    }

    void SaveLights() {
        const int row = SelectedRow();
        if (row < 0) return;
        MidiMapping& mapping = _rows[static_cast<size_t>(row)];
        mapping.lightDown = _lightDown->text().trimmed();
        mapping.lightUp = _lightUp->text().trimmed();
        mapping.lightValue = _lightValue->text().trimmed();
        Commit();
        bool allValid = true;
        for (const QString& text : {mapping.lightDown, mapping.lightUp, mapping.lightValue}) {
            bool ok = true;
            (void)hl2::midi::ParseLightString(text, IncomingFor(mapping, 0), 0, &ok);
            allValid = allValid && ok;
        }
        _lightsNote->setText(allValid ? QString() : "A message is not understood and will be skipped.");
    }

    void TestLight(const QString& text, int value) {
        const int row = SelectedRow();
        if (row < 0) return;
        if (!_midi->IsOpen(_device)) {
            _lightsNote->setText("The controller is not connected.");
            return;
        }
        _midi->SendLights(_device, text, IncomingFor(_rows[static_cast<size_t>(row)], value), value);
    }

    void RefreshSets(const QString& select) {
        _setCombo->clear();
        _setCombo->addItems(hl2::midi::MidiSetStore::Names());
        if (!select.isEmpty()) _setCombo->setCurrentText(select);
    }

    bool ConfirmReplace(const QString& with) {
        if (_rows.empty()) return true;
        return QMessageBox::question(this, "Replace this list?",
                                     QString("Replace the %1 controls listed for this controller with %2?").arg(_rows.size()).arg(with),
                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    }

    void LoadSet() {
        const QString name = _setCombo->currentText();
        if (name.isEmpty()) return;
        StopLearning();
        if (!ConfirmReplace(QString("the saved set \"%1\"").arg(name))) return;
        _rows = hl2::midi::MidiSetStore::Load(name);
        for (MidiMapping& row : _rows) row.deviceName = _device;
        Commit();
        FillTable(_rows.empty() ? -1 : 0);
    }

    void SaveSetAs() {
        StopLearning();
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Save mapping set", "Name for this set:", QLineEdit::Normal,
                                                   _setCombo->currentText(), &ok)
                                 .trimmed();
        if (!ok || name.isEmpty()) return;
        if (hl2::midi::MidiSetStore::Names().contains(name) &&
            QMessageBox::question(this, "Replace saved set?", QString("A set called \"%1\" exists. Replace it?").arg(name),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
        hl2::midi::MidiSetStore::Save(name, _rows);
        RefreshSets(name);
    }

    void RenameSet() {
        const QString from = _setCombo->currentText();
        if (from.isEmpty()) return;
        bool ok = false;
        const QString to = QInputDialog::getText(this, "Rename mapping set", "New name:", QLineEdit::Normal, from, &ok).trimmed();
        if (!ok || to.isEmpty() || to == from) return;
        if (!hl2::midi::MidiSetStore::Rename(from, to)) {
            QMessageBox::information(this, "Not renamed", "That name is already used.");
            return;
        }
        RefreshSets(to);
    }

    void DeleteSet() {
        const QString name = _setCombo->currentText();
        if (name.isEmpty()) return;
        if (QMessageBox::question(this, "Delete saved set?", QString("Delete the saved set \"%1\"?").arg(name),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
        hl2::midi::MidiSetStore::Remove(name);
        RefreshSets(QString());
    }

    void Import() {
        StopLearning();
        const QString path = QFileDialog::getOpenFileName(this, "Import a Thetis MIDI mapping file", QString(),
                                                          "Thetis MIDI mapping files (*.m2c);;All files (*)");
        if (path.isEmpty()) return;
        auto result = hl2::midi::ImportThetisM2cFile(path, _device, _bandNames);
        if (!result.error.isEmpty()) {
            QMessageBox::warning(this, "Import failed", result.error);
            return;
        }
        // A control in the file replaces the same control in the list; the others stay.
        for (const MidiMapping& incoming : result.mappings) {
            std::erase_if(_rows, [&](const MidiMapping& row) { return Key(row) == Key(incoming); });
            _rows.push_back(incoming);
        }
        Commit();
        FillTable(_rows.empty() ? -1 : 0);

        int working = 0;
        QString report;
        for (const auto& entry : result.entries) {
            if (entry.mapped) working++;
            report += QString("%1 %2 - %3\n").arg(entry.mapped ? "[OK]  " : "[--]  ", entry.sourceName, entry.detail);
        }
        QMessageBox box(this);
        box.setWindowTitle("Import complete");
        box.setIcon(QMessageBox::Information);
        box.setText(QString("%1 of the %2 entries in the file work in this app. Press Show Details for each one.")
                        .arg(working)
                        .arg(result.entries.size()));
        box.setDetailedText(report);
        box.exec();
    }

    void Export() {
        StopLearning();
        QString path = QFileDialog::getSaveFileName(this, "Export a Thetis MIDI mapping file", QString(),
                                                    "Thetis MIDI mapping files (*.m2c)");
        if (path.isEmpty()) return;
        if (!path.endsWith(".m2c", Qt::CaseInsensitive)) path += ".m2c";
        if (!hl2::midi::ExportThetisM2cFile(path, _device, _rows, _bandNames)) {
            QMessageBox::warning(this, "Export failed", "The file could not be written.");
        }
    }

    MidiController* _midi;
    QString _device;
    QStringList _bandNames;
    std::vector<MidiMapping> _rows;
    std::map<std::tuple<int, int, int>, std::vector<int>> _samples; // values seen for controls added while learning
    QCheckBox* _useCheck = nullptr;
    QLabel* _status = nullptr;
    QLabel* _hint = nullptr;
    QPushButton* _learnButton = nullptr;
    QTableWidget* _table = nullptr;
    QGroupBox* _lightsBox = nullptr;
    QLineEdit* _lightDown = nullptr;
    QLineEdit* _lightUp = nullptr;
    QLineEdit* _lightValue = nullptr;
    QLabel* _lightsNote = nullptr;
    QComboBox* _setCombo = nullptr;
};

MidiSetupWindow::MidiSetupWindow(MidiController* midi, QStringList bandNames, QWidget* parent)
    : QDialog(parent), _midi(midi), _bandNames(std::move(bandNames)) {
    setWindowTitle("MIDI setup");
    setWindowFlag(Qt::WindowMinMaxButtonsHint, true);
    resize(900, 760);
    auto* layout = new QVBoxLayout(this);

    auto* top = new QHBoxLayout();
    auto* refresh = new QPushButton("Look for controllers", this);
    refresh->setToolTip("Press after plugging a controller in or out.");
    connect(refresh, &QPushButton::clicked, this, [this] {
        _midi->OpenChosenDevices();
        RefreshDevices();
    });
    top->addWidget(refresh);
    top->addStretch();
    top->addWidget(new QLabel("VFO wheel messages per tuning step:", this));
    _perStepSpin = new QSpinBox(this);
    _perStepSpin->setRange(1, 50);
    _perStepSpin->setValue(_midi->WheelMessagesPerStep());
    _perStepSpin->setToolTip("Raise this if the tuning wheel is too fast. 1 tunes one step for every message.");
    connect(_perStepSpin, &QSpinBox::valueChanged, this, [this](int value) { _midi->SetWheelMessagesPerStep(value); });
    connect(_midi, &MidiController::messagesPerStepChanged, this, [this](int value) {
        const QSignalBlocker blocker(_perStepSpin);
        _perStepSpin->setValue(value);
    });
    top->addWidget(_perStepSpin);
    layout->addLayout(top);

    _tabs = new QTabWidget(this);
    connect(_tabs, &QTabWidget::currentChanged, this, [this](int) { StopLearning(); });
    layout->addWidget(_tabs, 1);

    auto* diagnostics = new QCheckBox("Show what the controllers send", this);
    diagnostics->setToolTip("Lists each MIDI message as it arrives and what was done with it.");
    layout->addWidget(diagnostics);
    _log = new QPlainTextEdit(this);
    _log->setReadOnly(true);
    _log->setMaximumBlockCount(300);
    _log->setFixedHeight(130);
    _log->setVisible(false);
    layout->addWidget(_log);
    connect(diagnostics, &QCheckBox::toggled, _log, &QWidget::setVisible);
    connect(_midi, &MidiController::messageSeen, this,
            [this, diagnostics](const QString& device, int status, int number, int value, const QString& result) {
                if (!diagnostics->isChecked()) return;
                _log->appendPlainText(QString("%1: %2 %3 %4  %5")
                                          .arg(device)
                                          .arg(status, 2, 16, QLatin1Char('0'))
                                          .arg(number)
                                          .arg(value)
                                          .arg(result));
            });

    RefreshDevices();
}

MidiSetupWindow::~MidiSetupWindow() {
    // The window going away must never leave the controls switched off by learning.
    if (_midi) _midi->SetLearning(false);
}

QStringList MidiSetupWindow::DeviceNames() const {
    QStringList names;
    auto add = [&](const QString& name) {
        if (name.trimmed().isEmpty()) return;
        const QString base = hl2::midi::BaseDeviceName(name);
        if (!std::any_of(names.begin(), names.end(), [&](const QString& n) { return hl2::midi::BaseDeviceName(n) == base; })) {
            names << name;
        }
    };
    // Present first, then chosen or mapped ones that are not plugged in, so their lists can still be seen and changed.
    for (const QString& name : MidiController::AvailablePorts()) add(name);
    for (const QString& name : MidiController::ChosenDevices()) add(name);
    for (const MidiMapping& mapping : _midi->Mappings()) add(mapping.deviceName);
    return names;
}

void MidiSetupWindow::RefreshDevices() {
    StopLearning();
    const QString current = _tabs->currentIndex() >= 0 ? _tabs->tabText(_tabs->currentIndex()) : QString();
    while (_tabs->count() > 0) {
        QWidget* page = _tabs->widget(0);
        _tabs->removeTab(0);
        delete page;
    }
    const QStringList devices = DeviceNames();
    for (const QString& device : devices) {
        _tabs->addTab(new MidiDevicePage(_midi, device, _bandNames, _tabs), hl2::midi::BaseDeviceName(device));
        if (hl2::midi::BaseDeviceName(device) == current) _tabs->setCurrentIndex(_tabs->count() - 1);
    }
    if (devices.isEmpty()) {
        auto* none = new QLabel("No MIDI controller was found. Plug one in, then press \"Look for controllers\".", _tabs);
        none->setAlignment(Qt::AlignCenter);
        none->setWordWrap(true);
        _tabs->addTab(none, "No controller");
    }
}

void MidiSetupWindow::StopLearning() {
    for (int i = 0; _tabs && i < _tabs->count(); i++) {
        if (auto* page = dynamic_cast<MidiDevicePage*>(_tabs->widget(i))) page->StopLearning();
    }
    if (_midi) _midi->SetLearning(false);
}

void MidiSetupWindow::hideEvent(QHideEvent* event) {
    StopLearning();
    QDialog::hideEvent(event);
}

} // namespace hl2::gui
