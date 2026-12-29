#include <QCoreApplication>
#include <QDir>
#include <QStringList>

#include <cstdio>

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

void testBook() {
    WordBook book;
    QString error;
    const QString path = QStringLiteral(YED_SOURCE_DIR "/data/english_grade4_upper.json");
    CHECK(book.loadFromFile(path, &error));
    CHECK(error.isEmpty());
    CHECK_EQ(book.units.size(), 6);
    CHECK_EQ(book.totalWords(), 140);

    const QVector<int> expectedCounts = {22, 18, 23, 25, 27, 25};
    const QStringList expectedTitles = {
        QStringLiteral("Helping at home"),
        QStringLiteral("My friends"),
        QStringLiteral("Places we live in"),
        QStringLiteral("Helping in the community"),
        QStringLiteral("The weather and us"),
        QStringLiteral("Changing for the seasons"),
    };
    int expectedIndex = 1;
    for (int i = 0; i < book.units.size(); ++i) {
        const Unit &u = book.units.at(i);
        CHECK_EQ(u.no, i + 1);
        CHECK_EQ(u.title, expectedTitles.at(i));
        CHECK_EQ(u.words.size(), expectedCounts.at(i));
        for (const Word &w : u.words) {
            CHECK_EQ(w.index, expectedIndex);
            ++expectedIndex;
            CHECK(!w.zh.isEmpty());
            CHECK(!w.en.isEmpty());
        }
    }
    CHECK_EQ(book.units.at(0).words.at(0).zh, QStringLiteral("体育（课）"));
    CHECK_EQ(book.units.at(0).words.at(0).en, QStringLiteral("PE"));
    CHECK_EQ(book.units.at(1).words.at(0).zh, QStringLiteral("他的"));
    CHECK_EQ(book.units.at(1).words.at(0).en, QStringLiteral("his"));
    bool foundChild = false;
    for (const Unit &u : book.units) {
        for (const Word &w : u.words) {
            if (w.en.startsWith(QStringLiteral("child"))) {
                foundChild = true;
                CHECK_EQ(w.index, 19);
                CHECK_EQ(w.spokenEn(), QStringLiteral("child"));
            }
        }
    }
    CHECK(foundChild);
    CHECK_EQ(book.units.at(5).words.last().index, 140);
}

void testSpeechText() {
    CHECK_EQ(stripParentheticalForSpeech(QStringLiteral("child（复数 children）")), QStringLiteral("child"));
    CHECK_EQ(stripParentheticalForSpeech(QStringLiteral("leaf（复数 leaves）")), QStringLiteral("leaf"));
    CHECK_EQ(stripParentheticalForSpeech(QStringLiteral("T-shirt")), QStringLiteral("T-shirt"));
    CHECK_EQ(stripBracketsForSpeech(QStringLiteral("体育（课）")), QStringLiteral("体育课"));
    CHECK_EQ(stripBracketsForSpeech(QStringLiteral("（表示存在或发生）")), QStringLiteral("表示存在或发生"));
    CHECK_EQ(stripBracketsForSpeech(QStringLiteral("儿童；小孩")), QStringLiteral("儿童；小孩"));
}

void testVoiceSelector() {
    const QByteArray json = R"JSON({
      "voices": [
        {"id":"boy_hero","engine":"indextts","desc":"男孩","enabled":true},
        {"id":"mock_tone","engine":"mock","desc":"测试音","enabled":true},
        {"id":"girl_real","engine":"indextts","desc":"女孩","enabled":true},
        {"id":"girl_english_gentle","engine":"indextts","desc":"温柔英语","enabled":true},
        {"id":"man_english_nanshen","engine":"indextts","desc":"男声英语","enabled":true},
        {"id":"man_tingli_school_kaoshi","engine":"indextts","desc":"校园听力","enabled":true},
        {"id":"woman_tingli_kaoshi_english","engine":"indextts","desc":"英语听力","enabled":true},
        {"id":"disabled_english","engine":"indextts","desc":"禁用","enabled":false}
      ]
    })JSON";
    QString error;
    const QVector<VoiceInfo> voices = VoiceSelector::parseVoices(json, &error);
    CHECK(error.isEmpty());
    CHECK_EQ(voices.size(), 8);
    CHECK_EQ(VoiceSelector::pickVoice(voices, QStringLiteral("EN")), QStringLiteral("girl_english_gentle"));
    CHECK_EQ(VoiceSelector::pickVoice(voices, QStringLiteral("ZH")), QStringLiteral("man_tingli_school_kaoshi"));
    CHECK(VoiceSelector::isAutoVoice(QStringLiteral("auto")));
    CHECK(VoiceSelector::isAutoVoice(QString()));
    CHECK(!VoiceSelector::isAutoVoice(QStringLiteral("girl_english_gentle")));

    // 没有 english/tingli 时，跳过 mock 和 disabled，兜底选择第一个可用中文音色
    const QByteArray fallbackJson = R"JSON({
      "voices": [
        {"id":"mock_tone","engine":"mock","enabled":true},
        {"id":"disabled_voice","engine":"indextts","enabled":false},
        {"id":"girl_real","engine":"indextts","enabled":true}
      ]
    })JSON";
    const QVector<VoiceInfo> fallback = VoiceSelector::parseVoices(fallbackJson);
    CHECK_EQ(fallback.size(), 3);
    CHECK_EQ(VoiceSelector::pickVoice(fallback, QStringLiteral("EN")), QStringLiteral("girl_real"));
    CHECK_EQ(VoiceSelector::pickVoice(fallback, QStringLiteral("ZH")), QStringLiteral("girl_real"));

    // 只有 mock 时无音色可选
    const QByteArray onlyMock = R"JSON({"voices":[{"id":"mock_tone","enabled":true}]})JSON";
    CHECK(VoiceSelector::pickVoice(VoiceSelector::parseVoices(onlyMock), QStringLiteral("EN")).isEmpty());

    CHECK_EQ(VoiceSelector::normalizeBaseUrl(QStringLiteral("192.168.50.246:8080/")),
             QStringLiteral("http://192.168.50.246:8080"));
    CHECK_EQ(VoiceSelector::normalizeBaseUrl(QStringLiteral(" http://127.0.0.1:8080 ")),
             QStringLiteral("http://127.0.0.1:8080"));
    CHECK(VoiceSelector::normalizeBaseUrl(QStringLiteral("ftp://x")).isEmpty());
    const QStringList candidates = VoiceSelector::candidateUrls(QStringLiteral("http://192.168.50.246:8080"));
    CHECK(candidates.first() == QStringLiteral("http://192.168.50.246:8080"));
    CHECK(candidates.contains(QStringLiteral("http://127.0.0.1:8080")));
    CHECK(candidates.contains(QStringLiteral("http://127.0.0.1:8081")));
    CHECK(candidates.size() >= 4);

    // NAS 服务注册页：地址归一化与在线 TTS Gateway 解析
    CHECK_EQ(VoiceSelector::defaultRegistryUrl(), QStringLiteral("http://192.168.50.60"));
    CHECK_EQ(VoiceSelector::normalizeRegistryUrl(QStringLiteral("192.168.50.60/")),
             QStringLiteral("http://192.168.50.60"));
    CHECK_EQ(VoiceSelector::normalizeRegistryUrl(QStringLiteral(" http://192.168.50.60 ")),
             QStringLiteral("http://192.168.50.60"));
    CHECK(VoiceSelector::normalizeRegistryUrl(QStringLiteral("ftp://x")).isEmpty());
    CHECK_EQ(VoiceSelector::registryEndpoint(QStringLiteral("http://192.168.50.60")),
             QStringLiteral("http://192.168.50.60/api/services.php"));
    CHECK_EQ(VoiceSelector::registryEndpoint(QStringLiteral("http://nas.local/api/services.php")),
             QStringLiteral("http://nas.local/api/services.php"));
    CHECK(VoiceSelector::registryEndpoint(QString()).isEmpty());

    const QByteArray registryJson = R"JSON({
      "ok": true,
      "hosts": [
        {"host":"Mac Mini M4","ip":"192.168.50.246","online":true,
         "services":[{"name":"TTS Gateway","port":8080,"proto":"http","is_up":true,"online":true},
                     {"name":"Obsidian","port":8090,"proto":"http","is_up":true,"online":true}]},
        {"host":"OLD PC","ip":"192.168.50.90","online":false,
         "services":[{"name":"TTS Gateway","port":8080,"proto":"http","is_up":true,"online":true}]},
        {"host":"Windows ROG","ip":"192.168.50.63","online":true,
         "services":[{"name":"TTS Gateway","port":8080,"proto":"http","is_up":true,"online":true},
                     {"name":"TTS Gateway","port":8080,"proto":"http","is_up":true,"online":true}]},
        {"host":"DOWN SVC","ip":"192.168.50.77","online":true,
         "services":[{"name":"TTS Gateway","port":8081,"proto":"http","is_up":false,"online":false}]}
      ]
    })JSON";
    const QStringList gateways = VoiceSelector::parseRegistryGateways(registryJson);
    CHECK_EQ(gateways.size(), 2);
    CHECK_EQ(gateways.value(0), QStringLiteral("http://192.168.50.246:8080"));
    CHECK_EQ(gateways.value(1), QStringLiteral("http://192.168.50.63:8080"));
    CHECK(VoiceSelector::parseRegistryGateways("{}").isEmpty());
    CHECK(VoiceSelector::parseRegistryGateways("not json").isEmpty());
}

void testSequence() {
    const auto steps = wordSteps();
    CHECK_EQ(steps.size(), 4);
    CHECK(steps.at(0).phase == DictationPhase::EnglishFirst);
    CHECK(steps.at(1).phase == DictationPhase::EnglishSecond);
    CHECK(steps.at(2).phase == DictationPhase::ChineseFirst);
    CHECK(steps.at(3).phase == DictationPhase::ChineseSecond);
    CHECK_EQ(phaseLabel(DictationPhase::EnglishFirst), QStringLiteral("英语 · 第 1 遍"));
    CHECK_EQ(phaseLabel(DictationPhase::ChineseSecond), QStringLiteral("中文意思 · 第 2 遍"));
    CHECK(isEnglishPhase(DictationPhase::EnglishSecond));
    CHECK(isChinesePhase(DictationPhase::ChineseFirst));
    CHECK(!isEnglishPhase(DictationPhase::Pause));
    CHECK_EQ(modeLabel(DictationMode::Auto), QStringLiteral("自动听写"));
}

void testControllerNoVoiceFailsCleanly() {
    WordBook book;
    CHECK(book.loadFromFile(QStringLiteral(YED_SOURCE_DIR "/data/english_grade4_upper.json")));
    TtsClient tts;
    AudioPlayer audio;
    DictationController ctrl(&tts, &audio);
    ctrl.setPauseSeconds(1);
    CHECK_EQ(ctrl.pauseSeconds(), 1);
    ctrl.setPauseSeconds(200);
    CHECK_EQ(ctrl.pauseSeconds(), 120);
    ctrl.setPauseSeconds(15);
    CHECK_EQ(ctrl.pauseSeconds(), 15);

    int errorCount = 0;
    QString lastError;
    QObject::connect(&ctrl, &DictationController::errorOccurred, [&](const QString &msg) {
        ++errorCount;
        lastError = msg;
    });
    CHECK(ctrl.startAuto(book.units.at(0), 0));
    CHECK_EQ(errorCount, 1);
    CHECK(lastError.contains(QStringLiteral("音色")));
    CHECK(!ctrl.isActive());
    CHECK(ctrl.phase() == DictationPhase::Idle);

    errorCount = 0;
    CHECK(ctrl.startManual(book.units.at(0), 3));
    CHECK_EQ(errorCount, 1);
    CHECK(!ctrl.isActive());
}

}  // namespace

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    testBook();
    testSpeechText();
    testVoiceSelector();
    testSequence();
    testControllerNoVoiceFailsCleanly();
    if (gFailures == 0) {
        std::printf("ALL core tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d core test(s) failed\n", gFailures);
    return 1;
}