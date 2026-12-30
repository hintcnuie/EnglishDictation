#pragma once

#include <QHash>
#include <QString>
#include <QVector>

namespace yed {

struct BundledClip {
    QString text;
    QString lang;
    QString voice;
    QString file;
};

// 读取打包进 Qt 资源的内置离线语音（:/audio/manifest.json 与 WAV 文件）。
// 内置语音按“语言 + 朗读文本”索引，使用打包时固定的 English / tingli 音色录制。
class BundledAudio {
public:
    static const BundledAudio &instance();

    bool isAvailable() const { return !any_.isEmpty(); }
    int clipCount() const { return any_.size(); }
    int wordCount() const { return wordCount_; }

    // 默认录制音色（EN 为 girl_english_gentle，ZH 为 man_tingli_school_kaoshi）
    QString bundledVoice(const QString &lang) const;

    // 只有请求音色与内置录制音色一致时才命中，避免用户改音色后仍读旧录音。
    QString wavFor(const QString &text, const QString &lang, const QString &voice) const;

    // 任意音色都可回退到内置录音（网关不可用或自定义音色合成失败时使用）。
    QString wavForAnyVoice(const QString &text, const QString &lang) const;

    // 清单中的全部唯一语音片段（EN/ZH 共 277 段），用于经 TTS Gateway 批量重新生成。
    const QVector<BundledClip> &clips() const { return clips_; }

private:
    BundledAudio();
    static QString key(const QString &lang, const QString &text);
    static QString key(const QString &lang, const QString &text, const QString &voice);

    QHash<QString, QString> exact_;
    QHash<QString, QString> any_;
    QVector<BundledClip> clips_;
    QString enVoice_;
    QString zhVoice_;
    int wordCount_ = 0;
};

}  // namespace yed