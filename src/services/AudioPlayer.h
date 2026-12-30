#pragma once

#include <QObject>
#include <QString>

class QProcess;

namespace yed {

// 跨平台音频播放后端：
// - macOS：调用系统自带的 /usr/bin/afplay；
// - Windows：调用系统自带的 winmm（PlaySoundW 异步播放 WAV），并按 WAV 头计算时长触发完成信号；
// - Qt 资源路径（:/audio/...）会先释放到本机缓存文件再播放（PlaySoundW / afplay 不能直接读 qrc）；
// - 测试：设置 YED_AUDIO_FAKE=1 时不访问真实音频设备，5 ms 后模拟播放完成。
class AudioPlayer : public QObject {
    Q_OBJECT
public:
    explicit AudioPlayer(QObject *parent = nullptr);
    ~AudioPlayer() override;

    bool isPlaying() const;
    void playFile(const QString &wavPath);
    void stop();

    // 把 Qt 资源路径（:/audio/...）复制为本机真实缓存文件并返回路径；普通文件路径原样返回。
    static QString materializeAudioFile(const QString &wavPath, QString *error = nullptr);

signals:
    void playbackFinished();
    void playbackFailed(const QString &message);

private:
#ifdef Q_OS_WIN
    bool playing_ = false;
#else
    QProcess *process_ = nullptr;
#endif
    quint64 seq_ = 0;
};

}  // namespace yed