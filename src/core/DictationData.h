#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

namespace yed {

struct Word {
    int index = 0;       // 全册顺序号，从 1 开始（与默写纸题号一致）
    QString zh;          // 默写纸上的中文提示
    QString en;          // 默写纸上的英文答案（显示/核对用）
    QString spokenEn() const;  // 实际送去 TTS 的英文，去掉“（复数 …）”等注释
    QString spokenZh() const;  // 实际送去 TTS 的中文，去掉括号符号
};

struct Unit {
    int no = 0;
    QString title;
    QVector<Word> words;

    QString displayTitle() const { return QStringLiteral("Unit %1 · %2").arg(no).arg(title); }
};

struct WordBook {
    QString title;
    QString subtitle;
    QString source;
    QVector<Unit> units;

    int totalWords() const;
    bool loadFromFile(const QString &path, QString *error = nullptr);
    bool loadFromJson(const QByteArray &json, QString *error = nullptr);
};

// 去掉全角/半角括号（保留括号里的文字），用于中文提示朗读：体育（课）→ 体育课
QString stripBracketsForSpeech(const QString &text);
// 去掉括号及其中内容，用于英文答案朗读：child（复数 children）→ child
QString stripParentheticalForSpeech(const QString &text);

}  // namespace yed