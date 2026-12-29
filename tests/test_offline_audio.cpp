#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QThread>
#include <QVector>

#include <cstdio>
#include <functional>

#include "core/BundledAudio.h"
#include "core/DictationData.h"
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

bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 6000) {
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return pred();
}

bool looksLikeWav(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = f.read(12);
    return f.size() > 44 && head.size() >= 12 && head.left(4) == "RIFF" &&
           head.mid(8, 4) == "WAVE";
}

void testBundledManifest() {
    const BundledAudio &b = BundledAudio::instance();
    CHECK(b.isAvailable());
    CHECK_EQ(b.wordCount(), 140);
    CHECK_EQ(b.clipCount(), 277);
    CHECK_EQ(b.bundledVoice(QStringLiteral("EN")), QStringLiteral("girl_english_gentle"));
    CHECK_EQ(b.bundledVoice(QStringLiteral("ZH")), QStringLiteral("man_tingli_school_kaoshi"));

    WordBook book;
    QString error;
    CHECK(book.loadFromFile(QStringLiteral(YED_SOURCE_DIR "/data/english_grade4_upper.json"), &error));
    CHECK_EQ(book.totalWords(), 140);

    int checked = 0;
    QSet<QString> paths;
    for (const Unit &u : book.units) {
        for (const Word &w : u.words) {
            const QString enPath =
                b.wavFor(w.spokenEn(), QStringLiteral("EN"), b.bundledVoice(QStringLiteral("EN")));
            const QString zhPath =
                b.wavFor(w.spokenZh(), QStringLiteral("ZH"), b.bundledVoice(QStringLiteral("ZH")));
            if (enPath.isEmpty() || zhPath.isEmpty()) {
                ++gFailures;
                std::fprintf(stderr, "FAIL bundled missing word %d: %s / %s\n", w.index,
                             qPrintable(w.spokenEn()), qPrintable(w.spokenZh()));
                continue;
            }
            CHECK(looksLikeWav(enPath));
            CHECK(looksLikeWav(zhPath));
            paths.insert(enPath);
            paths.insert(zhPath);
            ++checked;
        }
    }
    CHECK_EQ(checked, 140);
    CHECK_EQ(paths.size(), 277);

    // 只有名字带 english/tingli 的内置音色才会命中；换成别的音色不直接命中内置录音
    CHECK(b.wavFor(QStringLiteral("PE"), QStringLiteral("EN"), QStringLiteral("girl_english_gentle")).startsWith(
        QStringLiteral(":/audio/")));
    CHECK(b.wavFor(QStringLiteral("PE"), QStringLiteral("EN"), QStringLiteral("mock_tone")).isEmpty());
    // 重复词条共用同一段录音：cook（第 11 与 15 词）与 打扫房间
    const QString cook1 = b.wavForAnyVoice(QStringLiteral("cook"), QStringLiteral("EN"));
    CHECK(!cook1.isEmpty());
    CHECK(b.wavForAnyVoice(QStringLiteral("cook"), QStringLiteral("EN")) == cook1);
    CHECK(b.wavForAnyVoice(QStringLiteral("打扫房间"), QStringLiteral("ZH")) ==
          b.wavForAnyVoice(QStringLiteral("打扫房间"), QStringLiteral("ZH")));
}

void testTtsClientOfflineBundled() {
    TtsClient tts;
    tts.setBaseUrl(QString());
    tts.setCacheDir(QString());  // 不读写缓存

    QStringList readyPaths;
    QStringList errors;
    QObject::connect(&tts, &TtsClient::synthesisReady, [&](const QString &id, const QString &path) {
        readyPaths << id + QLatin1Char('=') + path;
    });
    QObject::connect(&tts, &TtsClient::synthesisFailed, [&](const QString &id, const QString &msg) {
        errors << id + QLatin1Char('=') + msg;
    });

    tts.synthesize(QStringLiteral("PE"), QStringLiteral("girl_english_gentle"), QStringLiteral("EN"),
                   QStringLiteral("en1"));
    tts.synthesize(QStringLiteral("体育课"), QStringLiteral("man_tingli_school_kaoshi"),
                   QStringLiteral("ZH"), QStringLiteral("zh1"));
    // 自定义音色在没有网关时回退到内置录音
    tts.synthesize(QStringLiteral("job"), QStringLiteral("custom_voice"), QStringLiteral("EN"),
                   QStringLiteral("custom1"));
    // 不在词库里的文本仍会报错，不会静默播放错误内容
    tts.synthesize(QStringLiteral("not in workbook"), QStringLiteral("girl_english_gentle"),
                   QStringLiteral("EN"), QStringLiteral("missing1"));

    CHECK(waitUntil([&]() { return readyPaths.size() == 3 && errors.size() == 1; }, 2000));
    CHECK_EQ(readyPaths.size(), 3);
    CHECK_EQ(errors.size(), 1);
    for (const QString &entry : readyPaths) {
        CHECK(entry.contains(QStringLiteral("=:/audio/")));
        CHECK(looksLikeWav(entry.mid(entry.indexOf(QLatin1Char('=')) + 1)));
    }
    CHECK(errors.first().contains(QStringLiteral("missing1")));
}

void testControllerOfflineFlow() {
    TtsClient tts;
    tts.setBaseUrl(QString());
    AudioPlayer audio;
    DictationController ctrl(&tts, &audio);
    ctrl.setPauseSeconds(1);
    ctrl.setVoices(QStringLiteral("girl_english_gentle"), QStringLiteral("man_tingli_school_kaoshi"));

    WordBook book;
    CHECK(book.loadFromFile(QStringLiteral(YED_SOURCE_DIR "/data/english_grade4_upper.json")));
    Unit unit;
    unit.no = 1;
    unit.title = book.units.at(0).title;
    unit.words = {book.units.at(0).words.at(0), book.units.at(0).words.at(1)};

    int errors = 0;
    bool finished = false;
    QObject::connect(&ctrl, &DictationController::errorOccurred, [&](const QString &msg) {
        ++errors;
        std::fprintf(stderr, "offline flow error: %s\n", qPrintable(msg));
    });
    QObject::connect(&ctrl, &DictationController::finished, [&](bool autoMode) {
        if (autoMode) finished = true;
    });
    CHECK(ctrl.startAuto(unit, 0));
    CHECK(waitUntil([&]() { return finished; }, 5000));
    CHECK_EQ(errors, 0);
    CHECK(finished);
    CHECK(ctrl.isFinished());
}

}  // namespace

int main(int argc, char *argv[]) {
    qputenv("YED_AUDIO_FAKE", "1");
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("hintcnuie"));
    QCoreApplication::setApplicationName(QStringLiteral("EnglishDictation"));

    testBundledManifest();
    testTtsClientOfflineBundled();
    testControllerOfflineFlow();

    if (gFailures == 0) {
        std::printf("ALL offline audio tests passed (140 words / 277 bundled clips)\n");
        return 0;
    }
    std::fprintf(stderr, "%d offline audio test(s) failed\n", gFailures);
    return 1;
}