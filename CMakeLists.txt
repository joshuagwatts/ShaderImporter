cmake_minimum_required(VERSION 3.16)

# Universal binary for Apple Silicon + Intel Resolume (must be before project)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "" FORCE)

project(ShaderImporter LANGUAGES C CXX OBJCXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT APPLE)
  message(FATAL_ERROR "This CMake project builds the macOS FFGL bundle only.")
endif()

set(FFGL_SDK_DIR "${CMAKE_SOURCE_DIR}/vendor/ffgl-sdk")
set(PLUGIN_DIR "${CMAKE_SOURCE_DIR}/plugin-src/ShadertoyLoader4")

add_library(ffgl-sdk STATIC "${FFGL_SDK_DIR}/FFGLSDK.cpp")
target_include_directories(ffgl-sdk PUBLIC "${FFGL_SDK_DIR}")
target_compile_definitions(ffgl-sdk PUBLIC TARGET_OS_MAC=1)
target_compile_options(ffgl-sdk PRIVATE -Wno-deprecated-declarations)

add_library(ShadertoyLoader4 MODULE
  "${PLUGIN_DIR}/FFGLShadertoyLoader4.cpp"
  "${PLUGIN_DIR}/FFGLShadertoyLoader4.h"
  "${PLUGIN_DIR}/LiveEditor.h"
  "${PLUGIN_DIR}/LiveEditor_mac.mm"
)
target_include_directories(ShadertoyLoader4 PRIVATE "${FFGL_SDK_DIR}" "${PLUGIN_DIR}")
target_link_libraries(ShadertoyLoader4 PRIVATE ffgl-sdk)
target_compile_definitions(ShadertoyLoader4 PRIVATE TARGET_OS_MAC=1)
target_compile_options(ShadertoyLoader4 PRIVATE -Wno-deprecated-declarations)
target_link_libraries(ShadertoyLoader4 PRIVATE
  "-framework OpenGL"
  "-framework Carbon"
  "-framework AppKit"
  "-framework Cocoa"
)

set_target_properties(ShadertoyLoader4 PROPERTIES
  BUNDLE TRUE
  BUNDLE_EXTENSION bundle
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/installer/mac/Info.plist"
  MACOSX_BUNDLE_BUNDLE_NAME "ShadertoyLoader4"
  MACOSX_BUNDLE_GUI_IDENTIFIER "com.joshuagwatts.ShadertoyLoader4"
  MACOSX_BUNDLE_BUNDLE_VERSION "2.1.4"
  OUTPUT_NAME "ShadertoyLoader4"
  PREFIX ""
  SUFFIX ""
)
