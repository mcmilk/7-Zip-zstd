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
 * A reader parses the framing chunks under the read mutex and hands
 * independent data chunks to the workers. Each worker decodes its chunk and
 * verifies the CRC-32C; output is written in stream order.
 */

/* worker for decompression */
typedef struct {
	SNAPPYMT_DCtx *ctx;
	pthread_t pthread;
	SNAPPYMT_Buffer in;
} cwork_t;

struct writelist;
struct writelist {
	size_t frame;
	SNAPPYMT_Buffer out;
	struct list_head node;
};

struct SNAPPYMT_DCtx_s {

	/* threads: 1..SNAPPYMT_THREAD_MAX */
	int threads;

	/* read buffer hint */
	size_t inputsize;

	/* statistic */
	size_t insize;
	size_t outsize;
	size_t curframe;
	size_t frames;

	/* stream identifier seen flag (protected by read_mutex) */
	int stream_id_seen;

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
 * Decompression
 ****************************************/

SNAPPYMT_DCtx *SNAPPYMT_createDCtx(int threads, int inputsize)
{
	SNAPPYMT_DCtx *ctx;
	int t;

	/* check threads value */
	if (threads < 1 || threads > SNAPPYMT_THREAD_MAX)
		return 0;

	/* allocate ctx */
	ctx = (SNAPPYMT_DCtx *) malloc(sizeof(SNAPPYMT_DCtx));
	if (!ctx)
		return 0;

	ctx->threads = threads;
	ctx->insize = 0;
	ctx->outsize = 0;
	ctx->frames = 0;
	ctx->curframe = 0;
	ctx->stream_id_seen = 0;

	if (inputsize > 0)
		ctx->inputsize = (size_t) inputsize;
	else
		ctx->inputsize = (size_t) SNAPPYMT_BLOCK_SIZE;

	pthread_mutex_init(&ctx->read_mutex, NULL);
	pthread_mutex_init(&ctx->write_mutex, NULL);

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
		w->in.buf = 0;
		w->in.size = 0;
		w->in.allocated = 0;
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
 * pt_write - queue for decompressed output
 */
static size_t pt_write(SNAPPYMT_DCtx * ctx, struct writelist *wl)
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

/**
 * read_skip - read and discard len bytes (read_mutex must be held)
 */
static size_t read_skip(SNAPPYMT_DCtx * ctx, size_t len)
{
	unsigned char buf[1024];

	while (len != 0) {
		SNAPPYMT_Buffer b;
		size_t n = len < sizeof(buf) ? len : sizeof(buf);
		int rv;

		b.buf = buf;
		b.size = n;
		b.allocated = n;
		rv = ctx->fn_read(ctx->arg_read, &b);
		if (rv != 0)
			return mt_error(rv);
		if (b.size != n)
			return ERROR(end_of_data);
		ctx->insize += n;
		len -= n;
	}
	return 0;
}

/**
 * pt_read - read next data chunk from the Snappy framed stream
 * - sets *is_eof on a clean end of stream
 */
static size_t pt_read(SNAPPYMT_DCtx * ctx, SNAPPYMT_Buffer * in,
		      size_t * frame, unsigned *chunk_type, int *is_eof)
{
	unsigned char hdr[4];
	unsigned char sid[6];
	static const unsigned char stream_id[6] =
	    { 's', 'N', 'a', 'P', 'p', 'Y' };
	size_t result;
	int rv;

	*is_eof = 0;
	pthread_mutex_lock(&ctx->read_mutex);

	for (;;) {
		SNAPPYMT_Buffer b;
		unsigned type;
		size_t len;

		/* read 4-byte chunk header */
		b.buf = hdr;
		b.size = 4;
		b.allocated = 4;
		rv = ctx->fn_read(ctx->arg_read, &b);
		if (rv != 0) {
			result = mt_error(rv);
			goto error;
		}
		if (b.size == 0) {
			if (!ctx->stream_id_seen) {
				result = ERROR(data_error);
				goto error;
			}
			*is_eof = 1;
			pthread_mutex_unlock(&ctx->read_mutex);
			return 0;
		}
		if (b.size != 4) {
			result = ERROR(end_of_data);
			goto error;
		}
		ctx->insize += 4;

		type = hdr[0];
		len = MEM_readLE24(hdr + 1);

		/* stream identifier */
		if (type == 0xFF) {
			if (len != 6) {
				result = ERROR(data_error);
				goto error;
			}
			b.buf = sid;
			b.size = 6;
			b.allocated = 6;
			rv = ctx->fn_read(ctx->arg_read, &b);
			if (rv != 0) {
				result = mt_error(rv);
				goto error;
			}
			if (b.size != 6) {
				result = ERROR(end_of_data);
				goto error;
			}
			ctx->insize += 6;
			if (memcmp(sid, stream_id, 6) != 0) {
				result = ERROR(data_error);
				goto error;
			}
			ctx->stream_id_seen = 1;
			continue;
		}

		/* the stream identifier must be the first chunk */
		if (!ctx->stream_id_seen) {
			result = ERROR(data_error);
			goto error;
		}

		/* padding and reserved skippable chunks */
		if (type == 0xFE || (type >= 0x80 && type <= 0xFD)) {
			result = read_skip(ctx, len);
			if (SNAPPYMT_isError(result))
				goto error;
			continue;
		}

		/* reserved unskippable chunks */
		if (type >= 0x02 && type <= 0x7F) {
			result = ERROR(data_error);
			goto error;
		}

		/* data chunk: compressed (0x00) or uncompressed (0x01) */
		if (type == 0x00 || type == 0x01) {
			if (len < 4) {
				result = ERROR(data_error);
				goto error;
			}
			if (type == 0x01 && len > 65536U + 4U) {
				result = ERROR(data_error);
				goto error;
			}
			if (in->allocated < len) {
				void *nb;
				if (in->buf)
					nb = realloc(in->buf, len);
				else
					nb = malloc(len);
				if (!nb) {
					result = ERROR(memory_allocation);
					goto error;
				}
				in->buf = nb;
				in->allocated = len;
			}
			b.buf = in->buf;
			b.size = len;
			b.allocated = len;
			rv = ctx->fn_read(ctx->arg_read, &b);
			if (rv != 0) {
				result = mt_error(rv);
				goto error;
			}
			if (b.size != len) {
				result = b.size < len ?
				    ERROR(end_of_data) : ERROR(data_error);
				goto error;
			}
			ctx->insize += len;
			in->size = len;
			*chunk_type = type;
			*frame = ctx->frames++;
			pthread_mutex_unlock(&ctx->read_mutex);
			return 0;
		}

		result = ERROR(data_error);
		goto error;
	}

 error:
	pthread_mutex_unlock(&ctx->read_mutex);
	return result;
}

static void *pt_decompress(void *arg)
{
	cwork_t *w = (cwork_t *) arg;
	SNAPPYMT_DCtx *ctx = w->ctx;
	SNAPPYMT_Buffer *in = &w->in;
	size_t result;

	for (;;) {
		struct list_head *entry;
		struct writelist *wl;
		SNAPPYMT_Buffer *out;
		size_t frame;
		unsigned chunk_type;
		int is_eof;
		const unsigned char *chunk;
		const unsigned char *payload;
		size_t payload_len;
		U32 expected_crc;
		size_t need;
		size_t alloc_size;

		result = pt_read(ctx, in, &frame, &chunk_type, &is_eof);
		if (SNAPPYMT_isError(result)) {
			free(in->buf);
			in->buf = 0;
			return (void *)result;
		}
		if (is_eof) {
			free(in->buf);
			in->buf = 0;
			return 0;
		}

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
				free(in->buf);
				in->buf = 0;
				return (void *)ERROR(memory_allocation);
			}
			wl->out.buf = 0;
			wl->out.size = 0;
			wl->out.allocated = 0;
			list_add(&wl->node, &ctx->writelist_busy);
		}
		pthread_mutex_unlock(&ctx->write_mutex);
		wl->frame = frame;
		out = &wl->out;

		chunk = (const unsigned char *)in->buf;
		expected_crc = MEM_readLE32(chunk);
		payload = chunk + 4;
		payload_len = in->size - 4;

		if (chunk_type == 0x00) {
			size_t ulen = 0;
			if (snappy_uncompressed_length((const char *)payload,
						       payload_len,
						       &ulen) != SNAPPY_OK ||
			    ulen > 65536U) {
				result = ERROR(data_error);
				goto error_lock;
			}
			need = ulen;
			alloc_size = need ? need : 1;
			if (out->allocated < alloc_size) {
				void *nb;
				if (out->buf)
					nb = realloc(out->buf, alloc_size);
				else
					nb = malloc(alloc_size);
				if (!nb) {
					result = ERROR(memory_allocation);
					goto error_lock;
				}
				out->buf = nb;
				out->allocated = alloc_size;
			}
			if (snappy_uncompress((const char *)payload,
					      payload_len, (char *)out->buf,
					      &ulen) != SNAPPY_OK) {
				result = ERROR(data_error);
				goto error_lock;
			}
			out->size = ulen;
		} else {
			if (payload_len > 65536U) {
				result = ERROR(data_error);
				goto error_lock;
			}
			need = payload_len;
			alloc_size = need ? need : 1;
			if (out->allocated < alloc_size) {
				void *nb;
				if (out->buf)
					nb = realloc(out->buf, alloc_size);
				else
					nb = malloc(alloc_size);
				if (!nb) {
					result = ERROR(memory_allocation);
					goto error_lock;
				}
				out->buf = nb;
				out->allocated = alloc_size;
			}
			if (need)
				memcpy(out->buf, payload, need);
			out->size = need;
		}

		if (SNAPPYMT_maskCrc(SNAPPYMT_crc32c(out->buf, out->size)) !=
		    expected_crc) {
			result = ERROR(data_error);
			goto error_lock;
		}

		/* write result */
		pthread_mutex_lock(&ctx->write_mutex);
		result = pt_write(ctx, wl);
		pthread_mutex_unlock(&ctx->write_mutex);
		if (SNAPPYMT_isError(result)) {
			free(in->buf);
			in->buf = 0;
			return (void *)result;
		}
		continue;

 error_lock:
		pthread_mutex_lock(&ctx->write_mutex);
		list_move(&wl->node, &ctx->writelist_free);
		pthread_mutex_unlock(&ctx->write_mutex);
		free(in->buf);
		in->buf = 0;
		return (void *)result;
	}
}

size_t SNAPPYMT_decompressDCtx(SNAPPYMT_DCtx * ctx, SNAPPYMT_RdWr_t * rdwr)
{
	int t;
	void *retval_of_thread = 0;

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
	ctx->stream_id_seen = 0;

	/* single threaded */
	if (ctx->threads == 1) {
		void *p = pt_decompress(&ctx->cwork[0]);
		if (p)
			retval_of_thread = p;
	} else {
		/* multi threaded */
		for (t = 0; t < ctx->threads; t++) {
			cwork_t *wt = &ctx->cwork[t];
			pthread_create(&wt->pthread, NULL, pt_decompress, wt);
		}

		/* wait for all workers */
		for (t = 0; t < ctx->threads; t++) {
			cwork_t *wt = &ctx->cwork[t];
			void *p = 0;
			pthread_join(wt->pthread, &p);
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
	/* clean up the buffers */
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

/* returns current compressed data size */
size_t SNAPPYMT_GetInsizeDCtx(SNAPPYMT_DCtx * ctx)
{
	if (!ctx)
		return 0;

	return ctx->insize;
}

/* returns the current uncompressed data size */
size_t SNAPPYMT_GetOutsizeDCtx(SNAPPYMT_DCtx * ctx)
{
	if (!ctx)
		return 0;

	return ctx->outsize;
}

/* returns the current decompressed frames */
size_t SNAPPYMT_GetFramesDCtx(SNAPPYMT_DCtx * ctx)
{
	if (!ctx)
		return 0;

	return ctx->curframe;
}

void SNAPPYMT_freeDCtx(SNAPPYMT_DCtx * ctx)
{
	int t;

	if (!ctx)
		return;

	for (t = 0; t < ctx->threads; t++) {
		cwork_t *w = &ctx->cwork[t];
		free(w->in.buf);
	}

	pthread_mutex_destroy(&ctx->read_mutex);
	pthread_mutex_destroy(&ctx->write_mutex);
	free(ctx->cwork);
	free(ctx);
}
