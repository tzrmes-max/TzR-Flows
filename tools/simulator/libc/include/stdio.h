#ifndef WL_STDIO_H
#define WL_STDIO_H
#include <stddef.h>
#include <stdarg.h>
typedef struct wl_file FILE;
extern FILE *stdin, *stdout, *stderr;
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define BUFSIZ 1024
int printf(const char *f, ...);
int fprintf(FILE *s, const char *f, ...);
int sprintf(char *b, const char *f, ...);
int snprintf(char *b, size_t n, const char *f, ...);
int vsnprintf(char *b, size_t n, const char *f, va_list ap);
int vfprintf(FILE *s, const char *f, va_list ap);
int vprintf(const char *f, va_list ap);
FILE *fopen(const char *p, const char *m);
int fclose(FILE *s);
size_t fwrite(const void *p, size_t sz, size_t n, FILE *s);
size_t fread(void *p, size_t sz, size_t n, FILE *s);
int fflush(FILE *s);
int fputs(const char *s, FILE *f);
int fputc(int c, FILE *f);
int putc(int c, FILE *f);
int putchar(int c);
int puts(const char *s);
int fgetc(FILE *f);
int getc(FILE *f);
char *fgets(char *b, int n, FILE *f);
int fseek(FILE *f, long o, int w);
long ftell(FILE *f);
void rewind(FILE *f);
int feof(FILE *f);
int ferror(FILE *f);
int sscanf(const char *s, const char *f, ...);
int remove(const char *p);
void perror(const char *s);
#endif
