#include <QCoreApplication>
#include <QFile>
#include <QHostAddress>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <functional>

#include "services/TtsClient.h"

using namespace yed;

namespace {

int gFailures = 0;

void check(bool cond, const char *expr, int line) {
    if (!cond) {
        ++gFailures;
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
    }
}

#define CHECK(x) check((x), #x, __LINE__)
#define CHECK_EQ(a, b)                                                                 \
    do {                                                                               \
        const auto _va = (a);                                                          \
        const auto _vb = (b);                                                          \
        if (!(_va == _vb)) {                                                           \
            ++gFailures;                                                               \
            std::fprintf(stderr, "FAIL line %d: %s != %s\n", __LINE__, #a, #b);        \
        }                                                                              \
    } while (0)

void appendLe16(QByteArray &out, quint16 v) {
    out.append(char(v & 0xff));
    out.append(char((v >> 8) & 0xff));
}

void appendLe32(QByteArray &out, quint32 v) {
    out.append(char(v & 0xff));
    out.append(char((v >> 8) & 0xff));
    out.append(char((v >> 16) & 0xff));
    out.append(char((v >> 24) & 0xff));
}

QByteArray makeWav(int dataBytes = 320) {
    QByteArray out;
    out.reserve(44 + dataBytes);
    out.append("RIFF");
    appendLe32(out, quint32(36 + dataBytes));
    out.append("WAVE");
    out.append("fmt ");
    appendLe32(out, 16);
    appendLe16(out, 1);
    appendLe16(out, 1);
    appendLe32(out, 24000);
    appendLe32(out, 48000);
    appendLe16(out, 2);
    appendLe16(out, 16);
    out.append("data");
    appendLe32(out, quint32(dataBytes));
    out.append(QByteArray(dataBytes, '\0'));
    return out;
}

const QByteArray kVoiceJson = R"JSON({
  "voices": [
    {"id":"mock_tone","engine":"mock","desc":"测试音","enabled":true},
    {"id":"girl_real","engine":"indextts","desc":"女孩","enabled":true},
    {"id":"girl_english_gentle","engine":"indextts","desc":"温柔英语","enabled":true},
    {"id":"man_tingli_school_kaoshi","engine":"indextts","desc":"校园听力","enabled":true},
    {"id":"woman_tingli_kaoshi_english","engine":"indextts","desc":"英语听力","enabled":true}
  ],
  "count": 5
})JSON";

class MockGateway {
public:
    QTcpServer server;
    int ttsRequests = 0;
    QByteArray lastBody;
    QByteArray registryBody;
    bool failTts = false;

    MockGateway() {
        if (!server.listen(QHostAddress::LocalHost, 0)) {
            std::fprintf(stderr, "mock server listen failed\n");
            return;
        }
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this]() {
            while (QTcpSocket *s = server.nextPendingConnection()) {
                s->setProperty("buf", QByteArray());
                s->setProperty("done", false);
                QObject::connect(s, &QTcpSocket::readyRead, s, [this, s]() {
                    if (s->property("done").toBool()) return;
                    QByteArray b = s->property("buf").toByteArray() + s->readAll();
                    s->setProperty("buf", b);
                    const int headerEnd = b.indexOf("\r\n\r\n");
                    if (headerEnd < 0) return;
                    const QByteArray head = b.left(headerEnd);
                    const QByteArray body = b.mid(headerEnd + 4);
                    int contentLen = 0;
                    const QList<QByteArray> lines = head.split('\n');
                    for (const QByteArray &line : lines) {
                        if (line.toLower().startsWith("content-length:")) {
                            contentLen = line.mid(15).trimmed().toInt();
                        }
                    }
                    if (body.size() < contentLen) return;
                    s->setProperty("done", true);

                    const QByteArray first = lines.value(0).trimmed();
                    const QList<QByteArray> parts = first.split(' ');
                    const QByteArray method = parts.value(0);
                    const QByteArray path = parts.value(1);

                    int status = 200;
                    QByteArray statusText = "OK";
                    QByteArray contentType = "application/json";
                    QByteArray resp;
                    if (method == "GET" && path == "/health") {
                        resp = R"({"ok":true})";
                    } else if (method == "GET" && path == "/voices") {
                        resp = kVoiceJson;
                    } else if (method == "GET" && path == "/api/services.php" && !registryBody.isEmpty()) {
                        resp = registryBody;
                    } else if (method == "POST" && path == "/tts") {
                        ++ttsRequests;
                        lastBody = body.left(contentLen);
                        if (failTts) {
                            status = 500;
                            statusText = "Internal Server Error";
                            resp = QByteArrayLiteral("{\"detail\":\"worker 未启动\"}");
                        } else {
                            contentType = "audio/wav";
                            resp = makeWav();
                        }
                    } else {
                        status = 404;
                        statusText = "Not Found";
                        resp = QByteArrayLiteral("{\"detail\":\"not found\"}");
                    }
                    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + " " + statusText + "\r\n";
                    out += "Content-Type: " + contentType + "\r\n";
                    out += "Content-Length: " + QByteArray::number(resp.size()) + "\r\n";
                    out += "Connection: close\r\n\r\n";
                    out += resp;
                    s->write(out);
                    s->flush();
                    s->disconnectFromHost();
                });
                QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }

    QString baseUrl() const {
        return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    }
};

bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 5000) {
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return pred();
}

void pumpEvents(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
}

}  // namespace

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    MockGateway gw;
    CHECK(gw.server.isListening());
    if (!gw.server.isListening()) return 1;

    QTemporaryDir tmp;
    CHECK(tmp.isValid());

    TtsClient client;
    client.setCacheDir(tmp.path());
    CHECK_EQ(client.cacheDir(), tmp.path());
    client.setBaseUrl(gw.baseUrl());
    CHECK_EQ(client.baseUrl(), gw.baseUrl());

    // 1) 自动发现网关
    QString discovered;
    QStringList discoveryFailed;
    QObject::connect(&client, &TtsClient::gatewayDiscovered, [&](const QString &url) { discovered = url; });
    QObject::connect(&client, &TtsClient::gatewayDiscoveryFailed,
                     [&](const QStringList &urls) { discoveryFailed = urls; });
    client.discoverGateway(gw.baseUrl());
    CHECK(waitUntil([&]() { return !discovered.isEmpty() || !discoveryFailed.isEmpty(); }));
    CHECK_EQ(discovered, gw.baseUrl());
    CHECK(discoveryFailed.isEmpty());

    // 1.5) 经 NAS 服务注册页发现网关：保存地址不可用 → GET /api/services.php → 找到 TTS Gateway
    gw.registryBody = QStringLiteral(R"({"ok":true,"hosts":[{"host":"Test","ip":"127.0.0.1","online":true,"services":[{"name":"TTS Gateway","port":%1,"proto":"http","is_up":true,"online":true}]}]})")
                          .arg(gw.server.serverPort())
                          .toUtf8();
    {
        TtsClient viaRegistry;
        viaRegistry.setCacheDir(tmp.path() + QStringLiteral("/registry-cache"));
        QString found;
        QStringList failed;
        QObject::connect(&viaRegistry, &TtsClient::gatewayDiscovered,
                         [&](const QString &url) { found = url; });
        QObject::connect(&viaRegistry, &TtsClient::gatewayDiscoveryFailed,
                         [&](const QStringList &urls) { failed = urls; });
        viaRegistry.discoverGateway(QStringLiteral("http://127.0.0.1:1"), gw.baseUrl());
        CHECK(waitUntil([&]() { return !found.isEmpty() || !failed.isEmpty(); }, 5000));
        CHECK_EQ(found, gw.baseUrl());
        CHECK(failed.isEmpty());
        CHECK_EQ(viaRegistry.baseUrl(), gw.baseUrl());
    }

    // 2) 读取音色
    QVector<VoiceInfo> voices;
    QString voicesError;
    QObject::connect(&client, &TtsClient::voicesReady,
                     [&](const QVector<VoiceInfo> &v) { voices = v; });
    QObject::connect(&client, &TtsClient::voicesFailed,
                     [&](const QString &m) { voicesError = m; });
    client.fetchVoices();
    CHECK(waitUntil([&]() { return !voices.isEmpty() || !voicesError.isEmpty(); }));
    CHECK(voicesError.isEmpty());
    CHECK_EQ(voices.size(), 5);
    CHECK_EQ(VoiceSelector::pickVoice(voices, QStringLiteral("EN")), QStringLiteral("girl_english_gentle"));
    CHECK_EQ(VoiceSelector::pickVoice(voices, QStringLiteral("ZH")), QStringLiteral("man_tingli_school_kaoshi"));

    // 3) 合成英文并写入缓存
    QString readyId;
    QString readyPath;
    QString failedId;
    QString failedMsg;
    QObject::connect(&client, &TtsClient::synthesisReady,
                     [&](const QString &id, const QString &path) {
                         readyId = id;
                         readyPath = path;
                     });
    QObject::connect(&client, &TtsClient::synthesisFailed,
                     [&](const QString &id, const QString &msg) {
                         failedId = id;
                         failedMsg = msg;
                     });

    const QString expectedPath = client.cacheFileForKey(QStringLiteral("child"),
                                                        QStringLiteral("girl_english_gentle"),
                                                        QStringLiteral("EN"));
    client.synthesize(QStringLiteral("child"), QStringLiteral("girl_english_gentle"),
                      QStringLiteral("EN"), QStringLiteral("req-1"));
    CHECK(waitUntil([&]() { return !readyId.isEmpty() || !failedMsg.isEmpty(); }));
    CHECK_EQ(readyId, QStringLiteral("req-1"));
    CHECK_EQ(readyPath, expectedPath);
    CHECK(failedMsg.isEmpty());
    CHECK_EQ(gw.ttsRequests, 1);
    CHECK(QFile::exists(readyPath));
    {
        const QJsonObject obj = QJsonDocument::fromJson(gw.lastBody).object();
        CHECK_EQ(obj.value(QStringLiteral("text")).toString(), QStringLiteral("child"));
        CHECK_EQ(obj.value(QStringLiteral("voice")).toString(), QStringLiteral("girl_english_gentle"));
        CHECK_EQ(obj.value(QStringLiteral("lang")).toString(), QStringLiteral("EN"));
        CHECK_EQ(obj.value(QStringLiteral("speed")).toDouble(), 1.0);
    }

    // 4) 相同文本/音色/语言第二次直接走缓存，不再请求网关
    readyId.clear();
    readyPath.clear();
    client.synthesize(QStringLiteral("child"), QStringLiteral("girl_english_gentle"),
                      QStringLiteral("EN"), QStringLiteral("req-2"));
    CHECK(waitUntil([&]() { return !readyId.isEmpty() || !failedMsg.isEmpty(); }));
    CHECK_EQ(readyId, QStringLiteral("req-2"));
    CHECK_EQ(readyPath, expectedPath);
    pumpEvents(150);
    CHECK_EQ(gw.ttsRequests, 1);

    // 5) 中文合成
    readyId.clear();
    readyPath.clear();
    client.synthesize(QStringLiteral("体育课"), QStringLiteral("man_tingli_school_kaoshi"),
                      QStringLiteral("ZH"), QStringLiteral("req-3"));
    CHECK(waitUntil([&]() { return !readyId.isEmpty() || !failedMsg.isEmpty(); }));
    CHECK_EQ(readyId, QStringLiteral("req-3"));
    CHECK_EQ(gw.ttsRequests, 2);
    {
        const QJsonObject obj = QJsonDocument::fromJson(gw.lastBody).object();
        CHECK_EQ(obj.value(QStringLiteral("text")).toString(), QStringLiteral("体育课"));
        CHECK_EQ(obj.value(QStringLiteral("lang")).toString(), QStringLiteral("ZH"));
    }

    // 6) 网关错误时给出明确错误
    gw.failTts = true;
    failedId.clear();
    failedMsg.clear();
    client.synthesize(QStringLiteral("friend"), QStringLiteral("girl_english_gentle"),
                      QStringLiteral("EN"), QStringLiteral("req-4"));
    CHECK(waitUntil([&]() { return !failedMsg.isEmpty(); }, 5000));
    CHECK_EQ(failedId, QStringLiteral("req-4"));
    CHECK(failedMsg.contains(QStringLiteral("语音合成失败")));
    CHECK(failedMsg.contains(QStringLiteral("worker 未启动")));

    if (gFailures == 0) {
        std::printf("ALL tts client tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d tts client test(s) failed\n", gFailures);
    return 1;
}