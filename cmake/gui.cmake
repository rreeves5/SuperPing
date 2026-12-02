# SuperPing desktop app (wxWidgets), built on superping_core.
#   -DSUPERPING_BUILD_GUI=ON                        use an installed wxWidgets (3.3.4+ recommended; 3.2 works)
#   -DSUPERPING_BUILD_GUI=ON -DSUPERPING_WX_FETCH=ON  download wxWidgets 3.3.4 and link it statically
#                                                    (used for the release builds on Windows, macOS and Linux)
# wxWidgets 3.3.4+ gives native dark mode on Windows (wxApp::SetAppearance); with 3.2 the custom-drawn parts
# still follow the in-app theme but native controls follow the OS.
set(SUPERPING_WX_VERSION 3.3.4)
set(SUPERPING_WX_URL "https://github.com/wxWidgets/wxWidgets/releases/download/v${SUPERPING_WX_VERSION}/wxWidgets-${SUPERPING_WX_VERSION}.tar.bz2"
    CACHE STRING "wxWidgets source tarball (a file:// URL to a local copy works too)")

if(SUPERPING_WX_FETCH)
  include(FetchContent)
  set(wxBUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(wxBUILD_INSTALL OFF CACHE BOOL "" FORCE)
  set(wxBUILD_SAMPLES OFF CACHE STRING "" FORCE)
  set(wxBUILD_TESTS OFF CACHE STRING "" FORCE)
  set(wxBUILD_DEMOS OFF CACHE BOOL "" FORCE)
  set(wxBUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
  set(wxBUILD_PRECOMP OFF CACHE STRING "" FORCE)
  if(MSVC)
    set(wxBUILD_USE_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
  endif()
  foreach(opt wxUSE_WEBVIEW wxUSE_MEDIACTRL wxUSE_STC wxUSE_PROPGRID wxUSE_RIBBON wxUSE_AUI wxUSE_OPENGL
              wxUSE_GLCANVAS wxUSE_RICHTEXT wxUSE_XRC wxUSE_XML wxUSE_LIBTIFF wxUSE_WEBREQUEST
              wxUSE_SOCKETS wxUSE_URL wxUSE_PROTOCOL wxUSE_FS_INET wxUSE_SECRETSTORE wxUSE_LIBSDL
              wxUSE_GSTREAMER wxUSE_LIBNOTIFY wxUSE_SPELLCHECK wxUSE_PRIVATE_FONTS wxUSE_LIBWEBP wxUSE_NANOSVG)
    set(${opt} OFF CACHE STRING "" FORCE)
  endforeach()
  if(UNIX AND NOT APPLE)
    set(SUPERPING_WX_IMG sys)        # GTK already pulls in zlib/libpng/libjpeg
  else()
    set(SUPERPING_WX_IMG builtin)
  endif()
  foreach(opt wxUSE_ZLIB wxUSE_LIBPNG wxUSE_LIBJPEG)
    set(${opt} ${SUPERPING_WX_IMG} CACHE STRING "" FORCE)
  endforeach()
  foreach(opt wxUSE_REGEX wxUSE_EXPAT)
    set(${opt} builtin CACHE STRING "" FORCE)
  endforeach()
  FetchContent_Declare(wxWidgets
    URL ${SUPERPING_WX_URL}
    URL_HASH SHA256=815c16cafa4fcbfcf25c5c0a3418309c62257b8a3b6f91d85a1367a134f98c98
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(wxWidgets)
  set(SUPERPING_WX_LIBS wx::core wx::base)
else()
  find_package(wxWidgets 3.2 REQUIRED COMPONENTS core base)
  include(${wxWidgets_USE_FILE})
  set(SUPERPING_WX_LIBS ${wxWidgets_LIBRARIES})
endif()

set(SUPERPING_GUI_SOURCES gui/app.cpp gui/theme.cpp gui/widgets.cpp gui/main_frame.cpp gui/analysis_frame.cpp gui/advanced_dialog.cpp)
if(WIN32)
  configure_file(gui/res/superping-gui.manifest.in ${CMAKE_CURRENT_BINARY_DIR}/superping-gui.manifest @ONLY)
  configure_file(gui/res/superping-gui.rc.in ${CMAKE_CURRENT_BINARY_DIR}/superping-gui.rc @ONLY)
  list(APPEND SUPERPING_GUI_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/superping-gui.rc)
  add_executable(superping-gui WIN32 ${SUPERPING_GUI_SOURCES})
  if(MSVC)
    target_link_options(superping-gui PRIVATE /MANIFEST:NO)   # ours is in the .rc
  endif()
elseif(APPLE)
  set(SUPERPING_ICNS ${CMAKE_CURRENT_SOURCE_DIR}/gui/res/superping.icns)
  set_source_files_properties(${SUPERPING_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  add_executable(superping-gui MACOSX_BUNDLE ${SUPERPING_GUI_SOURCES} ${SUPERPING_ICNS})
  set_target_properties(superping-gui PROPERTIES
    OUTPUT_NAME "SuperPing"
    MACOSX_BUNDLE_BUNDLE_NAME "SuperPing"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.rreeves5.superping"
    MACOSX_BUNDLE_ICON_FILE superping.icns
    MACOSX_BUNDLE_BUNDLE_VERSION "${SUPERPING_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "Beta ${SUPERPING_VERSION}"
    MACOSX_BUNDLE_COPYRIGHT "© 2026 Richard Reeves"
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/gui/res/Info.plist.in)
else()
  add_executable(superping-gui ${SUPERPING_GUI_SOURCES})
endif()
target_include_directories(superping-gui PRIVATE gui)
target_link_libraries(superping-gui PRIVATE superping_core ${SUPERPING_WX_LIBS})
if(MSVC)
  target_compile_options(superping-gui PRIVATE /utf-8 /EHsc)
endif()
if(MINGW AND SUPERPING_STATIC)
  target_link_options(superping-gui PRIVATE -static -static-libgcc -static-libstdc++)
elseif(UNIX AND NOT APPLE AND SUPERPING_STATIC)
  target_link_options(superping-gui PRIVATE -static-libgcc -static-libstdc++)
endif()
if(NOT MSVC AND NOT APPLE)
  target_link_options(superping-gui PRIVATE $<$<CONFIG:Release,MinSizeRel>:-s>)
endif()

if(APPLE)
  install(TARGETS superping-gui BUNDLE DESTINATION .)
else()
  install(TARGETS superping-gui RUNTIME DESTINATION bin)
endif()
