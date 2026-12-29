#include "AudioPlayer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>

#include <cstring>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#elif defined(Q_OS_MACOS)
#include <QProcess>
#endif

namespace yed {

#ifdef Q_OS_WIN
namespace {

bool readU32(QFile &file, quint32 *value) {
    unsigned char b[4] = {};
    if (file.read(reinterpret_cast<char *>(b), 4) != 4) return false;
    *value = static_cast<quint32>(b[0]) | (static_cast<quint32>(b[1]) << 8) |
             (static_cast<quint32>(b[2]) << 16) | (static_cast<quint32>(b[3]) << 24);
    return true;
}

// 解析标准 RIFF/WAVE 头，返回音频时长（毫秒）；格式不合法时返回 -1。
qint64 wavDurationMs(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return -1;
    char riff[4] = {};
    char wave[4] = {};
    quint32 riffSize = 0;
    if (file.read(riff, 4) != 4 || !readU32(file, &riffSize) || file.read(wave, 4) != 4) return -1;
    if (std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(wave, "WAVE", 4) != 0) return -1;

    quint32 byteRate = 0;
    quint32 dataSize = 0;
    bool haveFormat = false;
    bool haveData = false;
    while (!file.atEnd()) {
        char id[4] = {};
        quint32 size = 0;
        if (file.read(id, 4) != 4 || !readU32(file, &size)) break;
        const qint64 chunkStart = file.pos();
        const qint64 remaining = file.size() - chunkStart;
        if (std::memcmp(id, "fmt ", 4) == 0 && size >= 16 && remaining >= 16) {
            unsigned char fmt[16] = {};
            if (file.read(reinterpret_cast<char *>(fmt), 16) != 16) return -1;
            byteRate = static_cast<quint32>(fmt[8]) | (static_cast<quint32>(fmt[9]) << 8) |
                       (static_cast<quint32>(fmt[10]) << 16) | (static_cast<quint32>(fmt[11]) << 24);
            haveFormat = true;
        } else if (std::memcmp(id, "data", 4) == 0) {
            dataSize = (size == 0 || static_cast<qint64>(size) > remaining)
                           ? static_cast<quint32>(qMax<qint64>(0, remaining))
                           : size;
            haveData = true;
            if (haveFormat && byteRate > 0) break;
        }
        const qint64 next = chunkStart + static_cast<qint64>(size) + (size & 1u);
        if (next <= chunkStart || next > file.size()) break;
        if (!file.seek(next)) break;
    }
    if (!haveFormat || !haveData || byteRate == 0 || dataSize == 0) return -1;
    const qint64 ms = (static_cast<qint64>(dataSize) * 1000 + byteRate / 2) / byteRate;
    return qMax<qint64>(1, ms);
}

}  // namespace
#endif

AudioPlayer::AudioPlayer(QObject *parent) : QObject(parent) {}

AudioPlayer::~AudioPlayer() { stop(); }

bool AudioPlayer::isPlaying() const {
#ifdef Q_OS_WIN
    return playing_;
#else
    return process_ != nullptr;
#endif
}

void AudioPlayer::stop() {
    ++seq_;
#ifdef Q_OS_WIN
    if (playing_) {
        // 传入 nullptr 停止本进程正在播放的 WAV。
        ::PlaySoundW(nullptr, nullptr, 0);
        playing_ = false;
    }
#else
    if (!process_) return;
    QProcess *p = process_;
    process_ = nullptr;
    p->disconnect(this);
    if (p->state() != QProcess::NotRunning) {
        p->kill();
        p->waitForFinished(300);
    }
    p->deleteLater();
#endif
}

void AudioPlayer::playFile(const QString &wavPath) {
    stop();
    if (!QFileInfo::exists(wavPath)) {
        emit playbackFailed(QStringLiteral("语音文件不存在：%1").arg(wavPath));
        return;
    }
    if (qEnvironmentVariableIsSet("YED_AUDIO_FAKE")) {
        const quint64 seq = seq_;
        QTimer::singleShot(5, this, [this, seq]() {
            if (seq_ == seq && !isPlaying()) emit playbackFinished();
        });
        return;
    }
#ifdef Q_OS_WIN
    const qint64 durationMs = wavDurationMs(wavPath);
    if (durationMs <= 0) {
        emit playbackFailed(QStringLiteral("无法解析语音文件：%1").arg(wavPath));
        return;
    }
    const QString nativePath = QDir::toNativeSeparators(QFileInfo(wavPath).absoluteFilePath());
    if (!::PlaySoundW(reinterpret_cast<LPCWSTR>(nativePath.utf16()), nullptr,
                      SND_FILENAME | SND_ASYNC | SND_NODEFAULT)) {
        emit playbackFailed(QStringLiteral("无法播放语音：%1").arg(nativePath));
        return;
    }
    playing_ = true;
    const quint64 seq = seq_;
    // PlaySoundW 的异步模式没有完成回调，按 WAV 头计算的时长到点后触发播放完成。
    QTimer::singleShot(static_cast<int>(qMin<qint64>(durationMs, 24LL * 60 * 60 * 1000)), this,
                       [this, seq]() {
                           if (seq_ != seq || !playing_) return;
                           playing_ = false;
                           emit playbackFinished();
                       });
#elif defined(Q_OS_MACOS)
    auto *p = new QProcess(this);
    process_ = p;
    p->setProgram(QStringLiteral("/usr/bin/afplay"));
    p->setArguments({wavPath});
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, p](int exitCode, QProcess::ExitStatus status) {
                if (process_ != p) return;
                process_ = nullptr;
                const QByteArray err = p->readAll();
                p->deleteLater();
                if (status == QProcess::NormalExit && exitCode == 0) {
                    emit playbackFinished();
                } else {
                    emit playbackFailed(QStringLiteral("播放语音失败：afplay 退出码 %1 %2")
                                            .arg(exitCode)
                                            .arg(QString::fromLocal8Bit(err).trimmed()));
                }
            });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError err) {
        if (process_ != p || err == QProcess::Crashed) return;
        process_ = nullptr;
        const QString msg = p->errorString();
        p->deleteLater();
        emit playbackFailed(QStringLiteral("无法播放语音：%1").arg(msg));
    });
    p->start();
#else
    emit playbackFailed(QStringLiteral("当前平台暂不支持音频播放"));
#endif
}

}  // namespace yed