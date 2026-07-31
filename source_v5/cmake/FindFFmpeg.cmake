# Find a shared/development FFmpeg package.
#
# Hints:
#   -DFFMPEG_ROOT=C:/sdk/ffmpeg
# or environment variable:
#   FFMPEG_ROOT=C:/sdk/ffmpeg
#
# Expected layout:
#   <root>/include/libavcodec/avcodec.h
#   <root>/lib/avcodec.lib (MSVC) or libavcodec.a / avcodec.dll.a
#   <root>/bin/avcodec-*.dll

include(FindPackageHandleStandardArgs)

set(_FFMPEG_HINTS)
if(FFMPEG_ROOT)
    list(APPEND _FFMPEG_HINTS "${FFMPEG_ROOT}")
endif()
if(DEFINED ENV{FFMPEG_ROOT})
    list(APPEND _FFMPEG_HINTS "$ENV{FFMPEG_ROOT}")
endif()

find_path(FFmpeg_INCLUDE_DIR
    NAMES libavcodec/avcodec.h
    HINTS ${_FFMPEG_HINTS}
    PATH_SUFFIXES include
)

foreach(_component IN LISTS FFmpeg_FIND_COMPONENTS)
    find_library(FFmpeg_${_component}_LIBRARY
        NAMES ${_component} lib${_component}
        HINTS ${_FFMPEG_HINTS}
        PATH_SUFFIXES lib lib64
    )

    if(FFmpeg_${_component}_LIBRARY AND NOT TARGET FFmpeg::${_component})
        add_library(FFmpeg::${_component} UNKNOWN IMPORTED)
        set_target_properties(FFmpeg::${_component} PROPERTIES
            IMPORTED_LOCATION "${FFmpeg_${_component}_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${FFmpeg_INCLUDE_DIR}"
        )
    endif()
endforeach()

set(_FFMPEG_REQUIRED_VARS FFmpeg_INCLUDE_DIR)
foreach(_component IN LISTS FFmpeg_FIND_COMPONENTS)
    list(APPEND _FFMPEG_REQUIRED_VARS FFmpeg_${_component}_LIBRARY)
endforeach()

find_package_handle_standard_args(FFmpeg
    REQUIRED_VARS ${_FFMPEG_REQUIRED_VARS}
)

mark_as_advanced(${_FFMPEG_REQUIRED_VARS})
