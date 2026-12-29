#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>

#include "core/DictationData.h"
#include "core/DictationSequence.h"

namespace yed {

class AudioPlayer;
class TtsClient;

class DictationController : public QObject {
    Q_OBJECT
public:
    explicit DictationController(TtsClient *tts, AudioPlayer *audio, QObject *parent = nullptr);

    void setPauseSeconds(int seconds);
    int pauseSeconds() const { return pauseSeconds_; }

    void setVoices(const QString &enVoice, const QString &zhVoice);
    QString englishVoice() const { return enVoice_; }
    QString chineseVoice() const { return zhVoice_; }

    bool startAuto(const Unit &unit, int startPos = 0);
    bool startManual(const Unit &unit, int pos);
    void togglePause();
    void pause();
    void resume();
    void repeatCurrent();
    void stop();

    bool isActive() const { return mode_ != DictationMode::None; }
    bool isPaused() const { return paused_; }
    bool isBusy() const { return busy_; }
    bool isFinished() const { return phase_ == DictationPhase::Finished; }
    DictationMode mode() const { return mode_; }
    DictationPhase phase() const { return phase_; }

    int queueSize() const { return queue_.size(); }
    int currentPos() const { return currentPos_; }
    Word currentWord() const;
    int currentUnitNo() const { return unitNo_; }
    QString currentUnitTitle() const { return unitTitle_; }

    int remainingPauseSeconds() const;
    int pauseTotalSeconds() const { return pauseSeconds_; }

signals:
    void stateChanged();
    void pausedChanged(bool paused);
    void pauseTick(int secondsLeft);
    void errorOccurred(const QString &message);
    void finished(bool autoMode);

private:
    void beginWord(int pos);
    void requestSpeech();
    void onSpeechReady(const QString &requestId, const QString &wavPath);
    void onSynthesisFailed(const QString &requestId, const QString &message);
    void onPlaybackFinished();
    void onPlaybackFailed(const QString &message);
    void onPauseTimer();
    void beginPause();
    void advanceAfterPause();
    void finishSequence(bool wasAuto);
    void fail(const QString &message);
    void stopPauseClockKeepRemaining();
    void startPrefetchNextWord();
    void handlePrefetchResult(const QString &requestId, bool ok);

    TtsClient *tts_ = nullptr;
    AudioPlayer *audio_ = nullptr;

    int pauseSeconds_ = 15;
    QString enVoice_;
    QString zhVoice_;

    QVector<Word> queue_;
    int unitNo_ = 0;
    QString unitTitle_;
    DictationMode mode_ = DictationMode::None;
    DictationPhase phase_ = DictationPhase::Idle;
    int currentPos_ = -1;
    bool paused_ = false;
    bool busy_ = false;

    int requestSeq_ = 0;
    QString pendingRequestId_;

    QTimer pauseTimer_;
    QElapsedTimer pauseClock_;
    int pauseTotalMs_ = 0;
    int pauseRemainingAtStartMs_ = 0;
    int lastTickSeconds_ = -1;

    int prefetchSeq_ = 0;
    QString prefetchToken_;
    int prefetchPos_ = -1;
};

}  // namespace yed