#if defined(__has_include)
#if __has_include(<drm_fourcc.h>)
#include <drm_fourcc.h>
#elif __has_include(<libdrm/drm_fourcc.h>)
#include <libdrm/drm_fourcc.h>
#endif
#endif

#ifndef DRM_FORMAT_FOURCC_CODE
#define DRM_FORMAT_FOURCC_CODE(first, second, third, fourth) \
    ((u32)(first) | ((u32)(second) << 8) | ((u32)(third) << 16) | ((u32)(fourth) << 24))
#endif

#ifndef DRM_FORMAT_XRGB8888
#define DRM_FORMAT_XRGB8888 DRM_FORMAT_FOURCC_CODE('X', 'R', '2', '4')
#endif
#ifndef DRM_FORMAT_ARGB8888
#define DRM_FORMAT_ARGB8888 DRM_FORMAT_FOURCC_CODE('A', 'R', '2', '4')
#endif
#ifndef DRM_FORMAT_XBGR8888
#define DRM_FORMAT_XBGR8888 DRM_FORMAT_FOURCC_CODE('X', 'B', '2', '4')
#endif
#ifndef DRM_FORMAT_ABGR8888
#define DRM_FORMAT_ABGR8888 DRM_FORMAT_FOURCC_CODE('A', 'B', '2', '4')
#endif

#ifndef DRM_FORMAT_MOD_LINEAR
#define DRM_FORMAT_MOD_LINEAR 0ULL
#endif
#ifndef DRM_FORMAT_MOD_INVALID
#define DRM_FORMAT_MOD_INVALID ((1ULL << 56) - 1ULL)
#endif
