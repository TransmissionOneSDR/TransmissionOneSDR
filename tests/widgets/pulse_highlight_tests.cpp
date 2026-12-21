#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QHeaderView>
#include <QImage>
#include <QTableWidget>

#include "pulse_highlight.hpp"

namespace {
QApplication& App() {
    static int argc = 1;
    static char name[] = "t";
    static char* argv[] = {name, nullptr};
    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) return *app;
    static QApplication app(argc, argv);
    return app;
}

// The colour of the middle of the one cell of a table styled as the panels are with the Floating Panel Background on.
QColor CellColour(bool withDelegate) {
    QTableWidget table(1, 1);
    table.setStyleSheet("QTableWidget { background: #000000; } QTableWidget::item { background: transparent; }");
    table.horizontalHeader()->setVisible(false);
    table.verticalHeader()->setVisible(false);
    auto* item = new QTableWidgetItem;
    item->setBackground(QColor(255, 0, 0));
    table.setItem(0, 0, item);
    if (withDelegate) table.setItemDelegate(new hl2::gui::PulseRowDelegate(&table));
    table.resize(200, 100);
    table.ensurePolished();
    const QImage image = table.grab().toImage();
    const QPoint middle = table.viewport()->pos() + table.visualItemRect(item).center();
    return image.pixelColor(middle * image.devicePixelRatio());
}
} // namespace

TEST_CASE("a pulsing row shows through the panel style sheet", "[widgets][pulse]") {
    App();
    CHECK(CellColour(false) == QColor(0, 0, 0));     // the style sheet alone hides the item's background
    CHECK(CellColour(true) == QColor(255, 0, 0));
}
