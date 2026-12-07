cmake_minimum_required(VERSION 3.10)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(aniwatch C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "aniwatch")
set(VITA_TITLEID  "AVWA00001")
set(VITA_VERSION  "00.10")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -O2 -std=gnu11")

add_executable(${PROJECT_NAME} main.c native_online/native_online.c native_online/webvtt.c)
set_property(TARGET ${PROJECT_NAME} APPEND_STRING PROPERTY LINK_FLAGS " -Wl,--defsym=__sce_headroom=0x10000")

target_link_libraries(${PROJECT_NAME}
  SDL2_ttf freetype
  SDL2_image webp jpeg png bz2 z
  webpdemux
  webp
  SDL2
  curl ssl crypto zstd z
  SceDisplay_stub SceCtrl_stub SceAudio_stub SceAudioIn_stub SceSysmodule_stub
  SceGxm_stub SceCommonDialog_stub SceAppMgr_stub SceTouch_stub SceHid_stub
  SceMotion_stub ScePower_stub SceProcessmgr_stub SceIofilemgr_stub
  SceNet_stub SceNetCtl_stub SceIme_stub SceHttp_stub SceSsl_stub
  m
  pthread
  SceAvPlayer_stub SceAudio_stub SceSysmodule_stub SceGxm_stub
)


# Experimental Stage 3.6a backend; legacy player remains available when OFF.
# Aniwatch 0.2.0 release defaults
option(AW_NATIVE_HD "Enable native HD playback" ON)
set(VITAIPTV_SRC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/VitaIPTV" CACHE PATH "Pinned VitaIPTV source tree")
if(AW_NATIVE_HD)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  if(NOT EXISTS "${VITAIPTV_SRC}/src/tsplayer.c")
    message(FATAL_ERROR "Set VITAIPTV_SRC to pinned VitaIPTV v1.2.0")
  endif()
  set(HD_PATCHED "${CMAKE_CURRENT_BINARY_DIR}/tsplayer_aniwatch.c")
  add_custom_command(OUTPUT "${HD_PATCHED}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/native_online/hd4910h/patch_upstream.py" "${VITAIPTV_SRC}/src/tsplayer.c" "${HD_PATCHED}"
    DEPENDS "${VITAIPTV_SRC}/src/tsplayer.c" "${CMAKE_CURRENT_SOURCE_DIR}/native_online/hd4910h/patch_upstream.py" VERBATIM)
  set(HD_SOURCES tsdemux mkvdemux flvdemux mpadec hls spsfix curlio vod a52dec audiofx aac51 vsurr srt)
  set(HD_FILES "")
  foreach(n IN LISTS HD_SOURCES)
    list(APPEND HD_FILES "${VITAIPTV_SRC}/src/${n}.c")
  endforeach()
  target_sources(${PROJECT_NAME} PRIVATE native_online/hd_backend.c "${HD_PATCHED}" ${HD_FILES})
  target_include_directories(${PROJECT_NAME} PRIVATE "${VITAIPTV_SRC}/src" "${VITAIPTV_SRC}/third_party")
  target_compile_definitions(${PROJECT_NAME} PRIVATE AW_NATIVE_HD=1)
  target_compile_options(${PROJECT_NAME} PRIVATE -ffunction-sections -fdata-sections)
  set_property(TARGET ${PROJECT_NAME} APPEND_STRING PROPERTY LINK_FLAGS " -Wl,--gc-sections")
  file(GLOB HD_EXTRA_STUBS "$ENV{VITASDK}/arm-vita-eabi/lib/libSceSharedFb*_stub.a" "$ENV{VITASDK}/arm-vita-eabi/lib/libSceKernelModulemgr_stub.a")
  target_link_libraries(${PROJECT_NAME}
    vita2d freetype png jpeg curl ssl crypto zstd z
    SceRtc_stub SceVideodec_stub SceCodecEngine_stub SceAudiodec_stub
    ScePgf_stub ScePvf_stub SceAppUtil_stub SceAVConfig_stub SceRegistryMgr_stub
    SceDisplay_stub SceCtrl_stub SceAudio_stub SceSysmodule_stub SceGxm_stub
    SceCommonDialog_stub SceAppMgr_stub ScePower_stub SceProcessmgr_stub
    SceIofilemgr_stub SceNet_stub SceNetCtl_stub SceHttp_stub SceSsl_stub
    SceAvPlayer_stub SceKernelDmacMgr_stub ${HD_EXTRA_STUBS} m pthread)
endif()

vita_create_self(${PROJECT_NAME}.self ${PROJECT_NAME})

# Preserve language packs and fallback fonts. The app scans app0:lang
# and app0:fonts directly; the four base fonts stay at app0: root.
set(EXTRA_ASSETS "")
foreach(asset_kind IN ITEMS lang fonts)
  set(asset_dirs "${CMAKE_CURRENT_SOURCE_DIR}/res/${asset_kind}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/${asset_kind}")
  if(asset_kind STREQUAL "fonts")
    # Original project stores additional fonts directly in res/.
    list(INSERT asset_dirs 0 "${CMAKE_CURRENT_SOURCE_DIR}/res")
  endif()
  set(asset_count 0)
  set(seen_names "")
  foreach(asset_dir IN LISTS asset_dirs)
    file(GLOB asset_files LIST_DIRECTORIES false "${asset_dir}/*")
    foreach(asset IN LISTS asset_files)
      get_filename_component(asset_name "${asset}" NAME)
      string(TOLOWER "${asset_name}" asset_lower)
      if(asset_kind STREQUAL "fonts" AND asset_lower MATCHES "^(font|font_bold|noto|noto_bold)[.]ttf$")
        continue()
      endif()
      if((asset_kind STREQUAL "lang" AND asset_lower MATCHES "[.]txt$") OR
         (asset_kind STREQUAL "fonts" AND asset_lower MATCHES "[.](ttf|otf)$"))
        list(FIND seen_names "${asset_lower}" seen_index)
        if(seen_index EQUAL -1)
          list(APPEND seen_names "${asset_lower}")
          list(APPEND EXTRA_ASSETS FILE "${asset}" "${asset_kind}/${asset_name}")
          math(EXPR asset_count "${asset_count} + 1")
          message(STATUS "aniwatch: ${asset} -> ${asset_kind}/${asset_name}")
        endif()
      endif()
    endforeach()
  endforeach()
  message(STATUS "aniwatch: packaging ${asset_count} additional ${asset_kind} files")
  if(asset_count EQUAL 0)
    message(WARNING "No additional ${asset_kind} files found. Check your original assets.")
  endif()
endforeach()

vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} ${PROJECT_NAME}.self
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE res/font.ttf font.ttf
  FILE res/font_bold.ttf font_bold.ttf
  FILE res/noto.ttf noto.ttf
  FILE res/noto_bold.ttf noto_bold.ttf
  FILE res/cacert.pem cacert.pem
  FILE native_online/stream_ca.pem stream_ca.pem
  ${EXTRA_ASSETS}
)

# Aniwatch permanent branded release target
include("${CMAKE_CURRENT_SOURCE_DIR}/aniwatch_release/release.cmake")
