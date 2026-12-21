#pragma once

#include <QMessageBox>
#include <QString>
#include <QWidget>

namespace hl2::gui {

/// Says that DFN switched itself off on a receiver. It stays until closed, as the status bar line is easy to miss. It is not modal and does
/// not take the keyboard, so keying and tuning carry on while it is up.
inline QMessageBox* ShowDfnStoppedNotice(QWidget* parent, int receiver) {
    auto* box = new QMessageBox(QMessageBox::Warning, QString("DFN switched off on RX%1").arg(receiver),
        QString("DFN noise reduction has switched itself off on RX%1, because this computer was not keeping up.\n\n"
                "Tick DFN to try it again, or use NR3, which needs less of the computer.").arg(receiver),
        QMessageBox::Ok, parent);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setAttribute(Qt::WA_ShowWithoutActivating);
    box->setWindowModality(Qt::NonModal);
    box->show();
    box->raise();
    return box;
}

} // namespace hl2::gui
