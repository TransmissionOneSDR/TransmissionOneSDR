// Linux only: one Qt application object for the whole test run, destroyed before the program starts to exit. The tests otherwise
// make a static one, which on Linux is destroyed after parts of Qt Network have gone and crashes the program on the way out.
#include <QCoreApplication>

#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <memory>

namespace {

class QtApplicationForRun : public Catch::EventListenerBase {
public:
    using Catch::EventListenerBase::EventListenerBase;

    void testRunStarting(const Catch::TestRunInfo&) override { _app = std::make_unique<QCoreApplication>(_argc, _argv); }
    void testRunEnded(const Catch::TestRunStats&) override { _app.reset(); }

private:
    int _argc = 1;
    char _name[10] = "hl2_tests";
    char* _argv[2] = {_name, nullptr};
    std::unique_ptr<QCoreApplication> _app;
};

} // namespace

CATCH_REGISTER_LISTENER(QtApplicationForRun)
