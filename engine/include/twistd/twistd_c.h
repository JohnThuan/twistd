/* Plain C ABI so Python (ctypes) or any other language can call the engine
 * without a compiled binding layer. */
#ifndef TWISTD_C_H
#define TWISTD_C_H

#ifdef _WIN32
#define TWISTD_API __declspec(dllexport)
#else
#define TWISTD_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Error codes (negative return values). */
#define TWISTD_ERR_MALFORMED -1  /* bad length/characters/centers */
#define TWISTD_ERR_UNSOLVABLE -2 /* twisted corner, flipped edge, parity, ... */
#define TWISTD_ERR_NOT_FOUND -3  /* no solution within the limits */
#define TWISTD_ERR_BUFFER -4     /* output buffer too small */

/* Build tables (~tens of ms). Safe to call many times / from many threads.
 * Returns table memory in bytes; build time is written to *build_ms if non-null. */
TWISTD_API long long twistd_init(double* build_ms);

/* Solve a 54-char facelet string. Writes the space-separated solution into out.
 * Returns the move count (>= 0) or a TWISTD_ERR_* code. nodes may be null.
 * err_msg (may be null) receives a short reason for UNSOLVABLE/MALFORMED. */
TWISTD_API int twistd_solve(const char* facelets, int max_length, double timeout_ms,
                            char* out, int out_len, unsigned long long* nodes,
                            char* err_msg, int err_len);

/* Apply a move sequence to a facelet string (out needs 55 bytes). Returns 0 or error. */
TWISTD_API int twistd_apply(const char* facelets, const char* moves, char* out);

TWISTD_API const char* twistd_version(void);

#ifdef __cplusplus
}
#endif
#endif
