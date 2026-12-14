cmake_minimum_required(VERSION 3.21)

# Version of the Qt6 GUI (gui/VERSION, semver). The LTFS core keeps its own
# version in configure.ac.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" LTFS_GUI_VERSION LIMIT_COUNT 1)
string(STRIP "${LTFS_GUI_VERSION}" LTFS_GUI_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(ltfs_gui VERSION ${LTFS_GUI_VERSION} LANGUAGES CXX)
if(APPLE)
  enable_language(OBJCXX) # the Finder service (src/app/MacServices.mm)
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(LTFS_GUI_BUILD_TESTS "Build the core unit tests" ON)
option(LTFS_GUI_BUILD_APP "Build the GUI application" ON)

# Qt 6.4 is what Ubuntu 24.04 and Debian 12 ship. Network: the agent's local
# socket and the update check (https needs a TLS plugin of Qt at run time).
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network)
include(GNUInstallDirs)

# ------------------------------------------------------------------ core
# Platform-neutral SCSI command building/parsing plus the per-platform
# pass-through and drive enumeration. No Qt Widgets here: the tests, the CLI
# and the Windows agent link it too.
set(CORE_SOURCES
  src/core/ScsiTypes.cpp
  src/core/Cdb.cpp
  src/core/ScsiParsers.cpp
  src/core/LogPages.cpp
  src/core/Mam.cpp
  src/core/TapeDrive.cpp
  src/core/Diagnostics.cpp
  src/core/DriverSetup.cpp
  src/core/Encryption.cpp
  src/core/BackgroundMounts.cpp
  src/core/FileJob.cpp
  src/core/CopyEngine.cpp
  src/core/HashFiles.cpp
  src/core/BlockPipeline.cpp
  src/core/AgentProtocol.cpp
  src/core/Updater.cpp
  src/core/LtfsTools.cpp
  src/core/DriveActivity.cpp
  src/core/TapeEject.cpp
  src/core/ShellMenu.cpp
  src/core/DriveInfo.cpp
  src/core/Platform.cpp
  src/core/SelfTest.cpp
)
if(WIN32)
  list(APPEND CORE_SOURCES src/core/ScsiDeviceWin.cpp src/core/DriveEnumeratorWin.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  list(APPEND CORE_SOURCES src/core/ScsiDeviceLinux.cpp src/core/DriveEnumeratorLinux.cpp)
elseif(APPLE)
  # macOS: drives are listed from the I/O Registry (the numbering LTFS's iokit
  # backend uses); direct drive access (IOKit SCSITask) is not implemented yet.
  list(APPEND CORE_SOURCES src/core/ScsiDeviceUnsupported.cpp src/core/DriveEnumeratorMac.cpp)
else()
  # The BSDs and others: these report "not supported" instead of pretending
  # to find drives.
  list(APPEND CORE_SOURCES src/core/ScsiDeviceUnsupported.cpp src/core/DriveEnumeratorUnsupported.cpp)
endif()

add_library(ltfsgui_core STATIC ${CORE_SOURCES})
target_include_directories(ltfsgui_core PUBLIC src)
target_link_libraries(ltfsgui_core PUBLIC Qt6::Core Qt6::Network)
target_compile_definitions(ltfsgui_core PUBLIC LTFS_GUI_VERSION="${LTFS_GUI_VERSION}")
if(WIN32)
  target_compile_definitions(ltfsgui_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
  target_link_libraries(ltfsgui_core PUBLIC setupapi newdev shell32 advapi32)
endif()
if(APPLE)
  target_link_libraries(ltfsgui_core PUBLIC "-framework IOKit" "-framework CoreFoundation")
endif()
if(NOT MSVC)
  target_compile_options(ltfsgui_core PRIVATE -Wall -Wextra)
endif()

# ------------------------------------------------------------------ app
if(LTFS_GUI_BUILD_APP)
set(APP_SOURCES
  src/app/main.cpp
  src/app/AppLog.cpp
  src/app/DriveModel.cpp
  src/app/JobRunner.cpp
  src/app/Theme.cpp
  src/app/MainWindow.cpp
  src/app/Widgets.cpp
  src/app/StatusLight.cpp
  src/app/EjectTapeDialog.cpp
  src/app/DriverPrompt.cpp
  src/app/DrivesTab.cpp
  src/app/EncryptionTab.cpp
  src/app/MountTab.cpp
  src/app/BrowserTab.cpp
  src/app/CompressionTab.cpp
  src/app/FormatTab.cpp
  src/app/StatusTab.cpp
  src/app/DiagnosticsTab.cpp
  src/app/MamTab.cpp
  src/app/SettingsTab.cpp
  src/app/LogTab.cpp
  src/app/GuiTest.cpp
  resources/resources.qrc
)
if(WIN32)
  list(APPEND APP_SOURCES resources/ltfs-gui.rc)
endif()
if(APPLE)
  list(APPEND APP_SOURCES src/app/MacServices.mm)
endif()

add_executable(ltfs-gui ${APP_SOURCES})
target_link_libraries(ltfs-gui PRIVATE ltfsgui_core Qt6::Gui Qt6::Widgets Qt6::Concurrent)
set_target_properties(ltfs-gui PROPERTIES
  WIN32_EXECUTABLE ON
  MACOSX_BUNDLE ON
  MACOSX_BUNDLE_BUNDLE_NAME "LTFS Manager"
  MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.harrypm.ltfs-gui"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${LTFS_GUI_VERSION}"
  MACOSX_BUNDLE_BUNDLE_VERSION "${LTFS_GUI_VERSION}"
  # CMake's own template plus the Finder service "Eject Tape" (NSServices)
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resources/macos/Info.plist.in"
  OUTPUT_NAME "ltfs-gui")
if(APPLE)
  target_link_libraries(ltfs-gui PRIVATE "-framework AppKit")
endif()
if(NOT MSVC)
  target_compile_options(ltfs-gui PRIVATE -Wall -Wextra)
endif()

# Windows agent: keeps the tape drive letter in Explorer with the drive's
# status and mounts LTFS cartridges when they are loaded (tray icon).
if(WIN32)
  add_executable(ltfs-gui-agent
    src/agent/main.cpp
    src/agent/TapeAgent.cpp
    src/agent/StatusIcons.cpp
    resources/resources.qrc
    resources/ltfs-gui.rc)
  target_link_libraries(ltfs-gui-agent PRIVATE ltfsgui_core Qt6::Gui Qt6::Widgets)
  set_target_properties(ltfs-gui-agent PROPERTIES WIN32_EXECUTABLE ON)
  if(NOT MSVC)
    target_compile_options(ltfs-gui-agent PRIVATE -Wall -Wextra)
  endif()
  install(TARGETS ltfs-gui-agent RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

install(TARGETS ltfs-gui
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  BUNDLE DESTINATION .)
if(UNIX AND NOT APPLE)
  install(FILES ../packaging/linux/ltfs-gui.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES ../packaging/linux/icons/ltfs-gui-512.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps
          RENAME ltfs-gui.png)
  # System files for packages (prefix /usr): access to tape drives for group
  # "tape" where the distribution's own udev rules do not give it, and the sg
  # driver loaded at boot. Off by default: they belong to a package, not to
  # a build installed into /usr/local or a home folder.
  option(LTFS_GUI_INSTALL_SYSTEM_FILES "Install the udev rule and modules-load file (for distribution packages)" OFF)
  if(LTFS_GUI_INSTALL_SYSTEM_FILES)
    install(FILES ../packaging/linux/60-ltfs-gui-tape.rules DESTINATION lib/udev/rules.d)
    install(FILES ../packaging/linux/ltfs-gui-sg.conf DESTINATION lib/modules-load.d)
  endif()
endif()

endif()

# ------------------------------------------------------------------ cli
# ltfs-gui-cli: every function from a console (Qt Core only, no GUI).
add_executable(ltfs-gui-cli src/cli/main.cpp)
target_link_libraries(ltfs-gui-cli PRIVATE ltfsgui_core)
if(NOT MSVC)
  target_compile_options(ltfs-gui-cli PRIVATE -Wall -Wextra)
endif()
install(TARGETS ltfs-gui-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# ------------------------------------------------------------------ tests
if(LTFS_GUI_BUILD_TESTS)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  enable_testing()
  add_executable(ltfs-gui-tests tests/test_core.cpp)
  target_link_libraries(ltfs-gui-tests PRIVATE ltfsgui_core Qt6::Test)
  add_test(NAME core-unit-tests COMMAND ltfs-gui-tests)
  add_test(NAME cli-help COMMAND ltfs-gui-cli --help)
  add_test(NAME cli-self-test COMMAND ltfs-gui-cli self-test)
  add_test(NAME cli-usage-error COMMAND ltfs-gui-cli no-such-command)
  set_tests_properties(cli-usage-error PROPERTIES WILL_FAIL TRUE)
  if(LTFS_GUI_BUILD_APP)
    add_test(NAME gui-test COMMAND ltfs-gui --gui-test)
    set_tests_properties(gui-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 1800)
  endif()
endif()
