#include <catch2/catch_test_macros.hpp>

#include <QSettings>
#include <QTemporaryDir>

#include "operator_profile.hpp"

using namespace hl2::gui;

namespace {
// Two temporary IniFormat files stand in for "live registry" and
// "profile file" without ever touching the real registry - same
// reasoning as weather_forecast_tests.cpp's own network-free parser
// tests, just for QSettings instead of QNetworkAccessManager.
struct TempSettingsPair {
    QTemporaryDir dir;
    QSettings from{dir.filePath("from.ini"), QSettings::IniFormat};
    QSettings to{dir.filePath("to.ini"), QSettings::IniFormat};
};
} // namespace

TEST_CASE("CopyAllSettings copies every key with its real type preserved", "[gui]") {
    TempSettingsPair pair;
    pair.from.setValue("tx/micGainDb", 12.5);
    pair.from.setValue("tx/panelGainEnabled", true);
    pair.from.setValue("stats/homeLat", 51.5);
    pair.from.setValue("midi/deviceName", QString("Loupedeck CT"));
    pair.from.sync();

    CopyAllSettings(pair.from, pair.to);
    pair.to.sync();

    REQUIRE(pair.to.value("tx/micGainDb").toDouble() == 12.5);
    REQUIRE(pair.to.value("tx/panelGainEnabled").toBool() == true);
    REQUIRE(pair.to.value("stats/homeLat").toDouble() == 51.5);
    REQUIRE(pair.to.value("midi/deviceName").toString() == "Loupedeck CT");
}

TEST_CASE("CopyAllSettings overwrites an existing key rather than skipping it", "[gui]") {
    TempSettingsPair pair;
    pair.to.setValue("tx/micGainDb", 0.0);
    pair.from.setValue("tx/micGainDb", 20.0);
    pair.from.sync();

    CopyAllSettings(pair.from, pair.to);

    REQUIRE(pair.to.value("tx/micGainDb").toDouble() == 20.0);
}

TEST_CASE("CopyAllSettings leaves a destination key alone when the source doesn't have it", "[gui]") {
    TempSettingsPair pair;
    pair.to.setValue("oc/pinMapBand40m", 3);
    pair.from.setValue("tx/micGainDb", 20.0);
    pair.from.sync();

    CopyAllSettings(pair.from, pair.to);

    // Import only ever adds/overwrites keys the profile actually
    // contains - it must never delete settings the profile doesn't
    // mention (operator_profile.hpp's own "does NOT clear `to` first"
    // remark).
    REQUIRE(pair.to.value("oc/pinMapBand40m").toInt() == 3);
}

TEST_CASE("CopyAllSettings on an empty source leaves the destination unchanged", "[gui]") {
    TempSettingsPair pair;
    pair.to.setValue("tx/micGainDb", 20.0);

    CopyAllSettings(pair.from, pair.to);

    REQUIRE(pair.to.value("tx/micGainDb").toDouble() == 20.0);
    REQUIRE(pair.to.allKeys().size() == 1);
}

TEST_CASE("CopyAllSettings never copies the TCI access token, in either direction", "[gui]") {
    // Export: live -> profile file. The file is meant to be shared, so it must not carry the token.
    {
        TempSettingsPair pair;
        pair.from.setValue("tci/accessToken", QString("0123456789abcdef0123456789abcdef"));
        pair.from.setValue("tci/bindHostPort", QString("0.0.0.0:50001"));
        pair.from.sync();
        CopyAllSettings(pair.from, pair.to);
        pair.to.sync();
        REQUIRE_FALSE(pair.to.contains("tci/accessToken"));
        REQUIRE(pair.to.value("tci/bindHostPort").toString() == "0.0.0.0:50001"); // everything else still copies
    }
    // Import: profile file -> live. Someone else's profile must not overwrite the operator's own token.
    {
        TempSettingsPair pair;
        pair.to.setValue("tci/accessToken", QString("my-own-token"));
        pair.from.setValue("tci/accessToken", QString("token-from-a-shared-file"));
        pair.from.sync();
        CopyAllSettings(pair.from, pair.to);
        REQUIRE(pair.to.value("tci/accessToken").toString() == "my-own-token");
    }
}

TEST_CASE("IsSecretSettingKey matches the token key case-insensitively and nothing else", "[gui]") {
    REQUIRE(IsSecretSettingKey("tci/accessToken"));
    REQUIRE(IsSecretSettingKey("TCI/ACCESSTOKEN"));
    REQUIRE_FALSE(IsSecretSettingKey("tci/bindHostPort"));
    REQUIRE_FALSE(IsSecretSettingKey("tci/remoteTx/maxPttSeconds"));
    REQUIRE_FALSE(IsSecretSettingKey("tx/micGainDb"));
    REQUIRE_FALSE(IsSecretSettingKey(""));
}

TEST_CASE("CopyAllSettings can skip settings tied to one PC", "[gui]") {
    TempSettingsPair pair;
    pair.from.setValue("audio/outputDeviceId", "{other-pc-device}");
    pair.from.setValue("network/adapterId", "other-adapter");
    pair.from.setValue("rotator/port", "COM9");
    pair.from.setValue("tx/micGainDb", 6.0);
    pair.to.setValue("audio/outputDeviceId", "{this-pc-device}");

    CopyAllSettings(pair.from, pair.to, true);
    CHECK(pair.to.value("audio/outputDeviceId").toString() == "{this-pc-device}");
    CHECK_FALSE(pair.to.contains("network/adapterId"));
    CHECK_FALSE(pair.to.contains("rotator/port"));
    CHECK(pair.to.value("tx/micGainDb").toDouble() == 6.0);

    CopyAllSettings(pair.from, pair.to, false);
    CHECK(pair.to.value("audio/outputDeviceId").toString() == "{other-pc-device}");
    CHECK(pair.to.value("rotator/port").toString() == "COM9");
}

TEST_CASE("IsMachineSpecificSettingKey matches device keys only", "[gui]") {
    CHECK(IsMachineSpecificSettingKey("vac2/inputDeviceId"));
    CHECK(IsMachineSpecificSettingKey("Network/AdapterId"));
    CHECK_FALSE(IsMachineSpecificSettingKey("tx/micGainDb"));
}

#include <QDir>
#include <QFile>

TEST_CASE("Embedded files round-trip through a profile and never reach the settings copy", "[gui]") {
    QTemporaryDir src, dst, work;
    {
        QFile f(src.filePath("voice_keyer_slot0.wav"));
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QByteArray("RIFF\0\1\2\3binary", 15));
    }
    { QFile f(src.filePath("other.log")); REQUIRE(f.open(QIODevice::WriteOnly)); f.write("skip me"); }

    QSettings profile(work.filePath("p.ini"), QSettings::IniFormat);
    profile.setValue("tx/micGainDb", 3.0);
    const std::vector<ProfileFileFolder> from{{"appdata", src.path(), {"voice_keyer_slot*.wav"}}};
    CHECK(EmbedFilesInProfile(profile, from) == 1);
    profile.sync();
    CHECK(CountSettings(profile) == 1);

    QSettings reread(work.filePath("p.ini"), QSettings::IniFormat);
    QSettings live(work.filePath("live.ini"), QSettings::IniFormat);
    CopyAllSettings(reread, live);
    CHECK(live.allKeys() == QStringList{"tx/micGainDb"});

    const std::vector<ProfileFileFolder> to{{"appdata", dst.filePath("new/folder"), {"*"}}};
    CHECK(RestoreFilesFromProfile(reread, to) == 1);
    QFile out(dst.filePath("new/folder/voice_keyer_slot0.wav"));
    REQUIRE(out.open(QIODevice::ReadOnly));
    CHECK(out.readAll() == QByteArray("RIFF\0\1\2\3binary", 15));
    CHECK_FALSE(QFile::exists(dst.filePath("new/folder/other.log")));
}

TEST_CASE("RestoreFilesFromProfile ignores names that try to leave the folder", "[gui]") {
    QTemporaryDir dir, work;
    QSettings profile(work.filePath("p.ini"), QSettings::IniFormat);
    profile.setValue("__files__/appdata/ok.txt", QString::fromLatin1(QByteArray("hi").toBase64()));
    profile.setValue("__files__/appdata/sub/evil.txt", QString::fromLatin1(QByteArray("x").toBase64()));
    profile.setValue("__files__/appdata/../evil2.txt", QString::fromLatin1(QByteArray("x").toBase64()));
    const std::vector<ProfileFileFolder> to{{"appdata", dir.filePath("d"), {"*"}}};
    CHECK(RestoreFilesFromProfile(profile, to) == 1);
    CHECK(QFile::exists(dir.filePath("d/ok.txt")));
    CHECK_FALSE(QFile::exists(dir.filePath("evil2.txt")));
    CHECK_FALSE(QFile::exists(dir.filePath("d/evil.txt")));
}

TEST_CASE("The QRZ Logbook API key is treated as a secret", "[gui]") {
    CHECK(IsSecretSettingKey("qrz/logbookApiKey"));
    CHECK_FALSE(IsSecretSettingKey("qrz/uploadEnabled"));
    CHECK(IsSecretSettingKey("clublog/password"));
    CHECK(IsSecretSettingKey("eqsl/password"));
    CHECK(IsSecretSettingKey("clusterdx/apiToken"));
}

TEST_CASE("The remembered Remote Radio token never goes into a settings export or in from one", "[gui]") {
    CHECK(IsSecretSettingKey("remoteRadio/token"));
    CHECK(IsSecretSettingKey("REMOTERADIO/TOKEN"));
    CHECK_FALSE(IsSecretSettingKey("remoteRadio/rememberToken"));

    TempSettingsPair pair;
    pair.from.setValue("remoteRadio/token", "someone-elses-token");
    pair.from.setValue("remoteRadio/rememberToken", true);
    pair.to.setValue("remoteRadio/token", "my-own-token");
    CopyAllSettings(pair.from, pair.to);
    CHECK(pair.to.value("remoteRadio/token").toString() == "my-own-token");
    CHECK(pair.to.value("remoteRadio/rememberToken").toBool());
}

TEST_CASE("An imported profile can only restore the kinds of file an export puts in", "[gui]") {
    QTemporaryDir dir;
    QSettings profile(dir.filePath("p.ini"), QSettings::IniFormat);
    profile.setValue("__files__/beeps/good.WAV", "AAAA");
    profile.setValue("__files__/beeps/tqsl.exe", "AAAA");
    profile.setValue("__files__/beeps/tqsl.wav.bat", "AAAA");
    CHECK(RestoreFilesFromProfile(profile, {{"beeps", dir.filePath("out"), {"*.wav"}}}) == 1);
    CHECK(QFile::exists(dir.filePath("out/good.WAV")));
    CHECK_FALSE(QFile::exists(dir.filePath("out/tqsl.exe")));
}

TEST_CASE("An imported profile cannot name another program as TQSL", "[gui]") {
    QTemporaryDir dir;
    for (const char* bad : {"C:/Temp/evil.exe", "C:/Temp/tqsl.bat", "//server/share/tqsl.exe", "tqsl.exe"}) {
        QSettings from(dir.filePath("from.ini"), QSettings::IniFormat);
        QSettings to(dir.filePath("to.ini"), QSettings::IniFormat);
        from.setValue("lotw/tqslPath", bad);
        CopyAllSettings(from, to);
        CHECK_FALSE(to.contains("lotw/tqslPath"));
    }
    QSettings from(dir.filePath("from.ini"), QSettings::IniFormat);
    QSettings to(dir.filePath("to.ini"), QSettings::IniFormat);
    from.setValue("lotw/tqslPath", "C:/Program Files (x86)/TrustedQSL/tqsl.exe");
    CopyAllSettings(from, to);
    CHECK(to.value("lotw/tqslPath").toString() == "C:/Program Files (x86)/TrustedQSL/tqsl.exe");
}
