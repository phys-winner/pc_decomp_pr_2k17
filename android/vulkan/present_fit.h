#ifndef PREY_PRESENT_FIT_H
#define PREY_PRESENT_FIT_H
/* Where the picture lies in a window of another shape (split screen, free-form windows): as large as fits, in
 * the middle, black bars around it. A difference below 2 % (rounding of the render scale) fills the window.
 * The renderer and the touch input use the same rule. Returns 1 with bars. */
static inline int prey_present_fit(int window_w, int window_h, int game_w, int game_h, int *x, int *y, int *w, int *h) {
    *x = *y = 0; *w = window_w; *h = window_h;
    if (window_w <= 0 || window_h <= 0 || game_w <= 0 || game_h <= 0) return 0;
    const long long wide = (long long)window_w * game_h, tall = (long long)window_h * game_w;
    const long long difference = wide > tall ? wide - tall : tall - wide;
    if (difference * 50 <= (wide > tall ? wide : tall)) return 0;
    if (wide > tall) *w = (int)((tall + game_h / 2) / game_h); else *h = (int)((wide + game_w / 2) / game_w);
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
    *x = (window_w - *w) / 2; *y = (window_h - *h) / 2;
    return 1;
}
#endif
