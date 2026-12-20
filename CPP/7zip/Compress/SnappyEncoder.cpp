// (C) 2026 yjdyamv

#include "StdAfx.h"
#include "SnappyEncoder.h"
#include "SnappyDecoder.h"

#ifndef Z7_EXTRACT_ONLY
namespace NCompress {
namespace NSNAPPY {

CEncoder::CEncoder():
  _processedIn(0),
  _processedOut(0),
  _inputSize(0),
  _numThreads(1),
  _ctx(NULL)
{
  _props.clear();
}

CEncoder::~CEncoder()
{
  if (_ctx)
    SNAPPYMT_freeCCtx(_ctx);
}

Z7_COM7F_IMF(CEncoder::SetCoderProperties(const PROPID * propIDs, const PROPVARIANT * coderProps, UInt32 numProps))
{
  _props.clear();

  for (UInt32 i = 0; i < numProps; i++)
  {
    const PROPVARIANT & prop = coderProps[i];
    PROPID propID = propIDs[i];
    UInt32 v = (UInt32)prop.ulVal;
    switch (propID)
    {
    case NCoderPropID::kLevel:
      {
        if (prop.vt != VT_UI4)
          return E_INVALIDARG;

        // clamp in UInt32: narrowing first would wrap, e.g. -mx256 -> 0
        UInt32 level = prop.ulVal;
        if (level > (UInt32)SNAPPYMT_LEVEL_MAX)
          level = SNAPPYMT_LEVEL_MAX;
        if (level < (UInt32)SNAPPYMT_LEVEL_MIN)
          level = SNAPPYMT_LEVEL_MIN;
        _props._level = static_cast < Byte > (level);

        break;
      }
    case NCoderPropID::kNumThreads:
      {
        SetNumberOfThreads(v);
        break;
      }
    default:
      {
        break;
      }
    }
  }

  return S_OK;
}

Z7_COM7F_IMF(CEncoder::WriteCoderProperties(ISequentialOutStream * outStream))
{
  return WriteStream(outStream, &_props, sizeof (_props));
}

Z7_COM7F_IMF(CEncoder::Code(ISequentialInStream *inStream,
  ISequentialOutStream *outStream, const UInt64 * /*inSize*/ ,
  const UInt64 * /*outSize */, ICompressProgressInfo *progress))
{
  SNAPPYMT_RdWr_t rdwr;
  size_t result;
  HRESULT res = S_OK;

  _processedIn = 0;
  _processedOut = 0;

  struct SnappyStream Rd;
  Rd.inStream = inStream;
  Rd.outStream = outStream;
  Rd.processedIn = &_processedIn;
  Rd.processedOut = &_processedOut;

  struct SnappyStream Wr;
  if (_processedIn == 0)
    Wr.progress = progress;
  else
    Wr.progress = 0;
  Wr.inStream = inStream;
  Wr.outStream = outStream;
  Wr.processedIn = &_processedIn;
  Wr.processedOut = &_processedOut;

  /* 1) setup read/write functions */
  rdwr.fn_read = ::SnappyRead;
  rdwr.fn_write = ::SnappyWrite;
  rdwr.arg_read = (void *)&Rd;
  rdwr.arg_write = (void *)&Wr;

  /* 2) create compression context, if needed */
  if (!_ctx)
    _ctx = SNAPPYMT_createCCtx(_numThreads, _props._level, _inputSize);
  if (!_ctx)
    return S_FALSE;

  /* 3) compress */
  result = SNAPPYMT_compressCCtx(_ctx, &rdwr);
  if (SNAPPYMT_isError(result)) {
    switch (result) {
      case ERROR(canceled):
        return E_ABORT;
      case ERROR(memory_allocation):
        return E_OUTOFMEMORY;
      default:
        return E_FAIL;
    }
  }

  return res;
}

Z7_COM7F_IMF(CEncoder::SetNumberOfThreads(UInt32 numThreads))
{
  const UInt32 kNumThreadsMax = SNAPPYMT_THREAD_MAX;
  if (numThreads < 1) numThreads = 1;
  if (numThreads > kNumThreadsMax) numThreads = kNumThreadsMax;
  _numThreads = numThreads;
  return S_OK;
}

}}
#endif
