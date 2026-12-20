// (C) 2026 yjdyamv

#include "StdAfx.h"

#include "../Common/RegisterCodec.h"

#include "SnappyDecoder.h"
#if !defined(Z7_EXTRACT_ONLY) && !defined(Z7_SNAPPY_EXTRACT_ONLY)
#include "SnappyEncoder.h"
#endif

namespace NCompress {
namespace NSNAPPY {

REGISTER_CODEC_E(
  SNAPPY,
  NCompress::NSNAPPY::CDecoder(),
  NCompress::NSNAPPY::CEncoder(),
  0x4F71107, "SNAPPY")

}}
