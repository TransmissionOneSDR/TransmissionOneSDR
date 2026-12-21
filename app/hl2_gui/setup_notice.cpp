#include "setup_notice.hpp"

#include <atomic>
#include <exception>
#include <thread>

#include <QDialog>
#include <QEventLoop>
#include <QLabel>
#include <QProgressBar>
#include <QTimer>
#include <QVBoxLayout>

namespace hl2::gui {

namespace {
// Stays until the work is done: closing it could not stop the work, only hide that it is going on.
class Notice final : public QDialog {
public:
    using QDialog::QDialog;
    void reject() override {}
};
} // namespace

void RunWithSetupNotice(const QString& title, const QString& explanation, const std::function<void()>& work,
                        const std::function<QString()>& status) {
    Notice notice(nullptr, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    notice.setObjectName("setupNotice");
    notice.setWindowTitle(title);
    auto* layout = new QVBoxLayout(&notice);
    auto* text = new QLabel(explanation, &notice);
    text->setWordWrap(true);
    layout->addWidget(text);
    auto* bar = new QProgressBar(&notice);
    bar->setRange(0, 0);   // how far along it is cannot be known: a moving bar
    layout->addWidget(bar);
    auto* now = new QLabel(&notice);
    now->setObjectName("setupNoticeStatus");
    layout->addWidget(now);
    notice.resize(560, 160);

    std::atomic<bool> done{false};
    std::exception_ptr failure;
    std::thread worker([&] {
        try {
            work();
        } catch (...) {
            failure = std::current_exception();
        }
        done.store(true);
    });

    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (status) now->setText(status().simplified());
        if (done.load()) loop.quit();
    });
    poll.start(150);
    notice.show();
    loop.exec();
    worker.join();
    notice.hide();
    if (failure) std::rethrow_exception(failure);
}

} // namespace hl2::gui
