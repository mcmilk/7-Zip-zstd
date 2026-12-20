#ifndef THIRD_PARTY_SNAPPY_OPENSOURCE_SNAPPY_STUBS_PUBLIC_H_
#define THIRD_PARTY_SNAPPY_OPENSOURCE_SNAPPY_STUBS_PUBLIC_H_

#include <cstddef>

/* This build does not use the system <sys/uio.h>; define the small iovec
   type locally, as the upstream Windows build does. */
#define SNAPPY_MAJOR 1
#define SNAPPY_MINOR 3
#define SNAPPY_PATCHLEVEL 1
#define SNAPPY_VERSION \
    ((SNAPPY_MAJOR << 16) | (SNAPPY_MINOR << 8) | SNAPPY_PATCHLEVEL)

namespace snappy {

struct iovec {
  void* iov_base;
  size_t iov_len;
};

}  // namespace snappy

#endif  /* THIRD_PARTY_SNAPPY_OPENSOURCE_SNAPPY_STUBS_PUBLIC_H_ */
