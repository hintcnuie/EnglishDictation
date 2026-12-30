#include "BundledAudio.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

namespace yed {

BundledAudio::BundledAudio() {
    QFile f(QStringLiteral(":/audio/manifest.json"));
    if (!f.open(QIODevice::ReadOnly)) return;

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return;
    const QJsonObject root = doc.object();
    const QJsonObject voices = root.value(QStringLiteral("voices")).toObject();
    enVoice_ = voices.value(QStringLiteral("EN")).toString().trimmed();
    zhVoice_ = voices.value(QStringLiteral("ZH")).toString().trimmed();
    wordCount_ = root.value(QStringLiteral("word_count")).toInt();

    const QJsonArray clips = root.value(QStringLiteral("clips")).toArray();
    for (const QJsonValue &v : clips) {
        const QJsonObject o = v.toObject();
        const QString lang = o.value(QStringLiteral("lang")).toString().trimmed().toUpper();
        const QString text = o.value(QStringLiteral("text")).toString().trimmed();
        const QString voice = o.value(QStringLiteral("voice")).toString().trimmed();
        QString file = o.value(QStringLiteral("file")).toString().trimmed();
        if (lang.isEmpty() || text.isEmpty() || voice.isEmpty() || file.isEmpty()) continue;
        if (!file.startsWith(QStringLiteral(":/"))) {
            file = QStringLiteral(":/") + file;
        }
        const QFileInfo fi(file);
        if (!fi.exists() || fi.size() <= 44) continue;

        any_.insert(key(lang, text), file);
        exact_.insert(key(lang, text, voice), file);
        bool duplicate = false;
        for (const BundledClip &clip : clips_) {
            if (clip.lang == lang && clip.text == text) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) clips_.push_back(BundledClip{text, lang, voice, file});
    }
}

const BundledAudio &BundledAudio::instance() {
    static const BundledAudio inst;
    return inst;
}

QString BundledAudio::key(const QString &lang, const QString &text) {
    return lang.toUpper() + QLatin1Char('|') + text;
}

QString BundledAudio::key(const QString &lang, const QString &text, const QString &voice) {
    return lang.toUpper() + QLatin1Char('|') + voice + QLatin1Char('|') + text;
}

QString BundledAudio::bundledVoice(const QString &lang) const {
    return lang.compare(QStringLiteral("EN"), Qt::CaseInsensitive) == 0 ? enVoice_ : zhVoice_;
}

QString BundledAudio::wavFor(const QString &text, const QString &lang, const QString &voice) const {
    const QString l = lang.toUpper();
    const QString t = text.trimmed();
    const QString v = voice.trimmed();
    if (t.isEmpty()) return {};
    const QString expected = bundledVoice(l);
    if (v.isEmpty() || expected.isEmpty() || v != expected) return {};
    return exact_.value(key(l, t, v));
}

QString BundledAudio::wavForAnyVoice(const QString &text, const QString &lang) const {
    const QString t = text.trimmed();
    if (t.isEmpty()) return {};
    return any_.value(key(lang.toUpper(), t));
}

}  // namespace yed