#include "wsjtx_link.hpp"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDataStream>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QUdpSocket>

#include "hl2/logbook/adif.hpp"

using namespace hl2::gui;

namespace {

void Text(QDataStream& out, const QByteArray& text) {
    out << static_cast<quint32>(text.size());
    out.writeRawData(text.constData(), static_cast<int>(text.size()));
}

QByteArray Header(quint32 type) {
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_4);
    out << quint32(0xadbccbda) << quint32(2) << type;
    Text(out, "WSJT-X");
    return bytes;
}

QByteArray StatusDatagram() {
    QByteArray bytes = Header(1);
    QDataStream out(&bytes, QIODevice::WriteOnly | QIODevice::Append);
    out.setVersion(QDataStream::Qt_5_4);
    out << quint64(14074000);
    Text(out, "FT8"); Text(out, "K1ABC"); Text(out, "-10"); Text(out, "FT8");
    out << true << false << true << quint32(1500) << quint32(1500);
    Text(out, "G4XYZ"); Text(out, "IO91"); Text(out, "FN42");
    return bytes;
}

QByteArray DecodeDatagram() {
    QByteArray bytes = Header(2);
    QDataStream out(&bytes, QIODevice::WriteOnly | QIODevice::Append);
    out.setVersion(QDataStream::Qt_5_4);
    out << true << quint32(3723000) << qint32(-12) << 0.2 << quint32(1234);
    Text(out, "~"); Text(out, "CQ DX K1ABC FN42");
    out << false << false;
    return bytes;
}

QByteArray AdifDatagram(const QByteArray& adif) {
    QByteArray bytes = Header(12);
    QDataStream out(&bytes, QIODevice::WriteOnly | QIODevice::Append);
    out.setVersion(QDataStream::Qt_5_4);
    Text(out, adif);
    return bytes;
}

} // namespace

TEST_CASE("WSJT-X Link reads status, decode and logged contact messages", "[wsjtxlink]") {
    const auto status = ParseWsjtxLinkDatagram(StatusDatagram());
    REQUIRE(status);
    CHECK(status->dialHz == 14074000u);
    CHECK(status->mode == "FT8");
    CHECK(status->dxCall == "K1ABC");
    CHECK(status->dxGrid == "FN42");

    const auto decode = ParseWsjtxLinkDatagram(DecodeDatagram());
    REQUIRE(decode);
    CHECK(decode->isNew);
    CHECK_FALSE(decode->offAir);
    CHECK(decode->snrDb == -12);
    CHECK(decode->toneHz == 1234u);
    CHECK(decode->message == "CQ DX K1ABC FN42");

    const auto logged = ParseWsjtxLinkDatagram(AdifDatagram("<CALL:5>K1ABC <EOR>"));
    REQUIRE(logged);
    CHECK(logged->adif == "<CALL:5>K1ABC <EOR>");
}

TEST_CASE("WSJT-X Link ignores foreign, cut short and oversized datagrams", "[wsjtxlink]") {
    CHECK_FALSE(ParseWsjtxLinkDatagram("hello"));
    const QByteArray whole = DecodeDatagram();
    for (qsizetype n = 0; n < whole.size() - 2; ++n) CHECK_FALSE(ParseWsjtxLinkDatagram(whole.left(n)));

    QByteArray huge = Header(12);
    huge.append(QByteArray::fromHex("7fffffff"));
    CHECK_FALSE(ParseWsjtxLinkDatagram(huge));
}

TEST_CASE("WSJT-X Link finds the sending station in a decoded message", "[wsjtxlink]") {
    const auto cq = SenderOfDecodedMessage("CQ DX K1ABC FN42");
    REQUIRE(cq);
    CHECK(cq->call == "K1ABC");
    CHECK(cq->grid == "FN42");

    const auto reply = SenderOfDecodedMessage("G4XYZ <K1ABC> RR73");
    REQUIRE(reply);
    CHECK(reply->call == "K1ABC");
    CHECK(reply->grid.isEmpty());

    CHECK_FALSE(SenderOfDecodedMessage("TNX 73 GL"));
}

TEST_CASE("An FT4 contact logged as MFSK is stored as FT4", "[wsjtxlink][adif]") {
    const auto qsos = hl2::logbook::ImportAdif("<CALL:5>K1ABC <QSO_DATE:8>20261218 <TIME_ON:6>070000 <MODE:4>MFSK <SUBMODE:3>FT4 <EOR>");
    REQUIRE(qsos.size() == 1);
    CHECK(qsos[0].mode == "FT4");
}

TEST_CASE("WSJT-X Link receives over UDP on this PC", "[wsjtxlink]") {
    int argc = 0;
    std::unique_ptr<QCoreApplication> app;
    if (!QCoreApplication::instance()) app = std::make_unique<QCoreApplication>(argc, nullptr);

    int decodes = 0;
    QString modeAtDecode;
    WsjtxLink::Handlers handlers;
    handlers.decode = [&](const WsjtxLinkMessage&, const WsjtxLinkMessage& status) { ++decodes; modeAtDecode = status.mode; };
    WsjtxLink link(handlers);
    CHECK_FALSE(link.Start("not an address", 2237));
    REQUIRE(link.Start("127.0.0.1", 0));   // any free port, so a running WSJT-X or app is not in the way

    QUdpSocket sender;
    sender.writeDatagram(StatusDatagram(), QHostAddress::LocalHost, link.Port());
    sender.writeDatagram(DecodeDatagram(), QHostAddress::LocalHost, link.Port());
    QElapsedTimer waited;
    waited.start();
    while (decodes == 0 && waited.elapsed() < 2000) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    CHECK(decodes == 1);
    CHECK(modeAtDecode == "FT8");
}
