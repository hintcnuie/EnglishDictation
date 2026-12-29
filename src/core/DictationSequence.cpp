#include "DictationSequence.h"

namespace yed {

QVector<SequenceStep> wordSteps() {
    return {
        {DictationPhase::EnglishFirst, QStringLiteral("英语 · 第 1 遍")},
        {DictationPhase::EnglishSecond, QStringLiteral("英语 · 第 2 遍")},
        {DictationPhase::ChineseFirst, QStringLiteral("中文意思 · 第 1 遍")},
        {DictationPhase::ChineseSecond, QStringLiteral("中文意思 · 第 2 遍")},
    };
}

QString phaseLabel(DictationPhase phase) {
    switch (phase) {
        case DictationPhase::Idle: return QStringLiteral("准备就绪");
        case DictationPhase::EnglishFirst: return QStringLiteral("英语 · 第 1 遍");
        case DictationPhase::EnglishSecond: return QStringLiteral("英语 · 第 2 遍");
        case DictationPhase::ChineseFirst: return QStringLiteral("中文意思 · 第 1 遍");
        case DictationPhase::ChineseSecond: return QStringLiteral("中文意思 · 第 2 遍");
        case DictationPhase::Pause: return QStringLiteral("停顿书写");
        case DictationPhase::Finished: return QStringLiteral("听写完成");
    }
    return {};
}

QString phaseShortLabel(DictationPhase phase) {
    switch (phase) {
        case DictationPhase::Idle: return QStringLiteral("准备");
        case DictationPhase::EnglishFirst: return QStringLiteral("英语 1/2");
        case DictationPhase::EnglishSecond: return QStringLiteral("英语 2/2");
        case DictationPhase::ChineseFirst: return QStringLiteral("中文 1/2");
        case DictationPhase::ChineseSecond: return QStringLiteral("中文 2/2");
        case DictationPhase::Pause: return QStringLiteral("停顿");
        case DictationPhase::Finished: return QStringLiteral("完成");
    }
    return {};
}

bool isEnglishPhase(DictationPhase phase) {
    return phase == DictationPhase::EnglishFirst || phase == DictationPhase::EnglishSecond;
}

bool isChinesePhase(DictationPhase phase) {
    return phase == DictationPhase::ChineseFirst || phase == DictationPhase::ChineseSecond;
}

QString modeLabel(DictationMode mode) {
    switch (mode) {
        case DictationMode::None: return QStringLiteral("待机");
        case DictationMode::Auto: return QStringLiteral("自动听写");
        case DictationMode::Manual: return QStringLiteral("手动点播");
    }
    return {};
}

}  // namespace yed