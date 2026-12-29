#include "DictationData.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>

namespace yed {

QString stripBracketsForSpeech(const QString &text) {
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text) {
        if (ch == u'（' || ch == u'）' || ch == u'(' || ch == u')') continue;
        out.append(ch);
    }
    out = out.simplified();
    return out.isEmpty() ? text.trimmed() : out;
}

QString stripParentheticalForSpeech(const QString &text) {
    QString out;
    out.reserve(text.size());
    int depth = 0;
    for (const QChar ch : text) {
        if (ch == u'（' || ch == u'(') {
            ++depth;
            continue;
        }
        if (ch == u'）' || ch == u')') {
            if (depth > 0) --depth;
            continue;
        }
        if (depth == 0) out.append(ch);
    }
    out = out.simplified();
    return out.isEmpty() ? text.trimmed() : out;
}

QString Word::spokenEn() const {
    return stripParentheticalForSpeech(en);
}

QString Word::spokenZh() const {
    return stripBracketsForSpeech(zh);
}

int WordBook::totalWords() const {
    int n = 0;
    for (const Unit &u : units) n += u.words.size();
    return n;
}

bool WordBook::loadFromFile(const QString &path, QString *error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法打开词库文件：%1").arg(path);
        return false;
    }
    return loadFromJson(f.readAll(), error);
}

bool WordBook::loadFromJson(const QByteArray &json, QString *error) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("词库 JSON 解析失败：%1").arg(pe.errorString());
        return false;
    }
    const QJsonObject root = doc.object();
    const QJsonArray unitArr = root.value(QStringLiteral("units")).toArray();
    if (unitArr.isEmpty()) {
        if (error) *error = QStringLiteral("词库中没有单元数据");
        return false;
    }

    WordBook parsed;
    parsed.title = root.value(QStringLiteral("title")).toString();
    parsed.subtitle = root.value(QStringLiteral("subtitle")).toString();
    parsed.source = root.value(QStringLiteral("source")).toString();

    int runningIndex = 0;
    for (const QJsonValue &uv : unitArr) {
        const QJsonObject uo = uv.toObject();
        Unit unit;
        unit.no = uo.value(QStringLiteral("no")).toInt();
        unit.title = uo.value(QStringLiteral("title")).toString();
        const QJsonArray wordArr = uo.value(QStringLiteral("words")).toArray();
        if (unit.no <= 0 || unit.title.isEmpty() || wordArr.isEmpty()) {
            if (error) *error = QStringLiteral("单元数据不完整（no/title/words）");
            return false;
        }
        for (const QJsonValue &wv : wordArr) {
            const QJsonObject wo = wv.toObject();
            Word w;
            w.index = wo.value(QStringLiteral("index")).toInt();
            if (w.index <= 0) w.index = ++runningIndex;
            else runningIndex = w.index;
            w.zh = wo.value(QStringLiteral("zh")).toString().trimmed();
            w.en = wo.value(QStringLiteral("en")).toString().trimmed();
            if (w.zh.isEmpty() || w.en.isEmpty()) {
                if (error) *error = QStringLiteral("第 %1 条词条缺少 zh/en").arg(w.index);
                return false;
            }
            unit.words.push_back(w);
        }
        parsed.units.push_back(unit);
    }

    *this = std::move(parsed);
    return true;
}

}  // namespace yed