PROG = snappy.dll
DEF_FILE = ../../Compress/Codec.def
CFLAGS = $(CFLAGS)

7ZIP_COMMON_OBJS = \
  $O\StreamUtils.obj \

WIN_OBJS = \
  $O\System.obj \

COMPRESS_OBJS = \
  $O\CodecExports.obj \
  $O\DllExportsCompress.obj \

C_OBJS = \
  $O\Alloc.obj \
  $O\Threads.obj \

COMPRESS_OBJS = $(COMPRESS_OBJS) \
  $O\SnappyDecoder.obj \
  $O\SnappyEncoder.obj \
  $O\SnappyRegister.obj \

SNAPPY_OBJS = \
  $O\snappy.obj \
  $O\snappy-c.obj \
  $O\snappy-sinksource.obj \
  $O\snappy-stubs-internal.obj \

ZSTDMT_OBJS = \
  $O\snappy-mt_common.obj \
  $O\snappy-mt_compress.obj \
  $O\snappy-mt_decompress.obj \
  $O\zstd-mt_threading.obj \

!include "../../7zip.mak"
