#include <QByteArray>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QVector>

#include <cstdio>
#include <functional>

#include "core/DictationData.h"
#include "core/DictationSequence.h"
#include "core/VoiceSelector.h"
#include "services/AudioPlayer.h"
#include "services/DictationController.h"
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

QByteArray makeWav(int dataBytes = 480) {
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
    {"id":"mock_tone","engine":"mock","enabled":true},
    {"id":"girl_english_gentle","engine":"indextts","enabled":true},
    {"id":"man_tingli_school_kaoshi","engine":"indextts","enabled":true},
    {"id":"woman_tingli_kaoshi_english","engine":"indextts","enabled":true}
  ],
  "count": 4
})JSON";

class MockGateway {
public:
    QTcpServer server;
    QVector<QJsonObject> ttsRequests;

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
                    const QList<QByteArray> parts = lines.value(0).trimmed().split(' ');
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
                    } else if (method == "POST" && path == "/tts") {
                        ttsRequests.push_back(QJsonDocument::fromJson(body.left(contentLen)).object());
                        contentType = "audio/wav";
                        resp = makeWav();
                    } else {
                        status = 404;
                        statusText = "Not Found";
                        resp = R"({"detail":"not found"})";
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

bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 12000) {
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

struct Transition {
    int pos = -1;
    DictationPhase phase = DictationPhase::Idle;
    bool operator==(const Transition &o) const { return pos == o.pos && phase == o.phase; }
};

}  // namespace

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    qputenv("YED_AUDIO_FAKE", "1");

    WordBook book;
    QString loadError;
    CHECK(book.loadFromFile(QStringLiteral(YED_SOURCE_DIR "/data/english_grade4_upper.json"), &loadError));
    CHECK_EQ(book.units.size(), 6);
    if (book.units.isEmpty()) return 1;

    MockGateway gw;
    CHECK(gw.server.isListening());
    QTemporaryDir tmp;
    TtsClient tts;
    tts.setCacheDir(tmp.path());
    tts.setBaseUrl(gw.baseUrl());

    QVector<VoiceInfo> voices;
    QString voicesError;
    QObject::connect(&tts, &TtsClient::voicesReady, [&](const QVector<VoiceInfo> &v) { voices = v; });
    QObject::connect(&tts, &TtsClient::voicesFailed, [&](const QString &m) { voicesError = m; });
    tts.fetchVoices();
    CHECK(waitUntil([&]() { return !voices.isEmpty() || !voicesError.isEmpty(); }));
    CHECK(voicesError.isEmpty());
    CHECK_EQ(voices.size(), 4);

    AudioPlayer audio;
    DictationController ctrl(&tts, &audio);
    ctrl.setPauseSeconds(1);
    ctrl.setVoices(VoiceSelector::pickVoice(voices, QStringLiteral("EN")),
                   VoiceSelector::pickVoice(voices, QStringLiteral("ZH")));
    CHECK_EQ(ctrl.englishVoice(), QStringLiteral("girl_english_gentle"));
    CHECK_EQ(ctrl.chineseVoice(), QStringLiteral("man_tingli_school_kaoshi"));

    Unit unit = book.units.first();
    unit.words = {unit.words.at(0), unit.words.at(1)};  // 体育（课）/PE + 工作；职业/job

    QVector<Transition> transitions;
    int lastPos = -2;
    int lastPhase = -1;
    bool finished = false;
    bool finishedWasAuto = false;
    QObject::connect(&ctrl, &DictationController::stateChanged, [&]() {
        if (ctrl.phase() == DictationPhase::Idle) return;  // 忽略 start/stop 时的清零状态
        if (ctrl.currentPos() != lastPos || int(ctrl.phase()) != lastPhase) {
            lastPos = ctrl.currentPos();
            lastPhase = int(ctrl.phase());
            transitions.push_back({lastPos, ctrl.phase()});
        }
    });
    QObject::connect(&ctrl, &DictationController::finished, [&](bool autoMode) {
        finished = true;
        finishedWasAuto = autoMode;
    });

    // ---------- 1) 单元自动听写：每个词英2→中2→停顿1秒→下一词 ----------
    CHECK(ctrl.startAuto(unit, 0));
    CHECK(waitUntil([&]() { return finished; }, 12000));
    CHECK(finishedWasAuto);
    CHECK(!ctrl.isActive());
    CHECK(ctrl.phase() == DictationPhase::Finished);
    CHECK_EQ(ctrl.currentPos(), 1);

    const QVector<Transition> expected = {
        {0, DictationPhase::EnglishFirst},
        {0, DictationPhase::EnglishSecond},
        {0, DictationPhase::ChineseFirst},
        {0, DictationPhase::ChineseSecond},
        {0, DictationPhase::Pause},
        {1, DictationPhase::EnglishFirst},
        {1, DictationPhase::EnglishSecond},
        {1, DictationPhase::ChineseFirst},
        {1, DictationPhase::ChineseSecond},
        {1, DictationPhase::Pause},
        {1, DictationPhase::Finished},
    };
    if (transitions != expected) {
        ++gFailures;
        std::fprintf(stderr, "FAIL auto transitions mismatch, got %d:\n", int(transitions.size()));
        for (const Transition &t : transitions) {
            std::fprintf(stderr, "  pos=%d phase=%s\n", t.pos, qPrintable(phaseShortLabel(t.phase)));
        }
    }

    // 去重后的 TTS 请求：PE(EN)、体育课(ZH)、job(EN)、工作；职业(ZH)
    CHECK_EQ(gw.ttsRequests.size(), 4);
    if (gw.ttsRequests.size() == 4) {
        const QStringList texts = {
            gw.ttsRequests.at(0).value("text").toString(),
            gw.ttsRequests.at(1).value("text").toString(),
            gw.ttsRequests.at(2).value("text").toString(),
            gw.ttsRequests.at(3).value("text").toString(),
        };
        const QStringList langs = {
            gw.ttsRequests.at(0).value("lang").toString(),
            gw.ttsRequests.at(1).value("lang").toString(),
            gw.ttsRequests.at(2).value("lang").toString(),
            gw.ttsRequests.at(3).value("lang").toString(),
        };
        CHECK_EQ(texts, (QStringList{QStringLiteral("PE"), QStringLiteral("体育课"),
                                     QStringLiteral("job"), QStringLiteral("工作；职业")}));
        CHECK_EQ(langs, (QStringList{QStringLiteral("EN"), QStringLiteral("ZH"),
                                     QStringLiteral("EN"), QStringLiteral("ZH")}));
    }

    // ---------- 2) 手动点播单个词：完成后不会自动播放下一个 ----------
    finished = false;
    transitions.clear();
    lastPos = -2;
    lastPhase = -1;
    CHECK(ctrl.startManual(unit, 1));
    CHECK(waitUntil([&]() { return finished; }, 8000));
    CHECK(!finishedWasAuto);
    CHECK(!ctrl.isActive());
    CHECK(ctrl.phase() == DictationPhase::Finished);
    int reqAfterManual = gw.ttsRequests.size();
    pumpEvents(1300);
    CHECK(!ctrl.isActive());
    CHECK_EQ(gw.ttsRequests.size(), reqAfterManual);
    bool manualStartedAtOne = false;
    bool manualHasPause = false;
    for (const Transition &t : transitions) {
        if (t.phase == DictationPhase::EnglishFirst && t.pos == 1) manualStartedAtOne = true;
        if (t.phase == DictationPhase::Pause && t.pos == 1) manualHasPause = true;
        CHECK_EQ(t.pos, 1);
    }
    CHECK(manualStartedAtOne);
    CHECK(manualHasPause);

    // ---------- 3) 播放中切换到别的词 / 停止 ----------
    CHECK(ctrl.startManual(unit, 0));
    CHECK(waitUntil([&]() { return ctrl.isActive(); }, 2000));
    CHECK(ctrl.startManual(unit, 1));
    CHECK_EQ(ctrl.currentPos(), 1);
    ctrl.stop();
    CHECK(!ctrl.isActive());
    CHECK(ctrl.phase() == DictationPhase::Idle);
    CHECK_EQ(ctrl.currentPos(), -1);

    // ---------- 4) 停顿中暂停/继续，接着计时后自动进入下一个词 ----------
    finished = false;
    CHECK(ctrl.startAuto(unit, 0));
    CHECK(waitUntil([&]() { return ctrl.phase() == DictationPhase::Pause; }, 8000));
    CHECK(ctrl.isActive());
    ctrl.pause();
    CHECK(ctrl.isPaused());
    CHECK_EQ(ctrl.currentPos(), 0);
    pumpEvents(1300);
    CHECK(ctrl.isPaused());
    CHECK_EQ(ctrl.currentPos(), 0);
    CHECK(ctrl.phase() == DictationPhase::Pause);
    ctrl.resume();
    CHECK(waitUntil([&]() { return ctrl.currentPos() == 1; }, 4000));
    ctrl.stop();
    CHECK(!ctrl.isActive());

    // ---------- 5) 朗读中暂停再继续：从当前词的英语第 1 遍重新开始 ----------
    CHECK(ctrl.startManual(unit, 1));
    CHECK(waitUntil([&]() { return ctrl.phase() == DictationPhase::ChineseFirst; }, 3000));
    ctrl.pause();
    CHECK(ctrl.isPaused());
    ctrl.resume();
    CHECK(ctrl.isActive());
    CHECK_EQ(ctrl.currentPos(), 1);
    CHECK(ctrl.phase() == DictationPhase::EnglishFirst);
    pumpEvents(200);
    ctrl.stop();

    if (gFailures == 0) {
        std::printf("ALL dictation flow tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d dictation flow test(s) failed\n", gFailures);
    return 1;
}