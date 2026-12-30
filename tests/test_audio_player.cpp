#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QThread>

#include <cstdio>
#include <functional>

#include "core/BundledAudio.h"
#include "services/AudioPlayer.h"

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

bool looksLikeWav(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = f.read(12);
    return f.size() > 44 && head.size() >= 12 && head.left(4) == "RIFF" &&
           head.mid(8, 4) == "WAVE";
}

void pumpUntil(const std::function<bool()> &done, int timeoutMs) {
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
}

}  // namespace

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("hintcnuie"));
    QCoreApplication::setApplicationName(QStringLiteral("EnglishDictationAudioTest"));

    const BundledAudio &bundled = BundledAudio::instance();
    const QString resource = bundled.wavFor(QStringLiteral("PE"), QStringLiteral("EN"),
                                            bundled.bundledVoice(QStringLiteral("EN")));
    CHECK(resource.startsWith(QStringLiteral(":/audio/")));
    if (resource.isEmpty()) return 1;

    // 1) 资源内的 WAV 必须先释放成真实文件，PlaySoundW / afplay 才能读取。
    QString error;
    const QString playable = AudioPlayer::materializeAudioFile(resource, &error);
    CHECK(error.isEmpty());
    CHECK(!playable.startsWith(QStringLiteral(":/")));
    CHECK(QFileInfo::exists(playable));
    CHECK(looksLikeWav(playable));
    CHECK(QFileInfo(playable).isAbsolute());
    CHECK(!playable.startsWith(QStringLiteral(":/")));
    const QString playableAgain = AudioPlayer::materializeAudioFile(resource, &error);
    CHECK(playableAgain == playable);

    // 2) 可选的真实音频设备冒烟测试：设置 YED_TEST_REAL_AUDIO=1 时验证能真正播放完毕。
    if (qEnvironmentVariableIsSet("YED_TEST_REAL_AUDIO")) {
        AudioPlayer player;
        bool finished = false;
        QString failed;
        QObject::connect(&player, &AudioPlayer::playbackFinished,
                         [&]() { finished = true; });
        QObject::connect(&player, &AudioPlayer::playbackFailed,
                         [&](const QString &msg) { failed = msg; });
        player.playFile(resource);
        CHECK(player.isPlaying());
        pumpUntil([&]() { return finished || !failed.isEmpty(); }, 8000);
        if (!failed.isEmpty()) std::fprintf(stderr, "real audio error: %s\n", qPrintable(failed));
        CHECK(failed.isEmpty());
        CHECK(finished);
        CHECK(!player.isPlaying());

        // 播放中停止后不应再收到 playbackFinished。
        bool finishedAfterStop = false;
        QObject::connect(&player, &AudioPlayer::playbackFinished,
                         [&]() { finishedAfterStop = true; });
        player.playFile(resource);
        CHECK(player.isPlaying());
        player.stop();
        CHECK(!player.isPlaying());
        pumpUntil([&]() { return finishedAfterStop; }, 250);
        CHECK(!finishedAfterStop);
    }

    if (gFailures == 0) {
        std::printf("ALL audio player tests passed\n");
        return 0;
    }
    std::fprintf(stderr, "%d audio player test(s) failed\n", gFailures);
    return 1;
}