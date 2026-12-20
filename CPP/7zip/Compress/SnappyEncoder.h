// (C) 2026 yjdyamv

#include "../../../C/Alloc.h"
#include "../../../C/Threads.h"
#include "../../../C/snappy/snappy.h"
#include "../../../C/zstdmt/snappy-mt.h"

#include "../../Common/Common.h"
#include "../../Common/MyCom.h"
#include "../ICoder.h"
#include "../Common/StreamUtils.h"

#ifndef Z7_EXTRACT_ONLY
namespace NCompress {
namespace NSNAPPY {

struct CProps
{
  CProps() { clear (); }
  void clear ()
  {
    memset(this, 0, sizeof (*this));
    _ver_major = SNAPPY_MAJOR;
    _ver_minor = SNAPPY_MINOR;
    _level = SNAPPYMT_LEVEL_MIN;
  }

  Byte _ver_major;
  Byte _ver_minor;
  Byte _level;
  Byte _reserved[2];
};

Z7_CLASS_IMP_COM_4(
  CEncoder,
  ICompressCoder,
  ICompressSetCoderMt,
  ICompressSetCoderProperties,
  ICompressWriteCoderProperties
)
public:
  CProps _props;

  UInt64 _processedIn;
  UInt64 _processedOut;
  UInt32 _inputSize;
  UInt32 _numThreads;

  SNAPPYMT_CCtx *_ctx;

  CEncoder();
  ~CEncoder();
};

}}
#endif
