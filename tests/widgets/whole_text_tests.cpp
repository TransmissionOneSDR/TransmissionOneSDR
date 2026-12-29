#include <QApplication>
#include <QCheckBox>
#include <QGroupBox>
#include <QScrollArea>
#include <QVBoxLayout>
#include <catch2/catch_test_macros.hpp>

#include "whole_text.hpp"

TEST_CASE("A wrapped note in a crowded scrolling page keeps all its lines", "[wholetext]") {
    static int argc = 1;
    static char name[] = "t";
    static char* argv[] = {name, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);

    QScrollArea scroll;
    scroll.setWidgetResizable(true);
    auto* page = new QWidget;
    auto* column = new QVBoxLayout(page);
    for (int i = 0; i < 20; ++i) column->addWidget(new QCheckBox("Filler", page));
    auto* box = new QGroupBox("Box", page);
    box->setMaximumWidth(220);
    auto* boxLayout = new QVBoxLayout(box);
    auto* note = new QLabel("These windows can appear in front when they are needed and hide when they are not, without taking the keyboard focus "
                            "from anything you are typing in. Off by default.", box);
    hl2::gui::WholeText::Keep(note);
    boxLayout->addWidget(note);
    column->addWidget(box);
    scroll.setWidget(page);
    scroll.resize(300, 200);
    scroll.show();
    for (int i = 0; i < 5; ++i) QApplication::processEvents();

    CHECK(note->height() >= note->heightForWidth(note->width()));
    CHECK(note->height() > 3 * note->fontMetrics().height());
}
