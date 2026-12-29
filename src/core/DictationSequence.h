#pragma once

#include <QString>
#include <QVector>

namespace yed {

enum class DictationPhase {
    Idle,
    EnglishFirst,
    EnglishSecond,
    ChineseFirst,
    ChineseSecond,
    Pause,
    Finished,
};

enum class DictationMode {
    None,
    Auto,
    Manual,
};

struct SequenceStep {
    DictationPhase phase = DictationPhase::Idle;
    QString label;
};

// 一个单词固定四轮读音：英语 ×2 → 汉语 ×2，再停顿 pauseSeconds 秒。
QVector<SequenceStep> wordSteps();
QString phaseLabel(DictationPhase phase);
QString phaseShortLabel(DictationPhase phase);
bool isEnglishPhase(DictationPhase phase);
bool isChinesePhase(DictationPhase phase);
QString modeLabel(DictationMode mode);

}  // namespace yed