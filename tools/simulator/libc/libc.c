/* A small C library for the LOOP.Y Flow simulator's WebAssembly build: what the firmware's host build needs. */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <limits.h>
#include "include/stdio.h"
#include "include/stdlib.h"
#include "include/string.h"
#include "include/math.h"
#include "include/time.h"

#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
IMPORT("js_write") void js_write(int fd, const char *p, int n);
IMPORT("js_now_ms") double js_now_ms(void);

int errno;
/* ---- memory and strings ---- */
void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { unsigned char *a = d; const unsigned char *b = s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if (a == b || !n) return d;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
int memcmp(const void *x, const void *y, size_t n)
{
    const unsigned char *a = x, *b = y;
    for (; n; n--, a++, b++) if (*a != *b) return *a - *b;
    return 0;
}
void *memchr(const void *s, int c, size_t n) { const unsigned char *p = s; for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p; return 0; }
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
size_t strnlen(const char *s, size_t n) { size_t i = 0; while (i < n && s[i]) i++; return i; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) { if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b; }
    return 0;
}
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) {} return r; }
char *strncpy(char *d, const char *s, size_t n) { char *r = d; for (; n && *s; n--) *d++ = *s++; for (; n; n--) *d++ = 0; return r; }
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
char *strncat(char *d, const char *s, size_t n) { char *e = d + strlen(d); while (n-- && *s) *e++ = *s++; *e = 0; return d; }
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
char *strrchr(const char *s, int c) { const char *r = 0; for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
char *strstr(const char *h, const char *n)
{
    size_t l = strlen(n);
    if (!l) return (char *)h;
    for (; *h; h++) if (!strncmp(h, n, l)) return (char *)h;
    return 0;
}
size_t strspn(const char *s, const char *a) { size_t n = 0; while (s[n] && strchr(a, s[n])) n++; return n; }
size_t strcspn(const char *s, const char *r) { size_t n = 0; while (s[n] && !strchr(r, s[n])) n++; return n; }
char *strtok(char *s, const char *d)
{
    static char *p;
    if (s) p = s;
    if (!p) return 0;
    p += strspn(p, d);
    if (!*p) return p = 0;
    s = p; p += strcspn(p, d);
    if (*p) *p++ = 0; else p = 0;
    return s;
}
char *strerror(int e) { (void)e; return "error"; }
/* ---- memory: a heap that only grows (the simulator allocates a few buffers at start) ---- */
static unsigned char heap[8u << 20];
static size_t heap_top;
void *malloc(size_t n)
{
    size_t *p;
    n = (n + 15u) & ~(size_t)15u;
    if (heap_top + n + 16u > sizeof heap) return 0;
    p = (size_t *)(heap + heap_top);
    *p = n;
    heap_top += n + 16u;
    return (unsigned char *)p + 16u;
}
void *calloc(size_t n, size_t s) { void *p = malloc(n * s); if (p) memset(p, 0, n * s); return p; }
void *realloc(void *o, size_t n)
{
    void *p;
    size_t old;
    if (!o) return malloc(n);
    old = *(size_t *)((unsigned char *)o - 16u);
    if (n <= old) return o;
    p = malloc(n);
    if (p) memcpy(p, o, old);
    return p;
}
void free(void *p) { (void)p; }
char *strdup(const char *s) { size_t n = strlen(s) + 1; char *d = malloc(n); if (d) memcpy(d, s, n); return d; }
/* ---- numbers from text ---- */
static int digit(int c, int b)
{
    int v = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'z' ? (c | 32) - 'a' + 10 : 99;
    return v < b ? v : -1;
}
unsigned long long strtoull(const char *s, char **e, int b)
{
    unsigned long long v = 0;
    int neg = 0, d;
    while (*s == ' ' || (*s >= 9 && *s <= 13)) s++;
    if (*s == '+' || *s == '-') neg = *s++ == '-';
    if ((b == 0 || b == 16) && s[0] == '0' && (s[1] | 32) == 'x') { s += 2; b = 16; }
    else if (b == 0) b = s[0] == '0' ? 8 : 10;
    while ((d = digit(*s, b)) >= 0) { v = v * (unsigned)b + (unsigned)d; s++; }
    if (e) *e = (char *)s;
    return neg ? (unsigned long long)(-(long long)v) : v;
}
long long strtoll(const char *s, char **e, int b) { return (long long)strtoull(s, e, b); }
unsigned long strtoul(const char *s, char **e, int b) { return (unsigned long)strtoull(s, e, b); }
long strtol(const char *s, char **e, int b) { return (long)strtoll(s, e, b); }
int atoi(const char *s) { return (int)strtol(s, 0, 10); }
long atol(const char *s) { return strtol(s, 0, 10); }
double strtod(const char *s, char **e)
{
    double v = 0, f = 1;
    int neg = 0, ex = 0, eneg = 0;
    while (*s == ' ' || (*s >= 9 && *s <= 13)) s++;
    if (*s == '+' || *s == '-') neg = *s++ == '-';
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    if (*s == '.') { s++; while (*s >= '0' && *s <= '9') { f /= 10; v += (*s++ - '0') * f; } }
    if ((*s | 32) == 'e') {
        const char *t = s + 1;
        if (*t == '+' || *t == '-') eneg = *t++ == '-';
        if (*t >= '0' && *t <= '9') { s = t; while (*s >= '0' && *s <= '9') ex = ex * 10 + (*s++ - '0'); }
    }
    while (ex--) v = eneg ? v / 10 : v * 10;
    if (e) *e = (char *)s;
    return neg ? -v : v;
}
float strtof(const char *s, char **e) { return (float)strtod(s, e); }
double atof(const char *s) { return strtod(s, 0); }
int abs(int x) { return x < 0 ? -x : x; }
long labs(long x) { return x < 0 ? -x : x; }
long long llabs(long long x) { return x < 0 ? -x : x; }
_Noreturn void exit(int c) { (void)c; __builtin_trap(); }
_Noreturn void abort(void) { __builtin_trap(); }
char *getenv(const char *n) { (void)n; return 0; }
int system(const char *c) { (void)c; return -1; }
static unsigned long long rnd = 88172645463325252ull;
int rand(void) { rnd ^= rnd << 13; rnd ^= rnd >> 7; rnd ^= rnd << 17; return (int)(rnd >> 33); }
void srand(unsigned s) { rnd = s ? s : 1; }
void qsort(void *b, size_t n, size_t s, int (*c)(const void *, const void *))
{
    unsigned char *a = b, t[256];
    size_t i, j;
    if (s > sizeof t) return;
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && c(a + (j - 1) * s, a + j * s) > 0; j--) {
            memcpy(t, a + j * s, s); memcpy(a + j * s, a + (j - 1) * s, s); memcpy(a + (j - 1) * s, t, s);
        }
}
/* ---- time ---- */
int clock_gettime(clockid_t c, struct timespec *t)
{
    double ms = js_now_ms();
    (void)c;
    t->tv_sec = (time_t)(ms / 1000.0);
    t->tv_nsec = (long)((ms - (double)t->tv_sec * 1000.0) * 1e6);
    return 0;
}
time_t time(time_t *t) { time_t v = (time_t)(js_now_ms() / 1000.0); if (t) *t = v; return v; }
clock_t clock(void) { return (clock_t)(js_now_ms() * 1000.0); }
/* ---- printf ---- */
typedef struct { char *b; size_t n, at; } sink_t;
static void put(sink_t *o, char c) { if (o->at + 1 < o->n) o->b[o->at] = c; o->at++; }
static void puts_n(sink_t *o, const char *s, int n) { while (n-- > 0) put(o, *s++); }
static void pad(sink_t *o, char c, int n) { while (n-- > 0) put(o, c); }
static int fmt_u(char *t, unsigned long long v, int b, int up)
{
    char r[32]; int n = 0, i;
    const char *dg = up ? "0123456789ABCDEF" : "0123456789abcdef";
    do { r[n++] = dg[v % (unsigned)b]; v /= (unsigned)b; } while (v);
    for (i = 0; i < n; i++) t[i] = r[n - 1 - i];
    return n;
}
static int fmt_f(char *t, double v, int prec)
{   /* fixed point, enough for a simulator's debug lines */
    int n = 0, i;
    unsigned long long ip;
    double fp, m = 1;
    if (v != v) { memcpy(t, "nan", 3); return 3; }
    if (v < 0) { t[n++] = '-'; v = -v; }
    if (v > 1e18) { memcpy(t + n, "inf", 3); return n + 3; }
    for (i = 0; i < prec; i++) m *= 10;
    v += 0.5 / m;
    ip = (unsigned long long)v;
    fp = v - (double)ip;
    n += fmt_u(t + n, ip, 10, 0);
    if (prec > 0) {
        t[n++] = '.';
        for (i = 0; i < prec && i < 20; i++) { fp *= 10; t[n++] = (char)('0' + (int)fp); fp -= (int)fp; }
    }
    return n;
}
int vsnprintf(char *b, size_t n, const char *f, va_list ap)
{
    sink_t o = {b, n, 0};
    for (; *f; f++) {
        int left = 0, zero = 0, plus = 0, space = 0, w = 0, prec = -1, lng = 0, len;
        char t[64], sign = 0;
        const char *s;
        if (*f != '%') { put(&o, *f); continue; }
        f++;
        for (;; f++) {
            if (*f == '-') left = 1; else if (*f == '0') zero = 1; else if (*f == '+') plus = 1;
            else if (*f == ' ') space = 1; else if (*f == '#') {} else break;
        }
        if (*f == '*') { w = va_arg(ap, int); if (w < 0) { left = 1; w = -w; } f++; }
        else while (*f >= '0' && *f <= '9') w = w * 10 + (*f++ - '0');
        if (*f == '.') {
            f++; prec = 0;
            if (*f == '*') { prec = va_arg(ap, int); f++; }
            else while (*f >= '0' && *f <= '9') prec = prec * 10 + (*f++ - '0');
        }
        while (*f == 'l' || *f == 'h' || *f == 'z' || *f == 'j' || *f == 't' || *f == 'L') { if (*f == 'l' || *f == 'j') lng++; if (*f == 'z' || *f == 't') lng = 1; f++; }
        switch (*f) {
        case 'd': case 'i': {
            long long v = lng >= 2 ? va_arg(ap, long long) : lng == 1 ? va_arg(ap, long) : va_arg(ap, int);
            unsigned long long u = v < 0 ? (unsigned long long)(-v) : (unsigned long long)v;
            sign = v < 0 ? '-' : plus ? '+' : space ? ' ' : 0;
            len = fmt_u(t, u, 10, 0);
            goto num;
        }
        case 'u': case 'x': case 'X': case 'o': {
            unsigned long long u = lng >= 2 ? va_arg(ap, unsigned long long) : lng == 1 ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            len = fmt_u(t, u, *f == 'u' ? 10 : *f == 'o' ? 8 : 16, *f == 'X');
        num:
            if (prec >= 0) zero = 0;
            {
                int z = prec > len ? prec - len : 0, tot = len + z + (sign != 0);
                if (!left && !zero) pad(&o, ' ', w - tot);
                if (sign) put(&o, sign);
                if (!left && zero) pad(&o, '0', w - tot);
                pad(&o, '0', z);
                puts_n(&o, t, len);
                if (left) pad(&o, ' ', w - tot);
            }
            break;
        }
        case 'p': len = fmt_u(t, (uintptr_t)va_arg(ap, void *), 16, 0); put(&o, '0'); put(&o, 'x'); puts_n(&o, t, len); break;
        case 'c': t[0] = (char)va_arg(ap, int); if (!left) pad(&o, ' ', w - 1); put(&o, t[0]); if (left) pad(&o, ' ', w - 1); break;
        case 's':
            s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            len = (int)strlen(s);
            if (prec >= 0 && len > prec) len = prec;
            if (!left) pad(&o, ' ', w - len);
            puts_n(&o, s, len);
            if (left) pad(&o, ' ', w - len);
            break;
        case 'f': case 'F': case 'g': case 'G': case 'e': case 'E':
            len = fmt_f(t, va_arg(ap, double), prec < 0 ? 6 : prec);
            if (!left) pad(&o, ' ', w - len);
            puts_n(&o, t, len);
            if (left) pad(&o, ' ', w - len);
            break;
        case '%': put(&o, '%'); break;
        default: put(&o, '%'); put(&o, *f); break;
        }
    }
    if (n) b[o.at < n ? o.at : n - 1] = 0;
    return (int)o.at;
}
int snprintf(char *b, size_t n, const char *f, ...) { va_list a; int r; va_start(a, f); r = vsnprintf(b, n, f, a); va_end(a); return r; }
int sprintf(char *b, const char *f, ...) { va_list a; int r; va_start(a, f); r = vsnprintf(b, 4096, f, a); va_end(a); return r; }
struct wl_file { int fd; };
static struct wl_file f_in = {0}, f_out = {1}, f_err = {2}, f_log = {3};
FILE *stdin = &f_in, *stdout = &f_out, *stderr = &f_err;
FILE *wl_log_file(void) { return &f_log; }
int vfprintf(FILE *s, const char *f, va_list ap)
{
    char b[512];
    int n = vsnprintf(b, sizeof b, f, ap);
    if (s && s->fd) js_write(s->fd, b, n < (int)sizeof b ? n : (int)sizeof b - 1);
    return n;
}
int fprintf(FILE *s, const char *f, ...) { va_list a; int r; va_start(a, f); r = vfprintf(s, f, a); va_end(a); return r; }
int vprintf(const char *f, va_list ap) { return vfprintf(stdout, f, ap); }
int printf(const char *f, ...) { va_list a; int r; va_start(a, f); r = vfprintf(stdout, f, a); va_end(a); return r; }
int fputs(const char *s, FILE *f) { if (f && f->fd) js_write(f->fd, s, (int)strlen(s)); return 0; }
int puts(const char *s) { fputs(s, stdout); js_write(1, "\n", 1); return 0; }
int fputc(int c, FILE *f) { char x = (char)c; if (f && f->fd) js_write(f->fd, &x, 1); return c; }
int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }
FILE *fopen(const char *p, const char *m) { (void)p; (void)m; return 0; }
int fclose(FILE *s) { (void)s; return 0; }
/* the audio the engine writes (x0x_host.c run_ms: 16-bit stereo to its WAV file): a ring the page plays */
static struct wl_file f_audio = {4};
#define WL_AQ 32768u                                     /* frames */
static int16_t wl_aring[2 * WL_AQ];
static uint32_t wl_aw;                                   /* frames written, ever */
FILE *wl_audio_file(void) { return &f_audio; }
__attribute__((export_name("wl_audio_buf"))) int16_t *wl_audio_buf(void) { return wl_aring; }
__attribute__((export_name("wl_audio_w"))) uint32_t wl_audio_w(void) { return wl_aw; }
size_t fwrite(const void *p, size_t sz, size_t n, FILE *s)
{
    if (s && s->fd == 4 && sz * n == 4u) {               /* one stereo frame */
        const int16_t *x = p;
        uint32_t i = wl_aw % WL_AQ;
        wl_aring[2 * i] = x[0];
        wl_aring[2 * i + 1] = x[1];
        wl_aw++;
    }
    return n;
}
size_t fread(void *p, size_t sz, size_t n, FILE *s) { (void)p; (void)sz; (void)n; (void)s; return 0; }
int fflush(FILE *s) { (void)s; return 0; }
int fgetc(FILE *f) { (void)f; return EOF; }
int getc(FILE *f) { return fgetc(f); }
char *fgets(char *b, int n, FILE *f) { (void)b; (void)n; (void)f; return 0; }
int fseek(FILE *f, long o, int w) { (void)f; (void)o; (void)w; return -1; }
long ftell(FILE *f) { (void)f; return -1; }
void rewind(FILE *f) { (void)f; }
int feof(FILE *f) { (void)f; return 1; }
int ferror(FILE *f) { (void)f; return 0; }
int sscanf(const char *s, const char *f, ...) { (void)s; (void)f; return 0; }
int remove(const char *p) { (void)p; return -1; }
void perror(const char *s) { fputs(s, stderr); }
/* ---- math: double precision, enough for the synth's tables and the screens ---- */
double fabs(double x) { return __builtin_fabs(x); }
float fabsf(float x) { return __builtin_fabsf(x); }
double floor(double x) { return __builtin_floor(x); }
float floorf(float x) { return __builtin_floorf(x); }
double ceil(double x) { return __builtin_ceil(x); }
float ceilf(float x) { return __builtin_ceilf(x); }
double trunc(double x) { return __builtin_trunc(x); }
float truncf(float x) { return __builtin_truncf(x); }
double rint(double x) { return __builtin_nearbyint(x); }
float rintf(float x) { return __builtin_nearbyintf(x); }
double nearbyint(double x) { return __builtin_nearbyint(x); }
float nearbyintf(float x) { return __builtin_nearbyintf(x); }
double round(double x) { return x < 0 ? -__builtin_floor(-x + 0.5) : __builtin_floor(x + 0.5); }
float roundf(float x) { return (float)round(x); }
long lrint(double x) { return (long)__builtin_nearbyint(x); }
long lrintf(float x) { return (long)__builtin_nearbyintf(x); }
long lround(double x) { return (long)round(x); }
long lroundf(float x) { return (long)round(x); }
double sqrt(double x) { return __builtin_sqrt(x); }
float sqrtf(float x) { return __builtin_sqrtf(x); }
double copysign(double x, double y) { return __builtin_copysign(x, y); }
float copysignf(float x, float y) { return __builtin_copysignf(x, y); }
double fmin(double x, double y) { return x < y ? x : y; }
float fminf(float x, float y) { return x < y ? x : y; }
double fmax(double x, double y) { return x > y ? x : y; }
float fmaxf(float x, float y) { return x > y ? x : y; }
double fma(double x, double y, double z) { return x * y + z; }
float fmaf(float x, float y, float z) { return (float)((double)x * y + z); }
double fmod(double x, double y) { return y == 0 ? 0 : x - __builtin_trunc(x / y) * y; }
float fmodf(float x, float y) { return (float)fmod(x, y); }
double ldexp(double x, int e)
{
    while (e > 1000) { x *= 0x1p1000; e -= 1000; }
    while (e < -1000) { x *= 0x1p-1000; e += 1000; }
    {
        union { double d; uint64_t u; } s;
        s.u = (uint64_t)(e + 1023) << 52;
        return x * s.d;
    }
}
float ldexpf(float x, int e) { return (float)ldexp(x, e); }
double frexp(double x, int *e)
{
    union { double d; uint64_t u; } v = {x};
    int ex = (int)((v.u >> 52) & 0x7FF);
    if (x == 0 || ex == 0x7FF) { *e = 0; return x; }
    if (!ex) { x *= 0x1p64; v.d = x; ex = (int)((v.u >> 52) & 0x7FF) - 64; }
    *e = ex - 1022;
    v.u = (v.u & ~(0x7FFull << 52)) | (0x3FEull << 52);
    return v.d;
}
float frexpf(float x, int *e) { return (float)frexp(x, e); }
double modf(double x, double *i) { *i = __builtin_trunc(x); return x - *i; }
float modff(float x, float *i) { double d; float r = (float)modf(x, &d); *i = (float)d; return r; }
double exp(double x)
{
    double k, r, s, t;
    int i, n;
    if (x != x) return x;
    if (x > 709.7) return __builtin_huge_val();
    if (x < -745.0) return 0;
    k = __builtin_nearbyint(x * 1.4426950408889634);
    r = x - k * 0.6931471805599453;
    s = 1; t = 1;
    for (i = 1; i < 18; i++) { t *= r / i; s += t; }
    n = (int)k;
    return ldexp(s, n);
}
float expf(float x) { return (float)exp(x); }
double expm1(double x) { return __builtin_fabs(x) < 1e-5 ? x + x * x / 2 : exp(x) - 1; }
float expm1f(float x) { return (float)expm1(x); }
double exp2(double x) { return exp(x * 0.6931471805599453); }
float exp2f(float x) { return (float)exp2(x); }
double log(double x)
{
    int e, i;
    double m, z, z2, s, t;
    if (x != x || x < 0) return __builtin_nan("");
    if (x == 0) return -__builtin_huge_val();
    if (__builtin_isinf(x)) return x;
    m = frexp(x, &e);                       /* x = m 2^e, m in [0.5, 1) */
    if (m < 0.70710678118654752) { m *= 2; e--; }
    z = (m - 1) / (m + 1);
    z2 = z * z; s = 0; t = z;
    for (i = 1; i < 40; i += 2) { s += t / i; t *= z2; }
    return 2 * s + e * 0.6931471805599453;
}
float logf(float x) { return (float)log(x); }
double log2(double x) { return log(x) * 1.4426950408889634; }
float log2f(float x) { return (float)log2(x); }
double log10(double x) { return log(x) * 0.43429448190325176; }
float log10f(float x) { return (float)log10(x); }
double log1p(double x) { return __builtin_fabs(x) < 1e-5 ? x - x * x / 2 : log(1 + x); }
float log1pf(float x) { return (float)log1p(x); }
double pow(double x, double y)
{
    double iy;
    if (y == 0) return 1;
    if (x == 0) return y > 0 ? 0 : __builtin_huge_val();
    if (x < 0) {
        iy = __builtin_trunc(y);
        if (iy != y) return __builtin_nan("");
        return ((long long)iy & 1) ? -exp(y * log(-x)) : exp(y * log(-x));
    }
    return exp(y * log(x));
}
float powf(float x, float y) { return (float)pow(x, y); }
double cbrt(double x) { return x < 0 ? -pow(-x, 1.0 / 3) : pow(x, 1.0 / 3); }
float cbrtf(float x) { return (float)cbrt(x); }
static double sin_k(double x) { double x2 = x * x; return x * (1 + x2 * (-1.0 / 6 + x2 * (1.0 / 120 + x2 * (-1.0 / 5040 + x2 * (1.0 / 362880 + x2 * (-1.0 / 39916800 + x2 / 6227020800.0)))))); }
static double cos_k(double x) { double x2 = x * x; return 1 + x2 * (-0.5 + x2 * (1.0 / 24 + x2 * (-1.0 / 720 + x2 * (1.0 / 40320 + x2 * (-1.0 / 3628800 + x2 / 479001600.0))))); }
double sin(double x)
{
    double k = __builtin_nearbyint(x * 0.6366197723675814), r = x - k * 1.5707963267948966;
    int q = (int)((long long)k & 3);
    return q == 0 ? sin_k(r) : q == 1 ? cos_k(r) : q == 2 ? -sin_k(r) : -cos_k(r);
}
double cos(double x)
{
    double k = __builtin_nearbyint(x * 0.6366197723675814), r = x - k * 1.5707963267948966;
    int q = (int)((long long)k & 3);
    return q == 0 ? cos_k(r) : q == 1 ? -sin_k(r) : q == 2 ? -cos_k(r) : sin_k(r);
}
float sinf(float x) { return (float)sin(x); }
float cosf(float x) { return (float)cos(x); }
double tan(double x) { return sin(x) / cos(x); }
float tanf(float x) { return (float)tan(x); }
double atan(double x)
{
    int inv = 0, neg = x < 0, i;
    double r = 0, t, x2, a;
    if (neg) x = -x;
    if (x > 1) { x = 1 / x; inv = 1; }
    a = x > 0.4142135623730950 ? 0.7853981633974483 : 0;     /* atan(x) = pi/4 + atan((x-1)/(x+1)) */
    if (a) x = (x - 1) / (x + 1);
    x2 = x * x; t = x;
    for (i = 1; i < 60; i += 2) { r += (((i >> 1) & 1) ? -t : t) / i; t *= x2; }
    r += a;
    if (inv) r = 1.5707963267948966 - r;
    return neg ? -r : r;
}
float atanf(float x) { return (float)atan(x); }
double atan2(double y, double x)
{
    if (x > 0) return atan(y / x);
    if (x < 0) return y >= 0 ? atan(y / x) + 3.141592653589793 : atan(y / x) - 3.141592653589793;
    return y > 0 ? 1.5707963267948966 : y < 0 ? -1.5707963267948966 : 0;
}
float atan2f(float y, float x) { return (float)atan2(y, x); }
double asin(double x) { return atan2(x, sqrt(1 - x * x)); }
float asinf(float x) { return (float)asin(x); }
double acos(double x) { return atan2(sqrt(1 - x * x), x); }
float acosf(float x) { return (float)acos(x); }
double sinh(double x) { double e = exp(x); return (e - 1 / e) / 2; }
float sinhf(float x) { return (float)sinh(x); }
double cosh(double x) { double e = exp(x); return (e + 1 / e) / 2; }
float coshf(float x) { return (float)cosh(x); }
double tanh(double x)
{
    double e;
    if (x > 20) return 1;
    if (x < -20) return -1;
    e = exp(2 * x);
    return (e - 1) / (e + 1);
}
float tanhf(float x) { return (float)tanh(x); }
double hypot(double x, double y) { return sqrt(x * x + y * y); }
float hypotf(float x, float y) { return (float)hypot(x, y); }
