#ifndef PREY_AUDIO_RETRY_H
#define PREY_AUDIO_RETRY_H
/* Milliseconds; bounded even when a broken route repeatedly reports disconnect. */
static inline unsigned prey_audio_retry_ms(unsigned previous, int success) {
    if (success) return 250;
    if (previous < 20) return 20;
    return previous >= 1000 ? 2000 : previous * 2;
}
#endif
