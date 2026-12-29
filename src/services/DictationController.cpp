#include "DictationController.h"

#include <algorithm>

#include "AudioPlayer.h"
#include "TtsClient.h"

namespace yed {

DictationController::DictationController(TtsClient *tts, AudioPlayer *audio, QObject *parent)
    : QObject(parent), tts_(tts), audio_(audio) {
    pauseTimer_.setInterval(50);
    pauseTimer_.setTimerType(Qt::PreciseTimer);
    connect(&pauseTimer_, &QTimer::timeout, this, &DictationController::onPauseTimer);
    connect(tts_, &TtsClient::synthesisReady, this, &DictationController::onSpeechReady);
    connect(tts_, &TtsClient::synthesisFailed, this, &DictationController::onSynthesisFailed);
    connect(audio_, &AudioPlayer::playbackFinished, this, &DictationController::onPlaybackFinished);
    connect(audio_, &AudioPlayer::playbackFailed, this, &DictationController::onPlaybackFailed);
}

void DictationController::setPauseSeconds(int seconds) {
    pauseSeconds_ = std::clamp(seconds, 1, 120);
}

void DictationController::setVoices(const QString &enVoice, const QString &zhVoice) {
    enVoice_ = enVoice.trimmed();
    zhVoice_ = zhVoice.trimmed();
}

Word DictationController::currentWord() const {
    if (currentPos_ < 0 || currentPos_ >= queue_.size()) return {};
    return queue_.at(currentPos_);
}

int DictationController::remainingPauseSeconds() const {
    if (phase_ != DictationPhase::Pause) return 0;
    if (paused_) return int((pauseRemainingAtStartMs_ + 999) / 1000);
    const qint64 remaining = pauseRemainingAtStartMs_ - pauseClock_.elapsed();
    if (remaining <= 0) return 0;
    return int((remaining + 999) / 1000);
}

bool DictationController::startAuto(const Unit &unit, int startPos) {
    if (unit.words.isEmpty()) {
        emit errorOccurred(QStringLiteral("这个单元没有单词"));
        return false;
    }
    stop();
    queue_ = unit.words;
    unitNo_ = unit.no;
    unitTitle_ = unit.title;
    mode_ = DictationMode::Auto;
    beginWord(std::clamp(startPos, 0, int(queue_.size()) - 1));
    return true;
}

bool DictationController::startManual(const Unit &unit, int pos) {
    if (unit.words.isEmpty() || pos < 0 || pos >= unit.words.size()) {
        emit errorOccurred(QStringLiteral("无效的单词位置"));
        return false;
    }
    stop();
    queue_ = unit.words;
    unitNo_ = unit.no;
    unitTitle_ = unit.title;
    mode_ = DictationMode::Manual;
    beginWord(pos);
    return true;
}

void DictationController::beginWord(int pos) {
    if (pos < 0 || pos >= queue_.size()) return;
    pauseTimer_.stop();
    audio_->stop();
    ++requestSeq_;
    pendingRequestId_.clear();
    busy_ = false;
    const bool wasPaused = paused_;
    paused_ = false;
    currentPos_ = pos;
    phase_ = DictationPhase::EnglishFirst;
    lastTickSeconds_ = -1;
    prefetchToken_.clear();
    prefetchPos_ = -1;
    if (wasPaused) emit pausedChanged(false);
    emit stateChanged();
    requestSpeech();
}

void DictationController::requestSpeech() {
    if (mode_ == DictationMode::None || paused_) return;
    const Word w = currentWord();
    if (w.index <= 0) {
        fail(QStringLiteral("当前没有可听写的单词"));
        return;
    }
    const bool english = isEnglishPhase(phase_);
    const QString text = english ? w.spokenEn() : w.spokenZh();
    const QString voice = english ? enVoice_ : zhVoice_;
    const QString lang = english ? QStringLiteral("EN") : QStringLiteral("ZH");
    if (voice.isEmpty()) {
        fail(english ? QStringLiteral("没有可用的英语音色，请检查 TTS 网关或在设置里选择音色")
                     : QStringLiteral("没有可用的中文音色，请检查 TTS 网关或在设置里选择音色"));
        return;
    }
    pendingRequestId_ = QString::number(++requestSeq_);
    busy_ = true;
    emit stateChanged();
    tts_->synthesize(text, voice, lang, pendingRequestId_);
}

void DictationController::onSpeechReady(const QString &requestId, const QString &wavPath) {
    if (requestId.startsWith(QStringLiteral("pf:"))) {
        handlePrefetchResult(requestId, true);
        return;
    }
    if (mode_ == DictationMode::None || paused_) return;
    if (requestId != pendingRequestId_) return;
    pendingRequestId_.clear();
    busy_ = false;
    emit stateChanged();
    audio_->playFile(wavPath);
}

void DictationController::onSynthesisFailed(const QString &requestId, const QString &message) {
    if (requestId.startsWith(QStringLiteral("pf:"))) {
        handlePrefetchResult(requestId, false);
        return;
    }
    if (requestId != pendingRequestId_) return;
    fail(message);
}

void DictationController::onPlaybackFinished() {
    if (mode_ == DictationMode::None || paused_) return;
    switch (phase_) {
        case DictationPhase::EnglishFirst:
            phase_ = DictationPhase::EnglishSecond;
            emit stateChanged();
            requestSpeech();
            break;
        case DictationPhase::EnglishSecond:
            phase_ = DictationPhase::ChineseFirst;
            emit stateChanged();
            requestSpeech();
            break;
        case DictationPhase::ChineseFirst:
            phase_ = DictationPhase::ChineseSecond;
            emit stateChanged();
            requestSpeech();
            break;
        case DictationPhase::ChineseSecond:
            beginPause();
            break;
        default:
            break;
    }
}

void DictationController::onPlaybackFailed(const QString &message) {
    if (mode_ == DictationMode::None) return;
    fail(message);
}

void DictationController::beginPause() {
    phase_ = DictationPhase::Pause;
    pauseTotalMs_ = pauseSeconds_ * 1000;
    pauseRemainingAtStartMs_ = pauseTotalMs_;
    lastTickSeconds_ = pauseSeconds_;
    pauseClock_.restart();
    pauseTimer_.start();
    emit stateChanged();
    emit pauseTick(lastTickSeconds_);
    if (mode_ == DictationMode::Auto) startPrefetchNextWord();
}

void DictationController::startPrefetchNextWord() {
    if (currentPos_ + 1 >= queue_.size()) return;
    if (enVoice_.isEmpty() || zhVoice_.isEmpty()) return;
    const int nextPos = currentPos_ + 1;
    prefetchSeq_ += 1;
    prefetchToken_ = QString::number(prefetchSeq_);
    prefetchPos_ = nextPos;
    const Word w = queue_.at(nextPos);
    tts_->synthesize(w.spokenEn(), enVoice_, QStringLiteral("EN"),
                     QStringLiteral("pf:%1:en").arg(prefetchToken_));
}

void DictationController::handlePrefetchResult(const QString &requestId, bool ok) {
    // 格式：pf:<token>:en 或 pf:<token>:zh
    const QStringList parts = requestId.split(u':');
    if (parts.size() != 3) return;
    const QString token = parts.at(1);
    const QString stage = parts.at(2);
    if (token != prefetchToken_) return;
    if (stage == QStringLiteral("en")) {
        const bool stillPauseForNext = ok && mode_ == DictationMode::Auto &&
                                       phase_ == DictationPhase::Pause &&
                                       currentPos_ + 1 == prefetchPos_ &&
                                       prefetchPos_ >= 0 && prefetchPos_ < queue_.size();
        if (stillPauseForNext) {
            const Word w = queue_.at(prefetchPos_);
            tts_->synthesize(w.spokenZh(), zhVoice_, QStringLiteral("ZH"),
                             QStringLiteral("pf:%1:zh").arg(prefetchToken_));
        } else {
            prefetchToken_.clear();
            prefetchPos_ = -1;
        }
        return;
    }
    if (stage == QStringLiteral("zh")) {
        prefetchToken_.clear();
        prefetchPos_ = -1;
    }
}

void DictationController::onPauseTimer() {
    if (mode_ == DictationMode::None || paused_ || phase_ != DictationPhase::Pause) return;
    const qint64 remaining = pauseRemainingAtStartMs_ - pauseClock_.elapsed();
    if (remaining <= 0) {
        pauseTimer_.stop();
        emit pauseTick(0);
        advanceAfterPause();
        return;
    }
    const int secs = int((remaining + 999) / 1000);
    if (secs != lastTickSeconds_) {
        lastTickSeconds_ = secs;
        emit pauseTick(secs);
    }
}

void DictationController::advanceAfterPause() {
    if (mode_ == DictationMode::Auto) {
        if (currentPos_ + 1 < queue_.size()) {
            beginWord(currentPos_ + 1);
        } else {
            finishSequence(true);
        }
    } else if (mode_ == DictationMode::Manual) {
        finishSequence(false);
    }
}

void DictationController::finishSequence(bool wasAuto) {
    pauseTimer_.stop();
    prefetchToken_.clear();
    prefetchPos_ = -1;
    pendingRequestId_.clear();
    ++requestSeq_;
    busy_ = false;
    const bool wasPaused = paused_;
    paused_ = false;
    mode_ = DictationMode::None;
    phase_ = DictationPhase::Finished;
    if (wasPaused) emit pausedChanged(false);
    emit stateChanged();
    emit finished(wasAuto);
}

void DictationController::fail(const QString &message) {
    pauseTimer_.stop();
    prefetchToken_.clear();
    prefetchPos_ = -1;
    audio_->stop();
    pendingRequestId_.clear();
    ++requestSeq_;
    busy_ = false;
    const bool wasPaused = paused_;
    paused_ = false;
    mode_ = DictationMode::None;
    phase_ = DictationPhase::Idle;
    if (wasPaused) emit pausedChanged(false);
    emit errorOccurred(message);
    emit stateChanged();
}

void DictationController::stopPauseClockKeepRemaining() {
    if (phase_ != DictationPhase::Pause) return;
    const qint64 remaining = pauseRemainingAtStartMs_ - pauseClock_.elapsed();
    pauseRemainingAtStartMs_ = int(std::max<qint64>(0, remaining));
}

void DictationController::pause() {
    if (mode_ == DictationMode::None || paused_ || phase_ == DictationPhase::Finished) return;
    paused_ = true;
    if (phase_ == DictationPhase::Pause) {
        stopPauseClockKeepRemaining();
        pauseTimer_.stop();
    } else {
        audio_->stop();
        pendingRequestId_.clear();
        ++requestSeq_;
        busy_ = false;
    }
    emit pausedChanged(true);
    emit stateChanged();
}

void DictationController::resume() {
    if (!paused_) return;
    paused_ = false;
    if (phase_ == DictationPhase::Pause) {
        if (pauseRemainingAtStartMs_ <= 0) {
            emit pausedChanged(false);
            advanceAfterPause();
            return;
        }
        pauseClock_.restart();
        pauseTimer_.start();
        emit pausedChanged(false);
        emit stateChanged();
    } else {
        // 朗读中途暂停后继续：从当前单词的“英语第 1 遍”重新开始，避免半句话
        beginWord(currentPos_);
    }
}

void DictationController::togglePause() {
    if (paused_) resume();
    else pause();
}

void DictationController::repeatCurrent() {
    if (mode_ == DictationMode::None || currentPos_ < 0) return;
    beginWord(currentPos_);
}

void DictationController::stop() {
    pauseTimer_.stop();
    prefetchToken_.clear();
    prefetchPos_ = -1;
    audio_->stop();
    pendingRequestId_.clear();
    ++requestSeq_;
    busy_ = false;
    const bool wasPaused = paused_;
    paused_ = false;
    mode_ = DictationMode::None;
    phase_ = DictationPhase::Idle;
    currentPos_ = -1;
    lastTickSeconds_ = -1;
    if (wasPaused) emit pausedChanged(false);
    emit stateChanged();
}

}  // namespace yed