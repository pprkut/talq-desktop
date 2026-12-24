#pragma once

#include <QByteArray>

// Plays a WAV held in memory: the Linux counterpart of PlaySoundA(SND_MEMORY | SND_ASYNC), and
// like it one channel per program, so a new sound replaces the one that is playing. That is what
// makes a busy tone end the ringback. GUI thread only.
namespace talq::sound {

// 16-bit PCM WAV. `loop` repeats it until stop() or the next play().
void play(const QByteArray &wav, bool loop = false);
void stop();

// The desktop's own "new message" sound from its sound theme, "" when the theme has none.
QString systemMessageSound();

} // namespace talq::sound
