/* qr.h */
#pragma once
#define QR_VERSION_MAX 10
#define QR_TEXT_MAX (57 * 57 + 1)
int qr_make(const char *text, char *out, unsigned cap);      /* its width, and out: '1' dark, '0' light, row by row; 0: too long. One thread at a time */
