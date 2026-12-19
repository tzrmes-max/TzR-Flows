#ifndef WL_FENV_H
#define WL_FENV_H
#define FE_TONEAREST 0
static inline int fegetround(void) { return FE_TONEAREST; }
static inline int fesetround(int r) { (void)r; return 0; }
#endif
