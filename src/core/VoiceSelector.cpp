#include "VoiceSelector.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>

namespace yed {

QString VoiceSelector::autoLabel() {
    return QStringLiteral("自动选择（优先 English / tingli）");
}

bool VoiceSelector::isAutoVoice(const QString &voice) {
    return voice.trimmed().isEmpty() || voice == QStringLiteral("auto");
}

QString VoiceSelector::normalizeBaseUrl(const QString &raw) {
    QString base = raw.trimmed();
    if (base.isEmpty()) return {};
    if (!base.contains(QStringLiteral("://"))) base.prepend(QStringLiteral("http://"));
    const QString lower = base.toLower();
    if (!lower.startsWith(QStringLiteral("http://")) && !lower.startsWith(QStringLiteral("https://"))) {
        return {};
    }
    while (base.endsWith(u'/')) base.chop(1);
    return base;
}

QVector<VoiceInfo> VoiceSelector::parseVoices(const QByteArray &json, QString *error) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error) *error = QStringLiteral("音色列表解析失败：%1").arg(pe.errorString());
        return {};
    }

    QJsonArray arr;
    if (doc.isObject()) {
        arr = doc.object().value(QStringLiteral("voices")).toArray();
    } else if (doc.isArray()) {
        arr = doc.array();
    }
    if (arr.isEmpty()) {
        if (error) *error = QStringLiteral("TTS 网关没有返回任何音色");
        return {};
    }

    QVector<VoiceInfo> result;
    result.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        VoiceInfo info;
        info.id = o.value(QStringLiteral("id")).toString().trimmed();
        info.desc = o.value(QStringLiteral("desc")).toString().trimmed();
        info.engine = o.value(QStringLiteral("engine")).toString().trimmed();
        info.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        if (!info.id.isEmpty()) result.push_back(info);
    }
    if (result.isEmpty()) {
        if (error) *error = QStringLiteral("TTS 网关返回的音色列表为空");
    }
    return result;
}

int VoiceSelector::scoreVoice(const QString &id, const QString &lang) {
    const QString lower = id.toLower();
    // 测试音与示例音色不参与自动选择
    if (lower.contains(QStringLiteral("mock")) || lower.contains(QStringLiteral("demo"))) {
        return -1000;
    }
    const bool hasEnglish = lower.contains(QStringLiteral("english"));
    const bool hasTingli = lower.contains(QStringLiteral("tingli"));
    int score = 0;

    if (lang.compare(QStringLiteral("EN"), Qt::CaseInsensitive) == 0) {
        if (hasEnglish && hasTingli) score = 190;
        else if (hasEnglish) score = 180;
        else if (hasTingli) score = 120;
        if (hasEnglish) {
            if (lower.contains(QStringLiteral("gentle"))) score += 8;
            if (lower.startsWith(QStringLiteral("girl"))) score += 4;
        }
    } else {
        // 中文意思朗读：tingli 里带中文听力的参考音色最适合读中文
        if (hasTingli && lower.contains(QStringLiteral("school"))) score = 220;
        else if (hasTingli && hasEnglish) score = 190;
        else if (hasTingli) score = 170;
        else if (hasEnglish) score = 110;
        if (!hasEnglish && !hasTingli) {
            // 兜底时优先常见中文童声
            if (lower.contains(QStringLiteral("girl_real"))) score = 40;
            else if (lower.contains(QStringLiteral("news_f"))) score = 30;
            else if (lower.contains(QStringLiteral("boy_hero"))) score = 20;
        }
    }
    return score;
}

QString VoiceSelector::pickVoice(const QVector<VoiceInfo> &voices, const QString &lang) {
    const VoiceInfo *best = nullptr;
    int bestScore = -9999;
    for (const VoiceInfo &v : voices) {
        if (!v.enabled) continue;
        const int s = scoreVoice(v.id, lang);
        if (s <= -1000) continue;
        if (!best || s > bestScore) {
            best = &v;
            bestScore = s;
        }
    }
    if (!best) return {};
    // 如果所有音色都不带 english/tingli，就取第一个可用音色
    if (bestScore <= 0) {
        for (const VoiceInfo &v : voices) {
            if (!v.enabled) continue;
            if (scoreVoice(v.id, lang) <= -1000) continue;
            return v.id;
        }
    }
    return best->id;
}

QString VoiceSelector::defaultRegistryUrl() {
    return QStringLiteral("http://192.168.50.60");
}

QString VoiceSelector::normalizeRegistryUrl(const QString &raw) {
    QString url = raw.trimmed();
    if (url.isEmpty()) return {};
    if (!url.contains(QStringLiteral("://"))) url.prepend(QStringLiteral("http://"));
    const QString lower = url.toLower();
    if (!lower.startsWith(QStringLiteral("http://")) && !lower.startsWith(QStringLiteral("https://"))) {
        return {};
    }
    while (url.endsWith(u'/')) url.chop(1);
    return url;
}

QString VoiceSelector::registryEndpoint(const QString &raw) {
    const QString base = normalizeRegistryUrl(raw);
    if (base.isEmpty()) return {};
    if (base.endsWith(QStringLiteral(".php"), Qt::CaseInsensitive)) return base;
    return base + QStringLiteral("/api/services.php");
}

QStringList VoiceSelector::parseRegistryGateways(const QByteArray &json) {
    QStringList urls;
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject()) return urls;
    const QJsonArray hosts = doc.object().value(QStringLiteral("hosts")).toArray();
    for (const QJsonValue &hv : hosts) {
        const QJsonObject h = hv.toObject();
        if (h.contains(QStringLiteral("online")) && !h.value(QStringLiteral("online")).toBool(true)) {
            continue;
        }
        const QString ip = h.value(QStringLiteral("ip")).toString().trimmed();
        if (ip.isEmpty()) continue;
        const QJsonArray services = h.value(QStringLiteral("services")).toArray();
        for (const QJsonValue &sv : services) {
            const QJsonObject s = sv.toObject();
            const QString name = s.value(QStringLiteral("name")).toString().trimmed();
            const QString lower = name.toLower();
            if (!lower.contains(QStringLiteral("tts")) && !lower.contains(QStringLiteral("gateway"))) {
                continue;
            }
            if (s.contains(QStringLiteral("is_up")) && !s.value(QStringLiteral("is_up")).toBool(true)) {
                continue;
            }
            if (s.contains(QStringLiteral("online")) &&
                !s.value(QStringLiteral("online")).toBool(true)) {
                continue;
            }
            const int port = s.value(QStringLiteral("port")).toInt(8080);
            if (port <= 0 || port > 65535) continue;
            QString proto = s.value(QStringLiteral("proto")).toString().trimmed().toLower();
            if (proto != QStringLiteral("http") && proto != QStringLiteral("https")) {
                proto = QStringLiteral("http");
            }
            const QString url = QStringLiteral("%1://%2:%3").arg(proto, ip).arg(port);
            if (!urls.contains(url)) urls << url;
        }
    }
    return urls;
}

QStringList VoiceSelector::candidateUrls(const QString &savedUrl) {
    QStringList urls;
    const QString saved = normalizeBaseUrl(savedUrl);
    if (!saved.isEmpty()) urls << saved;
    const QStringList defaults = {
        QStringLiteral("http://127.0.0.1:8080"),
        QStringLiteral("http://127.0.0.1:8081"),
        QStringLiteral("http://192.168.50.246:8080"),
        QStringLiteral("http://192.168.50.249:8080"),
    };
    for (const QString &u : defaults) {
        if (!urls.contains(u)) urls << u;
    }
    return urls;
}

}  // namespace yed