#ifndef __HCC_AVAILABILITY_H
#define __HCC_AVAILABILITY_H
/* Apple's availability annotations only gate warnings in clang: for hcc
 * every symbol the program links against is available. */
#define __API_AVAILABLE(...)
#define __API_UNAVAILABLE(...)
#define __API_DEPRECATED(...)
#define __API_DEPRECATED_WITH_REPLACEMENT(...)
#define API_AVAILABLE(...)
#define API_UNAVAILABLE(...)
#define API_DEPRECATED(...)
#define API_DEPRECATED_WITH_REPLACEMENT(...)
#define __OSX_AVAILABLE(...)
#define __IOS_AVAILABLE(...)
#define __OSX_AVAILABLE_STARTING(...)
#define __OSX_AVAILABLE_BUT_DEPRECATED(...)
#define __OSX_DEPRECATED(...)
#define __IOS_DEPRECATED(...)
#define __AVAILABILITY_INTERNAL_DEPRECATED
#endif
