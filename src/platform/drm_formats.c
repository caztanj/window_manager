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

#ifndef DRM_FORMAT_XRGB2101010
#define DRM_FORMAT_XRGB2101010 DRM_FORMAT_FOURCC_CODE('X', 'R', '3', '0')
#endif
#ifndef DRM_FORMAT_ARGB2101010
#define DRM_FORMAT_ARGB2101010 DRM_FORMAT_FOURCC_CODE('A', 'R', '3', '0')
#endif
#ifndef DRM_FORMAT_XBGR2101010
#define DRM_FORMAT_XBGR2101010 DRM_FORMAT_FOURCC_CODE('X', 'B', '3', '0')
#endif
#ifndef DRM_FORMAT_ABGR2101010
#define DRM_FORMAT_ABGR2101010 DRM_FORMAT_FOURCC_CODE('A', 'B', '3', '0')
#endif

#ifndef DRM_FORMAT_RGB565
#define DRM_FORMAT_RGB565 DRM_FORMAT_FOURCC_CODE('R', 'G', '1', '6')
#endif
#ifndef DRM_FORMAT_BGR565
#define DRM_FORMAT_BGR565 DRM_FORMAT_FOURCC_CODE('B', 'G', '1', '6')
#endif

#ifndef DRM_FORMAT_NV12
#define DRM_FORMAT_NV12 DRM_FORMAT_FOURCC_CODE('N', 'V', '1', '2')
#endif
#ifndef DRM_FORMAT_NV21
#define DRM_FORMAT_NV21 DRM_FORMAT_FOURCC_CODE('N', 'V', '2', '1')
#endif
#ifndef DRM_FORMAT_YUV420
#define DRM_FORMAT_YUV420 DRM_FORMAT_FOURCC_CODE('Y', 'U', '1', '2')
#endif
#ifndef DRM_FORMAT_YVU420
#define DRM_FORMAT_YVU420 DRM_FORMAT_FOURCC_CODE('Y', 'V', '1', '2')
#endif
#ifndef DRM_FORMAT_YUYV
#define DRM_FORMAT_YUYV DRM_FORMAT_FOURCC_CODE('Y', 'U', 'Y', 'V')
#endif
#ifndef DRM_FORMAT_UYVY
#define DRM_FORMAT_UYVY DRM_FORMAT_FOURCC_CODE('U', 'Y', 'V', 'Y')
#endif
#ifndef DRM_FORMAT_P010
#define DRM_FORMAT_P010 DRM_FORMAT_FOURCC_CODE('P', '0', '1', '0')
#endif

#ifndef DRM_FORMAT_MOD_LINEAR
#define DRM_FORMAT_MOD_LINEAR 0ULL
#endif
#ifndef DRM_FORMAT_MOD_INVALID
#define DRM_FORMAT_MOD_INVALID ((1ULL << 56) - 1ULL)
#endif

static inline bool drm_format_is_yuv(u32 format) {
    return format == DRM_FORMAT_NV12 ||
           format == DRM_FORMAT_NV21 ||
           format == DRM_FORMAT_YUV420 ||
           format == DRM_FORMAT_YVU420 ||
           format == DRM_FORMAT_YUYV ||
           format == DRM_FORMAT_UYVY ||
           format == DRM_FORMAT_P010;
}

static inline bool drm_format_is_opaque(u32 format) {
    return format == DRM_FORMAT_XRGB8888 ||
           format == DRM_FORMAT_XBGR8888 ||
           format == DRM_FORMAT_XRGB2101010 ||
           format == DRM_FORMAT_XBGR2101010 ||
           format == DRM_FORMAT_RGB565 ||
           format == DRM_FORMAT_BGR565 ||
           drm_format_is_yuv(format);
}
