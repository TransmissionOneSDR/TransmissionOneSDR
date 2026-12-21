#include <catch2/catch_test_macros.hpp>

#include <QJsonDocument>

#include "log_upload.hpp"

using namespace hl2::gui;

TEST_CASE("eQSL ADIF carries the login in the header and keeps the records", "[gui]") {
    const QString adif = "Header text\n<ADIF_VER:5>3.1.4<EOH>\n<CALL:4>G0AB <QSO_DATE:8>20261023<EOR>\n";
    const QString out = BuildEqslAdif(adif, "me", "pw");
    CHECK(out.contains("<EQSL_USER:2>me"));
    CHECK(out.contains("<EQSL_PSWD:2>pw"));
    CHECK(out.indexOf("<EOH>") < out.indexOf("<CALL:4>"));
    CHECK(out.count("<EOH>") == 1);
    CHECK(out.contains("<EOR>"));
}

TEST_CASE("eQSL replies are read as success or failure", "[gui]") {
    QString msg;
    CHECK(ParseEqslReply("<html>Result: 1 out of 1 records added<br></html>", &msg));
    CHECK(msg.startsWith("Result: 1"));
    CHECK_FALSE(ParseEqslReply("<html>Error: No match on Username/Password<br></html>", &msg));
    CHECK(msg.startsWith("Error: No match"));
    CHECK_FALSE(ParseEqslReply("<html>hello</html>", &msg));
}

TEST_CASE("Club Log fields hold one record without a header", "[gui]") {
    const auto f = BuildClubLogFields("a@b.c", "app", "G0AB", "key", "x<EOH>\n<CALL:4>G0AB<EOR>");
    REQUIRE(f.size() == 5);
    CHECK(f[0].name == "email");
    CHECK(f[3].value == "key");
    CHECK(f[4].name == "adif");
    CHECK(f[4].value.startsWith("<CALL:4>"));
}

TEST_CASE("TQSL command line and exit codes", "[gui]") {
    const QStringList a = BuildTqslArguments("C:/t/x.adi", "Home");
    CHECK(a.contains("-u"));
    CHECK(a.at(a.indexOf("-l") + 1) == "Home");
    CHECK(a.last() == "C:/t/x.adi");
    CHECK(DescribeTqslExit(0) == "uploaded");
    CHECK(DescribeTqslExit(99).contains("99"));
}

TEST_CASE("A CB contact becomes the ClusterDX record the connector would send", "[gui]") {
    ClusterDxQso q;
    q.call = "161 test";
    q.qsoDate = "20260831";
    q.timeOn = "123456";
    q.grid = "jo90aa";
    q.mode = "usb";
    q.rst = "59";
    q.comment = "Test QSO";
    q.stationCall = "26tst";
    q.freqKhz = 27264.9999999;   // 27.265 MHz as a double
    q.powerW = 4.0;
    QString error;
    const QJsonObject change = BuildClusterDxChange(q, false, &error);
    REQUIRE_FALSE(change.isEmpty());
    CHECK(change["operation"].toString() == "upsert");
    CHECK(change["uuid"].toString().size() == 64);
    const QJsonObject qso = change["qso"].toObject();
    CHECK(qso["dxCallsign"].toString() == "161TEST");
    CHECK(qso["dxLocator"].toString() == "JO90AA");
    CHECK(qso["qsoDate"].toString() == "2026-08-31");
    CHECK(qso["qsoTime"].toString() == "12:34");
    CHECK(qso["frequencyKhz"].toString() == "27265");
    CHECK(qso["mode"].toString() == "USB");
    CHECK(qso["rst"].toString() == "59");
    CHECK(qso["remarks"].toString() == "Test QSO; TX power: 4 W");
    CHECK(qso["path"].toString() == "SP");
    CHECK(qso["sentQsl"].toString() == "0000-00-00");
    CHECK(qso["autoSendEqsl"].toBool() == false);
    // the same contact again is the same identifier, so a retry makes no second entry
    CHECK(BuildClusterDxChange(q, false, &error)["uuid"].toString() == change["uuid"].toString());
    q.freqKhz = 27275.0;
    CHECK(BuildClusterDxChange(q, false, &error)["uuid"].toString() != change["uuid"].toString());
}

TEST_CASE("A contact that ClusterDX cannot take is refused with the reason", "[gui]") {
    ClusterDxQso q;
    q.call = "161TEST";
    q.qsoDate = "20260831";
    q.timeOn = "123456";
    q.mode = "USB";
    QString error;
    CHECK(BuildClusterDxChange(q, false, &error).isEmpty());   // no frequency
    CHECK(error.contains("frequency"));
    q.freqKhz = 27265.0;
    q.mode.clear();
    CHECK(BuildClusterDxChange(q, false, &error).isEmpty());
    CHECK(error.contains("mode"));
}

TEST_CASE("The push body and the service's answer are read the connector's way", "[gui]") {
    QJsonArray changes;
    changes.append(QJsonObject{{"uuid", "abc"}});
    const QJsonObject body = QJsonDocument::fromJson(BuildClusterDxPushBody("dev-1", changes)).object();
    CHECK(body["deviceId"].toString() == "dev-1");
    CHECK(body["changes"].toArray().size() == 1);
    QString message;
    CHECK(ParseClusterDxReply(R"({"accepted":[{"uuid":"abc"}],"errors":[]})", "abc", &message) == ClusterDxResult::Accepted);
    CHECK(ParseClusterDxReply(R"({"accepted":[],"errors":[{"uuid":"abc","error":"bad mode"}]})", "abc", &message) == ClusterDxResult::Rejected);
    CHECK(message == "bad mode");
    CHECK(ParseClusterDxReply(R"({"accepted":[{"uuid":"other"}]})", "abc", &message) == ClusterDxResult::Unconfirmed);
    CHECK(ParseClusterDxReply("<html>login</html>", "abc", &message) == ClusterDxResult::Unconfirmed);
}

TEST_CASE("ClusterDX spot addresses are worked out from the sync address", "[gui]") {
    const QString sync = "https://clusterdx.org/New_ClusterDX/api/desktop/sync/push.php";
    CHECK(ClusterDxRelatedUrl(sync, "spots/pull.php?after_id=5&limit=100") == "https://clusterdx.org/New_ClusterDX/api/desktop/spots/pull.php?after_id=5&limit=100");
    CHECK(ClusterDxRelatedUrl(sync, "spots/push.php") == "https://clusterdx.org/New_ClusterDX/api/desktop/spots/push.php");
    CHECK(ClusterDxRelatedUrl("https://example.org/other/push.php", "spots/push.php").isEmpty());
}

TEST_CASE("ClusterDX spots are read from the pull answer", "[gui]") {
    const QByteArray body = R"({"ok":true,"lastId":"42","spots":[
        {"id":41,"dxCallsign":"161test","frequencyKhz":"27245.0","remarks":"loud","submitter":"26abc","utc":"12:34","createdAt":"2026-08-31 12:34:56"},
        {"id":42,"dxCallsign":"26XYZ","frequencyKhz":27265,"remarks":"","submitter":"161TEST","utc":"12:40"},
        {"id":43,"dxCallsign":"","frequencyKhz":27275}]})";
    qint64 last = 7;
    QString error;
    const auto spots = ParseClusterDxSpots(body, &last, &error);
    REQUIRE(spots.size() == 2);   // the one without a callsign is left out
    CHECK(last == 42);
    CHECK(spots[0].dx == "161TEST");
    CHECK(spots[0].submitter == "26ABC");
    CHECK(spots[0].freqKhz == 27245.0);
    CHECK(spots[0].utc == "12:34");
    CHECK(spots[1].freqKhz == 27265.0);
    CHECK(ParseClusterDxSpots(R"({"ok":false,"message":"bad token"})", &last, &error).isEmpty());
    CHECK(error == "bad token");
    CHECK(last == 42);
    CHECK(ParseClusterDxSpots("<html>", &last, &error).isEmpty());
}

TEST_CASE("A spot to ClusterDX carries the call, whole-kHz text and the source", "[gui]") {
    const QJsonObject body = QJsonDocument::fromJson(BuildClusterDxSpotBody(" 161test ", 27245.0, " strong ")).object();
    CHECK(body["dxCallsign"].toString() == "161TEST");
    CHECK(body["frequencyKhz"].toString() == "27245");
    CHECK(body["remarks"].toString() == "strong");
    CHECK(body["source"].toString() == "TransmissionOneSDR");
    CHECK(QJsonDocument::fromJson(BuildClusterDxSpotBody("A", 27245.5, "")).object()["frequencyKhz"].toString() == "27245.5");
    QString message;
    CHECK(ParseClusterDxPushReply(R"({"ok":true,"message":"Spot accepted"})", &message));
    CHECK(message == "Spot accepted");
    CHECK_FALSE(ParseClusterDxPushReply(R"({"ok":false,"message":"too soon"})", &message));
    CHECK(message == "too soon");
}
