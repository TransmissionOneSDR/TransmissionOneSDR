#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "../../app/hl2_gui/support_report.hpp"

using namespace hl2::gui;

TEST_CASE("SanitizeLogLine removes what was said on the air and personal details", "[support]") {
    REQUIRE(SanitizeLogLine("20:27:46  caption (lang=fr) \"Bonjour tout le monde\" -> \"Hello everyone\"") ==
            "20:27:46  caption (lang=fr) \"...\" -> \"...\"");
    REQUIRE(SanitizeLogLine("connected to 192.168.1.42:1024") == "connected to x.x.x.x:1024");
    REQUIRE(SanitizeLogLine("contact someone@example.com please") == "contact (email removed) please");
    REQUIRE(SanitizeLogLine(QString::fromUtf8(R"(opened C:\Users\Ray\Documents\x.wav)")) ==
            QString::fromUtf8(R"(opened C:\Users\<user>\Documents\x.wav)"));
    REQUIRE(SanitizeLogLine("plain line") == "plain line");
}

TEST_CASE("FindShippedDocument finds installed and build-tree documents", "[support]") {
    QTemporaryDir root;
    REQUIRE(root.isValid());
    QDir dir(root.path());
    // Installed layout: <root>/bin (the program) and <root>/docs.
    REQUIRE(dir.mkpath("bin"));
    REQUIRE(dir.mkpath("docs"));
    QFile guide(dir.filePath("docs/Guide.pdf"));
    REQUIRE(guide.open(QIODevice::WriteOnly));
    guide.write("x");
    guide.close();
    REQUIRE(FindShippedDocument("Guide.pdf", dir.filePath("bin")) == QFileInfo(dir.filePath("docs/Guide.pdf")).canonicalFilePath());
    REQUIRE(FindShippedDocument("Missing.pdf", dir.filePath("bin")).isEmpty());

    // Build tree: documents under an ancestor's docs/public.
    QTemporaryDir tree;
    QDir t(tree.path());
    REQUIRE(t.mkpath("docs/public"));
    REQUIRE(t.mkpath("build/app/Release"));
    QFile overview(t.filePath("docs/public/Overview.pdf"));
    REQUIRE(overview.open(QIODevice::WriteOnly));
    overview.write("x");
    overview.close();
    REQUIRE_FALSE(FindShippedDocument("Overview.pdf", t.filePath("build/app/Release")).isEmpty());
}

TEST_CASE("BuildDiagnosticReport includes the facts and logs and says nothing personal was added", "[support]") {
    DiagnosticInfo info;
    info.appVersion = "0.1.0";
    info.facts << "Graphics card: Test GPU" << "Voice: installed";
    info.logLines << "line one" << "line two";
    const QString text = BuildDiagnosticReport(info);
    REQUIRE(text.contains("Version: 0.1.0"));
    REQUIRE(text.contains("Graphics card: Test GPU"));
    REQUIRE(text.contains("line two"));
    REQUIRE(text.contains("has not been sent anywhere"));
    REQUIRE(BuildDiagnosticReport(DiagnosticInfo{}).contains("(nothing logged yet)"));
}

TEST_CASE("BuildDiagnosticReport puts the sender's description first and says it is typed text", "[gui]") {
    hl2::gui::DiagnosticInfo info;
    info.appVersion = "0.1.0";
    info.facts << "System: test";
    info.userDescription = "  The captions stay in Polish.  ";
    const QString report = hl2::gui::BuildDiagnosticReport(info);
    REQUIRE(report.contains("What happened"));
    REQUIRE(report.contains("The captions stay in Polish."));
    REQUIRE(report.contains("exactly what\nthe sender typed"));
    REQUIRE(report.indexOf("What happened") < report.indexOf("System and settings"));

    info.userDescription.clear();
    const QString plain = hl2::gui::BuildDiagnosticReport(info);
    REQUIRE_FALSE(plain.contains("What happened"));
    REQUIRE(plain.contains("It contains no callsign"));
}
