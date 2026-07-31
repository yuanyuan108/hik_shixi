cmake_minimum_required(VERSION 3.24)

if(POLICY CMP0144)
    cmake_policy(SET CMP0144 NEW)
endif()

project(smart_video_transcoder VERSION 0.1.0 LANGUAGES CXX)

option(SMARTCODER_BUILD_APP "Build the FFmpeg + OpenCV application" ON)
option(SMARTCODER_BUILD_TESTS "Build dependency-free unit tests" ON)

if(SMARTCODER_BUILD_TESTS)
    enable_testing()
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SMARTCODER_THIRD_PARTY_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    CACHE PATH
    "Directory containing project-local dynamic dependencies")

if(NOT FFMPEG_ROOT AND
   EXISTS "${SMARTCODER_THIRD_PARTY_DIR}/ffmpeg/include/libavcodec/avcodec.h")
    set(FFMPEG_ROOT "${SMARTCODER_THIRD_PARTY_DIR}/ffmpeg")
endif()

if(NOT OpenCV_DIR AND
   EXISTS "${SMARTCODER_THIRD_PARTY_DIR}/opencv/build/OpenCVConfig.cmake")
    set(OpenCV_DIR "${SMARTCODER_THIRD_PARTY_DIR}/opencv/build")
endif()

add_library(smartcoder_core
    src/bitrate_controller.cpp
    src/cli.cpp
    src/metrics_logger.cpp
    src/roi_qp.cpp
    src/yuv_overlay.cpp
)
target_include_directories(smartcoder_core PUBLIC include)

if(MSVC)
    target_compile_options(smartcoder_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(smartcoder_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(SMARTCODER_BUILD_APP)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
    find_package(FFmpeg REQUIRED COMPONENTS avcodec avformat avutil swscale)
    find_package(OpenCV REQUIRED COMPONENTS
        core imgproc imgcodecs objdetect dnn videoio)

    add_library(smartcoder_detectors
        src/centerface_detector.cpp
        src/detector_factory.cpp
        src/haar_detector.cpp
        src/lpd_yunet_detector.cpp
        src/traditional_plate_detector.cpp
        src/yunet_detector.cpp
    )
    target_include_directories(smartcoder_detectors PUBLIC include)
    target_link_libraries(smartcoder_detectors PUBLIC ${OpenCV_LIBS})

    add_executable(smart_transcoder
        src/main.cpp
        src/video_pipeline.cpp
    )
    add_executable(smart_detector_benchmark
        src/detector_benchmark.cpp
    )
    add_executable(smart_quality_analyzer
        src/quality_analyzer.cpp
    )
    target_include_directories(smart_transcoder PRIVATE include)
    target_link_libraries(smart_transcoder
        PRIVATE
            smartcoder_core
            smartcoder_detectors
            FFmpeg::avcodec
            FFmpeg::avformat
            FFmpeg::avutil
            FFmpeg::swscale
    )
    target_link_libraries(smart_detector_benchmark
        PRIVATE smartcoder_detectors)
    target_include_directories(smart_quality_analyzer PRIVATE include)
    target_link_libraries(smart_quality_analyzer
        PRIVATE smartcoder_core ${OpenCV_LIBS})

    if(WIN32)
        # Package every FFmpeg runtime DLL. The transcoder links only the core
        # libraries, but the bundled ffmpeg/ffprobe tools also load avfilter and
        # avdevice; copying the complete DLL set keeps the release self-contained.
        file(GLOB FFMPEG_RUNTIME_DLLS
            "${FFMPEG_ROOT}/bin/*.dll")
        file(GLOB OPENCV_RUNTIME_DLLS
            "${OpenCV_DIR}/x64/vc*/bin/opencv_world*.dll"
            "${OpenCV_DIR}/x64/vc*/bin/opencv_videoio_ffmpeg*.dll"
            "${OpenCV_DIR}/bin/opencv_world*.dll")
        list(FILTER OPENCV_RUNTIME_DLLS EXCLUDE REGEX "d\\.dll$")

        if(FFMPEG_RUNTIME_DLLS OR OPENCV_RUNTIME_DLLS)
            add_custom_command(TARGET smart_transcoder POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${FFMPEG_RUNTIME_DLLS}
                    ${OPENCV_RUNTIME_DLLS}
                    "$<TARGET_FILE_DIR:smart_transcoder>"
                COMMENT "Copying project-local runtime DLLs")
        endif()
        if(OPENCV_RUNTIME_DLLS)
            add_custom_command(TARGET smart_detector_benchmark POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${OPENCV_RUNTIME_DLLS}
                    "$<TARGET_FILE_DIR:smart_detector_benchmark>"
                COMMENT "Copying OpenCV runtime DLLs for benchmark")
        endif()

        set(YUNET_MODEL
            "${SMARTCODER_THIRD_PARTY_DIR}/models/face_detection_yunet_2021dec.onnx")
        set(CENTERFACE_MODEL
            "${SMARTCODER_THIRD_PARTY_DIR}/models/centerface.onnx")
        set(LPD_YUNET_MODEL
            "${SMARTCODER_THIRD_PARTY_DIR}/models/license_plate_detection_lpd_yunet_2023mar.onnx")
        set(HAAR_MODEL
            "${SMARTCODER_THIRD_PARTY_DIR}/models/haarcascade_frontalface_default.xml")
        if(EXISTS "${YUNET_MODEL}")
            add_custom_command(TARGET smart_transcoder POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory
                    "$<TARGET_FILE_DIR:smart_transcoder>/models"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${YUNET_MODEL}"
                    "$<TARGET_FILE_DIR:smart_transcoder>/models/"
                COMMENT "Copying YuNet model")
        endif()
        if(EXISTS "${CENTERFACE_MODEL}")
            add_custom_command(TARGET smart_transcoder POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory
                    "$<TARGET_FILE_DIR:smart_transcoder>/models"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CENTERFACE_MODEL}"
                    "$<TARGET_FILE_DIR:smart_transcoder>/models/"
                COMMENT "Copying CenterFace model")
        endif()
        if(EXISTS "${LPD_YUNET_MODEL}")
            add_custom_command(TARGET smart_transcoder POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory
                    "$<TARGET_FILE_DIR:smart_transcoder>/models"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${LPD_YUNET_MODEL}"
                    "$<TARGET_FILE_DIR:smart_transcoder>/models/"
                COMMENT "Copying LPD-YuNet model")
        endif()
        if(EXISTS "${HAAR_MODEL}")
            add_custom_command(TARGET smart_transcoder POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory
                    "$<TARGET_FILE_DIR:smart_transcoder>/models"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${HAAR_MODEL}"
                    "$<TARGET_FILE_DIR:smart_transcoder>/models/"
                COMMENT "Copying Haar cascade")
        endif()
    endif()

    if(MSVC)
        target_compile_options(
            smartcoder_detectors PRIVATE /W4 /permissive- /utf-8)
        target_compile_options(smart_transcoder PRIVATE /W4 /permissive- /utf-8)
        target_compile_options(
            smart_detector_benchmark PRIVATE /W4 /permissive- /utf-8)
        target_compile_options(
            smart_quality_analyzer PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(
            smartcoder_detectors PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(smart_transcoder PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(
            smart_detector_benchmark PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(
            smart_quality_analyzer PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    if(SMARTCODER_BUILD_TESTS AND
       EXISTS "${SMARTCODER_THIRD_PARTY_DIR}/models/centerface.onnx" AND
       EXISTS "${SMARTCODER_THIRD_PARTY_DIR}/models/face_detection_yunet_2021dec.onnx")
        add_executable(smartcoder_detector_smoke
            tests/detector_smoke.cpp)
        target_link_libraries(
            smartcoder_detector_smoke PRIVATE smartcoder_detectors)
        add_test(
            NAME smartcoder_detector_smoke
            COMMAND smartcoder_detector_smoke
                "${SMARTCODER_THIRD_PARTY_DIR}/models/centerface.onnx"
                "${SMARTCODER_THIRD_PARTY_DIR}/models/face_detection_yunet_2021dec.onnx")
    endif()

    include(GNUInstallDirs)
    install(TARGETS
        smart_transcoder
        smart_detector_benchmark
        smart_quality_analyzer
        RUNTIME DESTINATION .)

    if(WIN32)
        if(FFMPEG_RUNTIME_DLLS)
            install(FILES ${FFMPEG_RUNTIME_DLLS}
                DESTINATION .)
        endif()
        if(EXISTS "${FFMPEG_ROOT}/bin/ffmpeg.exe")
            install(FILES "${FFMPEG_ROOT}/bin/ffmpeg.exe"
                DESTINATION .)
        endif()
        if(EXISTS "${FFMPEG_ROOT}/bin/ffprobe.exe")
            install(FILES "${FFMPEG_ROOT}/bin/ffprobe.exe"
                DESTINATION .)
        endif()
        if(OPENCV_RUNTIME_DLLS)
            install(FILES ${OPENCV_RUNTIME_DLLS}
                DESTINATION .)
        endif()
        if(EXISTS "${YUNET_MODEL}")
            install(FILES "${YUNET_MODEL}"
                DESTINATION models)
        endif()
        if(EXISTS "${CENTERFACE_MODEL}")
            install(FILES "${CENTERFACE_MODEL}"
                DESTINATION models)
        endif()
        if(EXISTS "${LPD_YUNET_MODEL}")
            install(FILES "${LPD_YUNET_MODEL}"
                DESTINATION models)
        endif()
        if(EXISTS "${HAAR_MODEL}")
            install(FILES "${HAAR_MODEL}"
                DESTINATION models)
        endif()
        set(YUNET_LICENSE
            "${SMARTCODER_THIRD_PARTY_DIR}/models/YU_NET_LICENSE.txt")
        if(EXISTS "${YUNET_LICENSE}")
            install(FILES "${YUNET_LICENSE}"
                DESTINATION licenses)
        endif()
        set(CENTERFACE_LICENSE
            "${SMARTCODER_THIRD_PARTY_DIR}/models/CENTERFACE_LICENSE.txt")
        if(EXISTS "${CENTERFACE_LICENSE}")
            install(FILES "${CENTERFACE_LICENSE}"
                DESTINATION licenses)
        endif()
        set(LPD_YUNET_LICENSE
            "${SMARTCODER_THIRD_PARTY_DIR}/models/LPD_YUNET_LICENSE.txt")
        if(EXISTS "${LPD_YUNET_LICENSE}")
            install(FILES "${LPD_YUNET_LICENSE}"
                DESTINATION licenses)
        endif()
        set(HAAR_OPENCV_LICENSE
            "${SMARTCODER_THIRD_PARTY_DIR}/models/HAAR_OPENCV_LICENSE.txt")
        if(EXISTS "${HAAR_OPENCV_LICENSE}")
            install(FILES "${HAAR_OPENCV_LICENSE}"
                DESTINATION licenses)
        endif()
        if(EXISTS "${FFMPEG_ROOT}/LICENSE")
            install(FILES "${FFMPEG_ROOT}/LICENSE"
                DESTINATION licenses
                RENAME FFmpeg_GPLv3_LICENSE.txt)
        endif()
        if(EXISTS "${SMARTCODER_THIRD_PARTY_DIR}/opencv/LICENSE.txt")
            install(FILES
                "${SMARTCODER_THIRD_PARTY_DIR}/opencv/LICENSE.txt"
                DESTINATION licenses
                RENAME OpenCV_Apache-2.0_LICENSE.txt)
        endif()
    endif()

    install(FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/README.md"
        "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY.md"
        DESTINATION .)
    install(DIRECTORY
        "${CMAKE_CURRENT_SOURCE_DIR}/docs/"
        DESTINATION docs)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/results")
        install(DIRECTORY
            "${CMAKE_CURRENT_SOURCE_DIR}/results/"
            DESTINATION results
            FILES_MATCHING
            PATTERN "*.csv"
            PATTERN "*.md")
    endif()
    install(DIRECTORY
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/"
        DESTINATION scripts
        FILES_MATCHING PATTERN "*.ps1")
    if(EXISTS
        "${CMAKE_CURRENT_SOURCE_DIR}/datasets/validation_videos/validation_video_manifest.csv")
        install(FILES
            "${CMAKE_CURRENT_SOURCE_DIR}/datasets/validation_videos/validation_video_manifest.csv"
            "${CMAKE_CURRENT_SOURCE_DIR}/datasets/validation_videos/SHA256SUMS.csv"
            DESTINATION docs/datasets)
    endif()
    if(EXISTS
        "${CMAKE_CURRENT_SOURCE_DIR}/datasets/public_videos/openvino/LICENSE")
        install(FILES
            "${CMAKE_CURRENT_SOURCE_DIR}/datasets/public_videos/openvino/LICENSE"
            DESTINATION docs/datasets
            RENAME OpenVINO_test_media_CC_BY_4.0_LICENSE.txt)
    endif()
endif()

if(SMARTCODER_BUILD_TESTS)
    add_executable(smartcoder_core_tests
        tests/core_tests.cpp
    )
    target_link_libraries(smartcoder_core_tests PRIVATE smartcoder_core)
    add_test(NAME smartcoder_core_tests COMMAND smartcoder_core_tests)
endif()
