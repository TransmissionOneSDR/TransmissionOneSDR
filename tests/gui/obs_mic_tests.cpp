#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <functional>
#include <vector>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QWebSocket>
#include <QWebSocketServer>

#include "obs_mic.hpp"

using hl2::gui::ObsMic;

namespace {
void EnsureApp() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char arg0[] = "hl2_tests";
    static char* argv[] = {arg0, nullptr};
    static QCoreApplication app(argc, argv);
}

bool SpinUntil(const std::function<bool()>& done, int timeoutMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (!done()) {
        if (timer.elapsed() > timeoutMs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return true;
}

void Spin(int ms) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}
}  // namespace

TEST_CASE("OBS microphone: the authentication string is OBS WebSocket 5's (the example from its own documentation)", "[obs]") {
    CHECK(ObsMic::AuthString("supersecretpassword", "lM1GncleQOaCu9lT1yeUZhFYnqhsLLP1G5lAGo3ixaI=", "+IxH4CnCiqpX1rM9scsNynZzbOe4KhDeYcTNS3PDaeY=") ==
          "1Ct943GAT+6YQUUX47Ia/ncufilbe6+oD6lY+5kaCu4=");
}

TEST_CASE("OBS microphone: it signs in with the password, keeps the mic muted until the transmitter keys, closes it a moment after unkey, and puts the mic back as it was", "[obs]") {
    EnsureApp();
    QWebSocketServer server("fake-obs", QWebSocketServer::NonSecureMode);
    REQUIRE(server.listen(QHostAddress::LocalHost, 0));
    const QString salt = "lM1GncleQOaCu9lT1yeUZhFYnqhsLLP1G5lAGo3ixaI=";
    const QString challenge = "+IxH4CnCiqpX1rM9scsNynZzbOe4KhDeYcTNS3PDaeY=";
    std::vector<bool> mutes;   // every SetInputMute the fake OBS received
    QString inputSeen;
    bool signedIn = false;
    QObject::connect(&server, &QWebSocketServer::newConnection, [&] {
        QWebSocket* socket = server.nextPendingConnection();
        const auto send = [socket](int op, const QJsonObject& d) {
            socket->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{{"op", op}, {"d", d}}).toJson(QJsonDocument::Compact)));
        };
        QObject::connect(socket, &QWebSocket::textMessageReceived, socket, [&, socket, send](const QString& text) {
            const QJsonObject m = QJsonDocument::fromJson(text.toUtf8()).object();
            const QJsonObject d = m["d"].toObject();
            if (m["op"].toInt() == 1) {
                if (d["authentication"].toString() == ObsMic::AuthString("pw", salt, challenge)) {
                    signedIn = true;
                    send(2, {{"negotiatedRpcVersion", 1}});
                } else {
                    socket->close();   // a wrong password
                }
            } else if (m["op"].toInt() == 6) {
                const QString type = d["requestType"].toString();
                const QJsonObject data = d["requestData"].toObject();
                inputSeen = data["inputName"].toString();
                QJsonObject response{{"requestType", type}, {"requestId", d["requestId"]}, {"requestStatus", QJsonObject{{"result", true}, {"code", 100}}}};
                if (type == "GetInputMute") response["responseData"] = QJsonObject{{"inputMuted", false}};   // OBS had the mic open
                if (type == "SetInputMute") mutes.push_back(data["inputMuted"].toBool());
                send(7, response);
            }
        });
        send(0, {{"obsWebSocketVersion", "5.0.0"}, {"rpcVersion", 1}, {"authentication", QJsonObject{{"challenge", challenge}, {"salt", salt}}}});
    });

    ObsMic obs;
    ObsMic::Settings settings;
    settings.enabled = true;
    settings.port = server.serverPort();
    settings.input = "Mic/Aux";
    settings.holdMs = 100;
    obs.Apply(settings, "wrong");   // a wrong password never gets in
    Spin(800);
    REQUIRE_FALSE(obs.Connected());
    REQUIRE_FALSE(signedIn);
    obs.Apply(settings, "pw");
    REQUIRE(SpinUntil([&] { return obs.Connected() && !mutes.empty(); }));
    REQUIRE(inputSeen == "Mic/Aux");
    REQUIRE(mutes.back() == true);   // closed as soon as it is connected
    obs.SetKeyed(true);
    REQUIRE(SpinUntil([&] { return mutes.back() == false; }));   // open while transmitting
    obs.SetKeyed(false);
    REQUIRE(SpinUntil([&] { return mutes.back() == true; }));   // closed again a moment after unkey
    settings.enabled = false;
    obs.Apply(settings, "pw");
    REQUIRE(SpinUntil([&] { return mutes.back() == false; }));   // switched off: the mic is back as OBS had it (open)
}

TEST_CASE("OBS microphone: after a dropped link it still puts the mic back as OBS first had it", "[obs]") {
    EnsureApp();
    QWebSocketServer server("fake-obs", QWebSocketServer::NonSecureMode);
    REQUIRE(server.listen(QHostAddress::LocalHost, 0));
    bool obsMuted = false;   // the fake OBS remembers what it was last told
    int connections = 0;
    std::vector<bool> mutes;
    QWebSocket* current = nullptr;
    QObject::connect(&server, &QWebSocketServer::newConnection, [&] {
        QWebSocket* socket = server.nextPendingConnection();
        current = socket;
        ++connections;
        const auto send = [socket](int op, const QJsonObject& d) {
            socket->sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject{{"op", op}, {"d", d}}).toJson(QJsonDocument::Compact)));
        };
        QObject::connect(socket, &QWebSocket::textMessageReceived, socket, [&, send](const QString& text) {
            const QJsonObject m = QJsonDocument::fromJson(text.toUtf8()).object();
            const QJsonObject d = m["d"].toObject();
            if (m["op"].toInt() == 1) {
                send(2, {{"negotiatedRpcVersion", 1}});
            } else if (m["op"].toInt() == 6) {
                const QString type = d["requestType"].toString();
                QJsonObject response{{"requestType", type}, {"requestId", d["requestId"]}, {"requestStatus", QJsonObject{{"result", true}, {"code", 100}}}};
                if (type == "GetInputMute") response["responseData"] = QJsonObject{{"inputMuted", obsMuted}};
                if (type == "SetInputMute") {
                    obsMuted = d["requestData"].toObject()["inputMuted"].toBool();
                    mutes.push_back(obsMuted);
                }
                send(7, response);
            }
        });
        send(0, {{"obsWebSocketVersion", "5.0.0"}, {"rpcVersion", 1}});
    });

    ObsMic obs;
    ObsMic::Settings settings;
    settings.enabled = true;
    settings.port = server.serverPort();
    settings.input = "Mic/Aux";
    obs.Apply(settings, "");
    REQUIRE(SpinUntil([&] { return !mutes.empty(); }, 12000));   // room for one retry
    REQUIRE(obsMuted);
    current->close();   // the link drops while the program has the mic muted
    REQUIRE(SpinUntil([&] { return connections == 2 && mutes.size() >= 2; }, 12000));   // the retry is every five seconds
    settings.enabled = false;
    obs.Apply(settings, "");
    REQUIRE(SpinUntil([&] { return !obsMuted; }));
}
