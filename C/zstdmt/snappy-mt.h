/**
 * Snappy multithreading wrapper for 7-Zip ZS
 *
 * (C) 2026 yjdyamv
 *
 * This file is part of 7-Zip ZS and is licensed under the GNU LGPL.
 * See COPYING in the repository root.
 */

/* ***************************************
 * Defines
 ****************************************/

#ifndef SNAPPYMT_H
#define SNAPPYMT_H

#if defined (__cplusplus)
extern "C" {
#endif

#include <stddef.h>   /* size_t */
#include <stdint.h>   /* uint32_t */

/* current maximum the library will accept */
#define SNAPPYMT_THREAD_MAX 128
#define SNAPPYMT_LEVEL_MIN    1
#define SNAPPYMT_LEVEL_MAX    2

/* the Snappy framed format requires chunks of at most 64 KiB */
#define SNAPPYMT_BLOCK_SIZE 65536

/* **************************************
 * Error Handling
 ****************************************/

extern size_t snappy_mt_errcode;

typedef enum {
  SNAPPYMT_error_no_error,
  SNAPPYMT_error_memory_allocation,
  SNAPPYMT_error_read_fail,
  SNAPPYMT_error_write_fail,
  SNAPPYMT_error_data_error,
  SNAPPYMT_error_end_of_data,
  SNAPPYMT_error_frame_compress,
  SNAPPYMT_error_frame_decompress,
  SNAPPYMT_error_compressionParameter_unsupported,
  SNAPPYMT_error_compression_library,
  SNAPPYMT_error_canceled,
  SNAPPYMT_error_maxCode
} SNAPPYMT_ErrorCode;

#ifdef ERROR
#  undef ERROR   /* reported already defined on VS 2015 (Rich Geldreich) */
#endif
#define PREFIX(name) SNAPPYMT_error_##name
#define ERROR(name)  ((size_t)-PREFIX(name))
extern unsigned SNAPPYMT_isError(size_t code);
extern const char* SNAPPYMT_getErrorString(size_t code);

/* **************************************
 * Structures
 ****************************************/

typedef struct {
	void *buf;		/* ptr to data */
	size_t size;		/* current filled in buf */
	size_t allocated;	/* length of buf */
} SNAPPYMT_Buffer;

/**
 * reading and writing functions
 * - just write some wrapper on your own
 * - the function should return -1 on error and zero on success
 * - the read or written bytes will go to in->size or out->size
 */
typedef int (fn_read) (void *args, SNAPPYMT_Buffer * in);
typedef int (fn_write) (void *args, SNAPPYMT_Buffer * out);

typedef struct {
	fn_read *fn_read;
	void *arg_read;
	fn_write *fn_write;
	void *arg_write;
} SNAPPYMT_RdWr_t;

/* internal helpers shared by the compression and decompression workers */
extern uint32_t SNAPPYMT_crc32c(const void *data, size_t len);
extern uint32_t SNAPPYMT_maskCrc(uint32_t crc);

/* **************************************
 * Compression
 ****************************************/

typedef struct SNAPPYMT_CCtx_s SNAPPYMT_CCtx;

/**
 * 1) allocate new cctx
 * - return cctx or zero on error
 *
 * @level     - SNAPPYMT_LEVEL_MIN .. SNAPPYMT_LEVEL_MAX
 * @threads   - 1 .. SNAPPYMT_THREAD_MAX
 * @inputsize - chunk size, zero or a value above SNAPPYMT_BLOCK_SIZE
 *              selects the mandatory 64 KiB framing chunk size
 */
SNAPPYMT_CCtx *SNAPPYMT_createCCtx(int threads, int level, int inputsize);

/**
 * 2) threaded compression
 * - errorcheck via SNAPPYMT_isError()
 */
size_t SNAPPYMT_compressCCtx(SNAPPYMT_CCtx * ctx, SNAPPYMT_RdWr_t * rdwr);

/**
 * 3) get some statistic
 */
size_t SNAPPYMT_GetFramesCCtx(SNAPPYMT_CCtx * ctx);
size_t SNAPPYMT_GetInsizeCCtx(SNAPPYMT_CCtx * ctx);
size_t SNAPPYMT_GetOutsizeCCtx(SNAPPYMT_CCtx * ctx);

/**
 * 4) free cctx
 */
void SNAPPYMT_freeCCtx(SNAPPYMT_CCtx * ctx);

/* **************************************
 * Decompression
 ****************************************/

typedef struct SNAPPYMT_DCtx_s SNAPPYMT_DCtx;

/**
 * 1) allocate new dctx
 * - return dctx or zero on error
 *
 * @threads   - 1 .. SNAPPYMT_THREAD_MAX
 * @inputsize - optional read buffer hint (unused for framing chunk size)
 */
SNAPPYMT_DCtx *SNAPPYMT_createDCtx(int threads, int inputsize);

/**
 * 2) threaded decompression
 * - errorcheck via SNAPPYMT_isError()
 */
size_t SNAPPYMT_decompressDCtx(SNAPPYMT_DCtx * ctx, SNAPPYMT_RdWr_t * rdwr);

/**
 * 3) get some statistic
 */
size_t SNAPPYMT_GetFramesDCtx(SNAPPYMT_DCtx * ctx);
size_t SNAPPYMT_GetInsizeDCtx(SNAPPYMT_DCtx * ctx);
size_t SNAPPYMT_GetOutsizeDCtx(SNAPPYMT_DCtx * ctx);

/**
 * 4) free dctx
 */
void SNAPPYMT_freeDCtx(SNAPPYMT_DCtx * ctx);

#if defined (__cplusplus)
}
#endif
#endif				/* SNAPPYMT_H */
