/**
 * Snappy multithreading wrapper for 7-Zip ZS
 *
 * (C) 2026 yjdyamv
 *
 * This file is part of 7-Zip ZS and is licensed under the GNU LGPL.
 * See COPYING in the repository root.
 */

#include <stdlib.h>
#include <string.h>

#include "../snappy/snappy-c.h"

#include "memmt.h"
#include "threading.h"
#include "list.h"
#include "snappy-mt.h"

/**
 * multi threaded snappy - multiple workers version
 *
 * Snappy's framing format consists of independent chunks of at most 64 KiB.
 * Each worker reads one chunk, compresses it independently and queues the
 * framed chunk for ordered output. The result is a normal (fully compatible)
 * Snappy framed stream.
 */

/* worker for compression */
typedef struct {
	SNAPPYMT_CCtx *ctx;
	pthread_t pthread;
} cwork_t;

struct writelist;
struct writelist {
	size_t frame;
	SNAPPYMT_Buffer out;
	struct list_head node;
};

struct SNAPPYMT_CCtx_s {

	/* level: SNAPPYMT_LEVEL_MIN..SNAPPYMT_LEVEL_MAX */
	int level;

	/* threads: 1..SNAPPYMT_THREAD_MAX */
	int threads;

	/* chunk size used for reading input (at most SNAPPYMT_BLOCK_SIZE) */
	size_t inputsize;

	/* statistic */
	size_t insize;
	size_t outsize;
	size_t curframe;
	size_t frames;

	/* threading */
	cwork_t *cwork;

	/* reading input */
	pthread_mutex_t read_mutex;
	fn_read *fn_read;
	void *arg_read;

	/* writing output */
	pthread_mutex_t write_mutex;
	fn_write *fn_write;
	void *arg_write;

	/* lists for writing queue */
	struct list_head writelist_free;
	struct list_head writelist_busy;
	struct list_head writelist_done;
};

/* **************************************
 * Compression
 ****************************************/

SNAPPYMT_CCtx *SNAPPYMT_createCCtx(int threads, int level, int inputsize)
{
	SNAPPYMT_CCtx *ctx;
	int t;

	/* check threads value */
	if (threads < 1 || threads > SNAPPYMT_THREAD_MAX)
		return 0;

	/* check level */
	if (level < SNAPPYMT_LEVEL_MIN || level > SNAPPYMT_LEVEL_MAX)
		return 0;

	/* allocate ctx */
	ctx = (SNAPPYMT_CCtx *) malloc(sizeof(SNAPPYMT_CCtx));
	if (!ctx)
		return 0;

	/* chunks are bounded by the Snappy framing format */
	if (inputsize > 0 && inputsize < SNAPPYMT_BLOCK_SIZE)
		ctx->inputsize = (size_t) inputsize;
	else
		ctx->inputsize = (size_t) SNAPPYMT_BLOCK_SIZE;

	ctx->level = level;
	ctx->threads = threads;
	ctx->insize = 0;
	ctx->outsize = 0;
	ctx->frames = 0;
	ctx->curframe = 0;

	pthread_mutex_init(&ctx->read_mutex, NULL);
	pthread_mutex_init(&ctx->write_mutex, NULL);

	/* free -> busy -> done -> free -> ... */
	INIT_LIST_HEAD(&ctx->writelist_free);
	INIT_LIST_HEAD(&ctx->writelist_busy);
	INIT_LIST_HEAD(&ctx->writelist_done);

	ctx->cwork = (cwork_t *) malloc(sizeof(cwork_t) * threads);
	if (!ctx->cwork) {
		pthread_mutex_destroy(&ctx->read_mutex);
		pthread_mutex_destroy(&ctx->write_mutex);
		free(ctx);
		return 0;
	}

	for (t = 0; t < threads; t++) {
		cwork_t *w = &ctx->cwork[t];
		w->ctx = ctx;
	}

	return ctx;
}

/**
 * mt_error - return mt lib specific error code
 */
static size_t mt_error(int rv)
{
	switch (rv) {
	case -1:
		return ERROR(read_fail);
	case -2:
		return ERROR(canceled);
	case -3:
		return ERROR(memory_allocation);
	}

	return ERROR(read_fail);
}

/**
 * pt_write - queue for compressed output
 */
static size_t pt_write(SNAPPYMT_CCtx * ctx, struct writelist *wl)
{
	struct list_head *entry;

	/* move the entry to the done list */
	list_move(&wl->node, &ctx->writelist_done);

	/* the entry isn't the currently needed, return... */
	if (wl->frame != ctx->curframe)
		return 0;

 again:
	/* check, what can be written ... */
	list_for_each(entry, &ctx->writelist_done) {
		wl = list_entry(entry, struct writelist, node);
		if (wl->frame == ctx->curframe) {
			int rv = ctx->fn_write(ctx->arg_write, &wl->out);
			if (rv != 0)
				return mt_error(rv);
			ctx->outsize += wl->out.size;
			ctx->curframe++;
			list_move(entry, &ctx->writelist_free);
			goto again;
		}
	}

	return 0;
}

static void *pt_compress(void *arg)
{
	cwork_t *w = (cwork_t *) arg;
	SNAPPYMT_CCtx *ctx = w->ctx;
	SNAPPYMT_Buffer in;
	size_t result;
	int rv;

	in.allocated = ctx->inputsize;
	in.size = 0;
	in.buf = malloc(in.allocated);
	if (!in.buf)
		return (void *)ERROR(memory_allocation);

	for (;;) {
		struct list_head *entry;
		struct writelist *wl;
		size_t frame;
		size_t maxraw;
		size_t needed;
		size_t clen;
		snappy_status st;
		unsigned char *outbuf;
		U32 crc;

		/* read new input */
		pthread_mutex_lock(&ctx->read_mutex);
		in.size = ctx->inputsize;
		rv = ctx->fn_read(ctx->arg_read, &in);
		if (rv != 0) {
			pthread_mutex_unlock(&ctx->read_mutex);
			free(in.buf);
			return (void *)mt_error(rv);
		}

		/* eof */
		if (in.size == 0) {
			pthread_mutex_unlock(&ctx->read_mutex);
			free(in.buf);
			return 0;
		}
		ctx->insize += in.size;
		frame = ctx->frames++;
		pthread_mutex_unlock(&ctx->read_mutex);

		/* allocate space for new output */
		pthread_mutex_lock(&ctx->write_mutex);
		if (!list_empty(&ctx->writelist_free)) {
			entry = list_first(&ctx->writelist_free);
			wl = list_entry(entry, struct writelist, node);
			list_move(entry, &ctx->writelist_busy);
		} else {
			wl = (struct writelist *)
			    malloc(sizeof(struct writelist));
			if (!wl) {
				pthread_mutex_unlock(&ctx->write_mutex);
				free(in.buf);
				return (void *)ERROR(memory_allocation);
			}
			wl->out.buf = 0;
			wl->out.size = 0;
			wl->out.allocated = 0;
			list_add(&wl->node, &ctx->writelist_busy);
		}
		pthread_mutex_unlock(&ctx->write_mutex);
		wl->frame = frame;

		maxraw = snappy_max_compressed_length(in.size);
		needed = maxraw > in.size ? maxraw : in.size;
		needed += 8;	/* 4 bytes chunk header + 4 bytes CRC */
		if (wl->out.allocated < needed) {
			void *nb;
			if (wl->out.buf)
				nb = realloc(wl->out.buf, needed);
			else
				nb = malloc(needed);
			if (!nb) {
				pthread_mutex_lock(&ctx->write_mutex);
				list_move(&wl->node, &ctx->writelist_free);
				pthread_mutex_unlock(&ctx->write_mutex);
				free(in.buf);
				return (void *)ERROR(memory_allocation);
			}
			wl->out.buf = nb;
			wl->out.allocated = needed;
		}
		outbuf = (unsigned char *)wl->out.buf;
		crc = SNAPPYMT_maskCrc(SNAPPYMT_crc32c(in.buf, in.size));
		clen = maxraw;
		st = snappy_compress_with_level((const char *)in.buf,
						in.size, ctx->level,
						(char *)outbuf + 8, &clen);
		if (st != SNAPPY_OK) {
			snappy_mt_errcode = (size_t) st;
			pthread_mutex_lock(&ctx->write_mutex);
			list_move(&wl->node, &ctx->writelist_free);
			pthread_mutex_unlock(&ctx->write_mutex);
			free(in.buf);
			return (void *)ERROR(compression_library);
		}

		/* use compressed chunk only if it saves space */
		if (clen >= in.size) {
			outbuf[0] = 0x01;	/* uncompressed data chunk */
			memcpy(outbuf + 8, in.buf, in.size);
			MEM_writeLE24(outbuf + 1, (U32) (4 + in.size));
			wl->out.size = 8 + in.size;
		} else {
			outbuf[0] = 0x00;	/* compressed data chunk */
			MEM_writeLE24(outbuf + 1, (U32) (4 + clen));
			wl->out.size = 8 + clen;
		}
		MEM_writeLE32(outbuf + 4, crc);

		/* write result */
		pthread_mutex_lock(&ctx->write_mutex);
		result = pt_write(ctx, wl);
		pthread_mutex_unlock(&ctx->write_mutex);
		if (SNAPPYMT_isError(result)) {
			free(in.buf);
			return (void *)result;
		}
	}
}

size_t SNAPPYMT_compressCCtx(SNAPPYMT_CCtx * ctx, SNAPPYMT_RdWr_t * rdwr)
{
	int t;
	void *retval_of_thread = 0;
	unsigned char stream_id[10];
	SNAPPYMT_Buffer hdr;
	int rv;

	if (!ctx)
		return ERROR(compressionParameter_unsupported);

	/* init reading and writing functions */
	ctx->fn_read = rdwr->fn_read;
	ctx->fn_write = rdwr->fn_write;
	ctx->arg_read = rdwr->arg_read;
	ctx->arg_write = rdwr->arg_write;

	/* reset statistics for possible context reuse */
	ctx->insize = 0;
	ctx->outsize = 0;
	ctx->frames = 0;
	ctx->curframe = 0;

	/* every Snappy framed stream starts with the stream identifier */
	stream_id[0] = 0xFF;
	stream_id[1] = 0x06;
	stream_id[2] = 0x00;
	stream_id[3] = 0x00;
	stream_id[4] = 's';
	stream_id[5] = 'N';
	stream_id[6] = 'a';
	stream_id[7] = 'P';
	stream_id[8] = 'p';
	stream_id[9] = 'Y';
	hdr.buf = stream_id;
	hdr.size = sizeof(stream_id);
	hdr.allocated = sizeof(stream_id);
	rv = ctx->fn_write(ctx->arg_write, &hdr);
	if (rv != 0)
		return mt_error(rv);
	ctx->outsize += sizeof(stream_id);

	/* start all workers */
	if (ctx->threads == 1) {
		/* single worker: run it inline instead of spawning a thread */
		void *p = pt_compress(&ctx->cwork[0]);
		if (p)
			retval_of_thread = p;
	} else {
		for (t = 0; t < ctx->threads; t++) {
			cwork_t *w = &ctx->cwork[t];
			pthread_create(&w->pthread, NULL, pt_compress, w);
		}

		/* wait for all workers */
		for (t = 0; t < ctx->threads; t++) {
			cwork_t *w = &ctx->cwork[t];
			void *p = 0;
			pthread_join(w->pthread, &p);
			if (p)
				retval_of_thread = p;
		}
	}

	/* move remaining done/busy entries to free list */
	while (!list_empty(&ctx->writelist_done)) {
		struct list_head *entry = list_first(&ctx->writelist_done);
		list_move(entry, &ctx->writelist_free);
	}
	while (!list_empty(&ctx->writelist_busy)) {
		struct list_head *entry = list_first(&ctx->writelist_busy);
		list_move(entry, &ctx->writelist_free);
	}
	/* clean up lists */
	while (!list_empty(&ctx->writelist_free)) {
		struct writelist *wl;
		struct list_head *entry;
		entry = list_first(&ctx->writelist_free);
		wl = list_entry(entry, struct writelist, node);
		free(wl->out.buf);
		list_del(&wl->node);
		free(wl);
	}

	return (size_t) retval_of_thread;
}

/* returns current uncompressed data size */
size_t SNAPPYMT_GetInsizeCCtx(SNAPPYMT_CCtx * ctx)
{
	if (!ctx)
		return 0;

	return ctx->insize;
}

/* returns the current compressed data size */
size_t SNAPPYMT_GetOutsizeCCtx(SNAPPYMT_CCtx * ctx)
{
	if (!ctx)
		return 0;

	return ctx->outsize;
}

/* returns the current compressed frames */
size_t SNAPPYMT_GetFramesCCtx(SNAPPYMT_CCtx * ctx)
{
	if (!ctx)
		return 0;

	return ctx->curframe;
}

void SNAPPYMT_freeCCtx(SNAPPYMT_CCtx * ctx)
{
	if (!ctx)
		return;

	pthread_mutex_destroy(&ctx->read_mutex);
	pthread_mutex_destroy(&ctx->write_mutex);
	free(ctx->cwork);
	free(ctx);
}
