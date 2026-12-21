// Dial rows in Settings (2026-12-11): moving value boxes into their own rows must keep the boxes, their order and anything beside them.
#include <QAbstractSlider>
#include <QApplication>
#include <QCheckBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QStringList>
#include <catch2/catch_test_macros.hpp>

#include "param_row.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
}

// The name of every row, top to bottom ("-" for a row with no name).
QStringList Names(QFormLayout* form) {
    QStringList names;
    for (int row = 0; row < form->rowCount(); ++row) {
        QLayoutItem* item = form->itemAt(row, QFormLayout::LabelRole);
        auto* label = item ? qobject_cast<QLabel*>(item->widget()) : nullptr;
        names << (label ? label->text() : QStringLiteral("-"));
    }
    return names;
}

QSpinBox* Box(QWidget* parent, int low, int high, int value, const QString& suffix = {}) {
    auto* box = new QSpinBox(parent);
    box->setRange(low, high);
    box->setValue(value);
    box->setSuffix(suffix);
    return box;
}
}  // namespace

TEST_CASE("dial rows: a tick box stays above the boxes that shared its row", "[paramrow]") {
    EnsureApp();
    QGroupBox group;
    auto* form = new QFormLayout(&group);
    auto* row = new QWidget(&group);
    auto* layout = new QHBoxLayout(row);
    auto* check = new QCheckBox("Enable", row);
    auto* decay = Box(row, 0, 100, 10, " ms decay");
    auto* top = Box(row, 0, 100, 20, " top");
    layout->addWidget(check);
    layout->addWidget(decay);
    layout->addWidget(top);
    form->addRow("Leveler:", row);
    form->addRow("After:", new QLabel("x", &group));

    ShowAsParamRows({{decay, "Leveler decay", " ms", ParamKind::Time}, {top, "Leveler top", " dB", ParamKind::Gain}});

    CHECK(Names(form) == QStringList{"Leveler:", "Leveler decay:", "Leveler top:", "After:"});
    CHECK(decay->suffix() == " ms");
    CHECK(decay->value() == 10);
    CHECK(check->parentWidget() == row);
}

TEST_CASE("dial rows: sub-rows emptied of boxes go, and a box that is its own row is replaced", "[paramrow]") {
    EnsureApp();
    QGroupBox group;
    auto* form = new QFormLayout(&group);
    auto* outer = new QWidget(&group);
    auto* outerLayout = new QVBoxLayout(outer);
    QSpinBox* boxes[2];
    for (int i = 0; i < 2; ++i) {
        auto* sub = new QWidget(outer);
        auto* subLayout = new QHBoxLayout(sub);
        boxes[i] = Box(sub, 0, 10, i);
        subLayout->addWidget(boxes[i]);
        outerLayout->addWidget(sub);
    }
    form->addRow("AGC (adv):", outer);
    auto* alone = Box(&group, 0, 10, 5);
    form->addRow("Alone:", alone);

    ShowAsParamRows({{boxes[0], "One", "", ParamKind::Count}, {boxes[1], "Two", "", ParamKind::Count}});
    ShowAsParamRows({{alone, "Alone", "", ParamKind::Count}});

    CHECK(Names(form) == QStringList{"One:", "Two:", "Alone:"});
}

TEST_CASE("dial rows: the automatic pass leaves port numbers, hex bytes and left-out panels alone", "[paramrow]") {
    EnsureApp();
    QWidget root;
    auto* rootLayout = new QVBoxLayout(&root);
    auto* group = new QGroupBox(&root);
    auto* panel = new QGroupBox(&root);
    rootLayout->addWidget(group);
    rootLayout->addWidget(panel);
    auto* form = new QFormLayout(group);
    auto* panelForm = new QFormLayout(panel);
    auto* delay = Box(group, 0, 200, 20, " ms");
    auto* port = Box(group, 0, 65535, 4532);
    auto* byte = Box(group, 0, 255, 0);
    byte->setDisplayIntegerBase(16);
    auto* own = Box(panel, 0, 10, 1);
    form->addRow("RF delay:", delay);
    form->addRow("TCP port:", port);
    form->addRow("Register:", byte);
    panelForm->addRow("Size:", own);

    ShowFormSpinsAsParamRows(&root, panel);

    CHECK(Names(form) == QStringList{"RF delay:", "TCP port:", "Register:"});
    CHECK(delay->parentWidget() != group);   // moved into its dial row
    CHECK(port->parentWidget() == group);
    CHECK(byte->parentWidget() == group);
    CHECK(own->parentWidget() == panel);
}

TEST_CASE("dial rows: the dial follows the box being switched off, and the row follows it being hidden", "[paramrow]") {
    EnsureApp();
    QGroupBox group;
    auto* form = new QFormLayout(&group);
    auto* box = Box(&group, 0, 10, 5);
    AddParamRow(form, "Level", box, ParamKind::Gain);
    QWidget* field = box->parentWidget();
    auto* dial = field->findChild<QAbstractSlider*>();
    REQUIRE(dial);

    box->setEnabled(false);
    CHECK_FALSE(dial->isEnabled());
    box->setEnabled(true);
    CHECK(dial->isEnabled());

    box->hide();
    CHECK(field->isHidden());
    box->show();
    CHECK_FALSE(field->isHidden());
}
