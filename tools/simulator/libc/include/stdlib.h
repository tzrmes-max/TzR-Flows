#ifndef WL_STDLIB_H
#define WL_STDLIB_H
#include <stddef.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 2147483647
void *malloc(size_t n);
void *calloc(size_t n, size_t s);
void *realloc(void *p, size_t n);
void free(void *p);
int atoi(const char *s);
long atol(const char *s);
long strtol(const char *s, char **e, int b);
unsigned long strtoul(const char *s, char **e, int b);
long long strtoll(const char *s, char **e, int b);
unsigned long long strtoull(const char *s, char **e, int b);
double strtod(const char *s, char **e);
double atof(const char *s);
float strtof(const char *s, char **e);
int abs(int x);
long labs(long x);
long long llabs(long long x);
_Noreturn void exit(int c);
_Noreturn void abort(void);
char *getenv(const char *n);
int system(const char *c);
int rand(void);
void srand(unsigned s);
void qsort(void *b, size_t n, size_t s, int (*c)(const void *, const void *));
#endif
