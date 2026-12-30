#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>
#include <functional>

#include "core/BundledAudio.h"
#include "ui/MainWindow.h"
#include "ui/SettingsDialog.h"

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
    {"id":"man_tingli_school_kaoshi","engine":"indextts","enabled":true}
  ],
  "count": 3
})JSON";

class MockGateway {
public:
    QTcpServer server;
    int ttsRequests = 0;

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
                        ++ttsRequests;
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

bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 6000) {
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return pred();
}

QPushButton *findButtonWithText(QWidget *root, const QString &contains) {
    for (QPushButton *b : root->findChildren<QPushButton *>()) {
        if (b->text().contains(contains)) return b;
    }
    return nullptr;
}

QPushButton *findUnitAutoButton(QWidget *root, int unitNo) {
    for (QPushButton *b : root->findChildren<QPushButton *>()) {
        if (b->objectName() == QStringLiteral("unitPlayBtn") &&
            b->property("unitNo").toInt() == unitNo) {
            return b;
        }
    }
    return nullptr;
}

QPushButton *findWordButton(QWidget *root, int wordPosition) {
    for (QPushButton *b : root->findChildren<QPushButton *>()) {
        if (b->objectName() == QStringLiteral("wordBtn") &&
            b->property("wordPosition").toInt() == wordPosition) {
            return b;
        }
    }
    return nullptr;
}

}  // namespace

int main(int argc, char *argv[]) {
    qputenv("YED_AUDIO_FAKE", "1");
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("hintcnuie"));
    QCoreApplication::setApplicationName(QStringLiteral("EnglishDictation"));

    // 测试使用临时 ini 配置文件，避免改动本机真实偏好
    QTemporaryDir tmp;
    qputenv("YED_CACHE_DIR", (tmp.path() + QStringLiteral("/tts-cache")).toUtf8());
    const QString settingsFile = tmp.path() + QStringLiteral("/settings.ini");

    MockGateway gw;
    CHECK(gw.server.isListening());
    {
        QSettings s(settingsFile, QSettings::IniFormat);
        s.setValue(QStringLiteral("gatewayUrl"), gw.baseUrl());
        s.setValue(QStringLiteral("selectedUnit"), 0);
        s.setValue(QStringLiteral("pauseSeconds"), 1);
        s.setValue(QStringLiteral("englishVoice"), QStringLiteral("auto"));
        s.setValue(QStringLiteral("chineseVoice"), QStringLiteral("auto"));
        s.sync();
    }

    yed::MainWindow win(settingsFile);
    win.show();
    QCoreApplication::processEvents();

    auto *modePill = win.findChild<QLabel *>(QStringLiteral("modePill"));
    auto *phaseLabel = win.findChild<QLabel *>(QStringLiteral("phaseLabel"));
    auto *unitHeading = win.findChild<QLabel *>(QStringLiteral("unitHeading"));
    auto *pauseBtn = win.findChild<QPushButton *>(QStringLiteral("controlBtnPrimary"));
    auto *pauseSpin = win.findChild<QSpinBox *>(QStringLiteral("pauseSpin"));
    QPushButton *stopBtn = findButtonWithText(&win, QStringLiteral("停止"));
    QPushButton *unit1Auto = findUnitAutoButton(&win, 1);
    CHECK(modePill != nullptr);
    CHECK(phaseLabel != nullptr);
    CHECK(unitHeading != nullptr);
    CHECK(pauseBtn != nullptr);
    CHECK(pauseSpin != nullptr);
    CHECK(stopBtn != nullptr);
    CHECK(unit1Auto != nullptr);
    if (!modePill || !phaseLabel || !unitHeading || !pauseBtn || !pauseSpin || !stopBtn ||
        !unit1Auto) {
        return 1;
    }

    // 1) 内置离线语音已就绪，即使网关未返回也立刻可以听写
    CHECK(yed::BundledAudio::instance().isAvailable());
    CHECK_EQ(yed::BundledAudio::instance().wordCount(), 140);
    CHECK_EQ(yed::BundledAudio::instance().clipCount(), 277);
    CHECK(waitUntil([&]() { return unit1Auto->isEnabled(); }, 6000));
    CHECK_EQ(pauseSpin->value(), 1);
    CHECK_EQ(pauseBtn->isEnabled(), false);
    CHECK_EQ(unitHeading->text(), QStringLiteral("Unit 1 · Helping at home"));

    // 2) 点击单元「听写」→ 默认音色直接播放内置录音，不向网关发起 TTS 请求
    unit1Auto->click();
    CHECK(waitUntil([&]() { return modePill->text().contains(QStringLiteral("自动听写")); }, 1200));
    CHECK(pauseBtn->isEnabled());
    CHECK(stopBtn->isEnabled());
    CHECK(waitUntil([&]() { return gw.ttsRequests == 0; }, 300));
    // 当前单词高亮
    CHECK(waitUntil([&]() {
        for (int i = 0; i < 22; ++i) {
            QPushButton *wb = findWordButton(&win, i);
            if (wb && wb->property("active").toBool()) return true;
        }
        return false;
    }, 2000));

    pauseBtn->click();
    CHECK(waitUntil([&]() { return modePill->text() == QStringLiteral("已暂停"); }, 1200));
    CHECK(pauseBtn->text().contains(QStringLiteral("继续")));
    pauseBtn->click();
    CHECK(waitUntil([&]() { return modePill->text().contains(QStringLiteral("自动听写")); }, 1200));
    stopBtn->click();
    CHECK(waitUntil([&]() { return modePill->text() == QStringLiteral("准备就绪"); }, 1200));
    CHECK(phaseLabel->text() == QStringLiteral("准备开始"));
    CHECK(!pauseBtn->isEnabled());

    // 3) 切换单元：卡片按钮切到 Unit 2 并自动听写
    QPushButton *unit2Auto = findUnitAutoButton(&win, 2);
    CHECK(unit2Auto != nullptr);
    if (unit2Auto) {
        unit2Auto->click();
        CHECK(waitUntil([&]() {
            return unitHeading->text().startsWith(QStringLiteral("Unit 2"));
        }, 1200));
        CHECK(waitUntil([&]() { return modePill->text().contains(QStringLiteral("自动听写")); }, 1200));
        stopBtn->click();
        CHECK(waitUntil([&]() { return modePill->text() == QStringLiteral("准备就绪"); }, 1200));
    }

    // 4) 手动点播单个单词：高亮、不自动跳下一个、停顿结束后显示完成
    QPushButton *word0 = findWordButton(&win, 0);
    CHECK(word0 != nullptr);
    if (word0) {
        word0->click();
        CHECK(waitUntil([&]() { return modePill->text().contains(QStringLiteral("手动点播")); }, 1200));
        CHECK(word0->property("active").toBool());
        CHECK(waitUntil([&]() {
            return phaseLabel->text().contains(QStringLiteral("本词听写完成"));
        }, 5000));
        CHECK(modePill->text().contains(QStringLiteral("听写完成")));
        CHECK_EQ(win.currentUnitIndex(), 1);
        int reqBefore = gw.ttsRequests;
        QCoreApplication::processEvents();
        QThread::msleep(100);
        CHECK_EQ(gw.ttsRequests, reqBefore);
    }

    win.close();

    // 4.5) 完全没有网关配置时，应用仍应立即启用并可用内置语音听写
    {
        const QString offlineSettings = tmp.path() + QStringLiteral("/offline-settings.ini");
        QSettings os(offlineSettings, QSettings::IniFormat);
        os.setValue(QStringLiteral("gatewayUrl"), QString());
        os.setValue(QStringLiteral("registryUrl"), QString());
        os.setValue(QStringLiteral("selectedUnit"), 0);
        os.setValue(QStringLiteral("pauseSeconds"), 1);
        os.sync();
        yed::MainWindow offWin(offlineSettings);
        offWin.show();
        QCoreApplication::processEvents();
        QPushButton *offAuto = findUnitAutoButton(&offWin, 1);
        auto *offPill = offWin.findChild<QLabel *>(QStringLiteral("modePill"));
        auto *offPhase = offWin.findChild<QLabel *>(QStringLiteral("phaseLabel"));
        CHECK(offAuto != nullptr);
        CHECK(offPill != nullptr);
        CHECK(offPhase != nullptr);
        if (offAuto && offPill) {
            CHECK(offAuto->isEnabled());
            offAuto->click();
            CHECK(waitUntil([&]() { return offPill->text().contains(QStringLiteral("自动听写")); }, 1200));
            QPushButton *offStop = findButtonWithText(&offWin, QStringLiteral("停止"));
            CHECK(offStop != nullptr);
            if (offStop) {
                offStop->click();
                CHECK(waitUntil([&]() { return offPill->text() == QStringLiteral("准备就绪"); }, 1200));
            }
        }
        offWin.close();
    }

    // 4.6) 设置 gatewayRegenerate=true 且无缓存时，即使默认音色也改为向网关请求语音
    {
        const QString gatewaySettings = tmp.path() + QStringLiteral("/gateway-settings.ini");
        QSettings gs(gatewaySettings, QSettings::IniFormat);
        gs.setValue(QStringLiteral("gatewayUrl"), gw.baseUrl());
        gs.setValue(QStringLiteral("registryUrl"), QString());
        gs.setValue(QStringLiteral("selectedUnit"), 0);
        gs.setValue(QStringLiteral("pauseSeconds"), 1);
        gs.setValue(QStringLiteral("englishVoice"), QStringLiteral("auto"));
        gs.setValue(QStringLiteral("chineseVoice"), QStringLiteral("auto"));
        gs.setValue(QStringLiteral("gatewayRegenerate"), true);
        gs.sync();
        const int before = gw.ttsRequests;
        yed::MainWindow gwin(gatewaySettings);
        gwin.show();
        QCoreApplication::processEvents();
        QPushButton *gAuto = findUnitAutoButton(&gwin, 1);
        CHECK(gAuto != nullptr);
        if (gAuto) {
            CHECK(waitUntil([&]() { return gAuto->isEnabled(); }, 6000));
            gAuto->click();
            CHECK(waitUntil([&]() { return gw.ttsRequests > before; }, 4000));
            QPushButton *gStop = findButtonWithText(&gwin, QStringLiteral("停止"));
            CHECK(gStop != nullptr);
            if (gStop) gStop->click();
        }
        gwin.close();
    }

    // 5) 设置对话框：刷新音色、自动选择结果、保存
    {
        yed::SettingsDialog dlg(gw.baseUrl(), QStringLiteral("http://192.168.50.60"), {},
                                QStringLiteral("auto"), QStringLiteral("auto"));
        dlg.show();
        QPushButton *refresh = findButtonWithText(&dlg, QStringLiteral("测试连接并刷新音色"));
        auto *enCombo = dlg.findChild<QComboBox *>(QStringLiteral("englishVoiceCombo"));
        auto *zhCombo = dlg.findChild<QComboBox *>(QStringLiteral("chineseVoiceCombo"));
        QPushButton *save = findButtonWithText(&dlg, QStringLiteral("保存并应用"));
        CHECK(refresh != nullptr);
        CHECK(enCombo != nullptr);
        CHECK(zhCombo != nullptr);
        CHECK(save != nullptr);
        if (refresh && enCombo && zhCombo && save) {
            refresh->click();
            CHECK(waitUntil([&]() { return refresh->isEnabled() && enCombo->count() >= 3; }, 3000));
            CHECK_EQ(enCombo->currentData().toString(), QStringLiteral("auto"));
            CHECK_EQ(zhCombo->currentData().toString(), QStringLiteral("auto"));
            CHECK_EQ(dlg.gatewayUrl(), gw.baseUrl());
            CHECK_EQ(dlg.registryUrl(), QStringLiteral("http://192.168.50.60"));
            CHECK_EQ(dlg.englishVoice(), QStringLiteral("auto"));
            CHECK_EQ(dlg.chineseVoice(), QStringLiteral("auto"));
            // 下拉列表包含可用的英语/tingli 音色
            CHECK(enCombo->findData(QStringLiteral("girl_english_gentle")) >= 0);
            CHECK(enCombo->findData(QStringLiteral("man_tingli_school_kaoshi")) >= 0);
            save->click();
            CHECK_EQ(dlg.result(), int(QDialog::Accepted));
        }
    }

    // 6) 设置对话框：使用 TTS Gateway 重新生成全部 277 段语音
    {
        yed::SettingsDialog dlg(gw.baseUrl(), QStringLiteral("http://192.168.50.60"), {},
                                QStringLiteral("auto"), QStringLiteral("auto"));
        dlg.show();
        QCoreApplication::processEvents();
        auto *regenCheck = dlg.findChild<QCheckBox *>(QStringLiteral("gatewayRegenerateCheck"));
        QPushButton *regenBtn = findButtonWithText(&dlg, QStringLiteral("重新生成全部语音"));
        auto *regenProgress = dlg.findChild<QProgressBar *>(QStringLiteral("regenerateProgress"));
        QPushButton *refresh = findButtonWithText(&dlg, QStringLiteral("测试连接并刷新音色"));
        CHECK(regenCheck != nullptr);
        CHECK(regenBtn != nullptr);
        CHECK(regenProgress != nullptr);
        CHECK(refresh != nullptr);
        if (regenCheck && regenBtn && regenProgress && refresh) {
            CHECK_EQ(regenBtn->objectName(), QStringLiteral("secondaryBtn"));
            CHECK_EQ(regenBtn->objectName(), refresh->objectName());
            CHECK_EQ(dlg.gatewayRegenerateEnabled(), false);
            refresh->click();
            CHECK(waitUntil([&]() { return refresh->isEnabled(); }, 3000));
            const int before = gw.ttsRequests;
            regenBtn->click();
            CHECK(waitUntil([&]() {
                return regenBtn->text().contains(QStringLiteral("重新生成全部语音")) &&
                       regenProgress->maximum() == 277 && regenProgress->value() == 277;
            }, 20000));
            CHECK_EQ(gw.ttsRequests - before, 277);
            CHECK_EQ(regenProgress->maximum(), 277);
            CHECK_EQ(regenProgress->value(), 277);
            CHECK_EQ(regenCheck->isChecked(), true);
            CHECK_EQ(dlg.gatewayRegenerateEnabled(), true);
            CHECK_EQ(regenBtn->text(), QStringLiteral("重新生成全部语音"));
            QPushButton *save = findButtonWithText(&dlg, QStringLiteral("保存并应用"));
            CHECK(save != nullptr);
            if (save) {
                save->click();
                CHECK_EQ(dlg.result(), int(QDialog::Accepted));
            }
        }
    }

    if (gFailures == 0) {
        std::printf("ALL ui smoke tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d ui smoke test(s) failed\n", gFailures);
    return 1;
}