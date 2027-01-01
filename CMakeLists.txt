cmake_minimum_required(VERSION 3.21)
project(kansio VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Concurrent DBus)
qt_standard_project_setup()

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBARCHIVE REQUIRED IMPORTED_TARGET libarchive)
# Phones (MTP / iPhone), cameras and network shares come from GVfs through GIO. Optional:
# without it only UDisks2 drives are listed.
option(KANSIO_WITH_GIO "List phones, cameras and network shares through GVfs (needs gio-2.0)" ON)
if(KANSIO_WITH_GIO)
    pkg_check_modules(GIO IMPORTED_TARGET gio-2.0)
endif()

qt_add_executable(kansio
    src/main.cpp
    src/portal.h src/portal.cpp
    src/thumbnails.h src/thumbnails.cpp
    src/coverart.h src/coverart.cpp
    src/thumbextra.h src/thumbextra.cpp
    src/recent.h src/recent.cpp
    src/showinfolder.h src/showinfolder.cpp
)

set(KANSIO_QML
    Main.qml
    Theme.qml
    Icons.qml
    IconButton.qml
    Sidebar.qml
    SidebarItem.qml
    PathBar.qml
    SearchPill.qml
    FileGridView.qml
    FileListView.qml
    GroupedView.qml
    GridCell.qml
    ListRow.qml
    ListHeader.qml
    FileGlyph.qml
    StatusPill.qml
    EmptyState.qml
    SortMenu.qml
    ScrollBarM3.qml
    WheelScroller.qml
    M3Button.qml
    ContextMenu.qml
    Snackbar.qml
    JobsPanel.qml
    ConflictDialog.qml
    ConfirmDialog.qml
    RenameField.qml
    OpenWithDialog.qml
    PasswordDialog.qml
    TabPage.qml
    FilePane.qml
    TabBar.qml
    PreviewPane.qml
    InputDialog.qml
    QuickLook.qml
    SearchOptions.qml
    BatchRenameDialog.qml
    CompressDialog.qml
    SettingsDialog.qml
    PickerBar.qml
    PermissionsDialog.qml
    ChecksumCard.qml
    ArchiveCard.qml
    ArchiveRow.qml
    ConnectDialog.qml
    ServerLoginDialog.qml
    ServerQuestionDialog.qml
    BusyDots.qml
    CommandPalette.qml
    MediaView.qml
    ActionDialog.qml
    KeyChips.qml
    Lazy.qml
    ShortcutsDialog.qml
    TipM3.qml
    GitBadge.qml
    BigDialog.qml
    DiskUsageDialog.qml
    DuplicatesDialog.qml
    CompareBar.qml
    CompareDialog.qml
)
set(KANSIO_QML_PATHS "")
foreach(f IN LISTS KANSIO_QML)
    list(APPEND KANSIO_QML_PATHS qml/${f})
    # Serve every QML file from the module root so the qmldir sits next to it.
    set_source_files_properties(qml/${f} PROPERTIES QT_RESOURCE_ALIAS ${f})
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/Icons.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(kansio
    URI Kansio
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    RESOURCES data/icons/png/256x256/kansio.png data/blank.png shaders/colorfix.frag.qsb
    SOURCES
        src/filemodel.h src/filemodel.cpp
        src/fshelper.h src/fshelper.cpp
        src/fileops.h src/fileops.cpp
        src/apps.h src/apps.cpp
        src/actions.h src/actions.cpp
        src/shortcuts.h src/shortcuts.cpp
        src/outside.h src/outside.cpp
        src/git.h src/git.cpp
        src/diskscan.h src/diskscan.cpp
        src/compare.h src/compare.cpp
        src/drives.h src/drives.cpp src/drives_gio.cpp
        src/fileinfo.h src/fileinfo.cpp
        src/checksum.h src/checksum.cpp
        src/colorscheme.h src/colorscheme.cpp
    QML_FILES ${KANSIO_QML_PATHS}
)

target_include_directories(kansio PRIVATE src)

target_link_libraries(kansio PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Concurrent Qt6::DBus PkgConfig::LIBARCHIVE)
target_compile_definitions(kansio PRIVATE KANSIO_VERSION="${PROJECT_VERSION}")
if(GIO_FOUND)
    target_link_libraries(kansio PRIVATE PkgConfig::GIO)
    target_compile_definitions(kansio PRIVATE KANSIO_HAVE_GIO)
else()
    message(STATUS "gio-2.0 not found: phones and network shares won't be listed")
endif()

# cmake -DKANSIO_TESTS=ON, then: ctest --test-dir build --output-on-failure
option(KANSIO_TESTS "Build the automatic tests" OFF)
if(KANSIO_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(TARGETS kansio RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/kansio.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

# App icon: the SVG for any size, PNGs for docks and launchers that want bitmaps.
install(FILES data/icons/kansio.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
foreach(size 16 22 24 32 48 64 128 256 512)
    install(FILES data/icons/png/${size}x${size}/kansio.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps)
endforeach()

# File chooser portal: xdg-desktop-portal finds the backend through the .portal file and
# starts it through D-Bus activation. Which backend is used is set in portals.conf (README).
set(KANSIO_BIN ${CMAKE_INSTALL_FULL_BINDIR}/kansio)
configure_file(data/org.freedesktop.impl.portal.desktop.kansio.service.in
               ${CMAKE_CURRENT_BINARY_DIR}/org.freedesktop.impl.portal.desktop.kansio.service @ONLY)
install(FILES data/kansio.portal DESTINATION ${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal/portals)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.freedesktop.impl.portal.desktop.kansio.service
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
# Run as a systemd user service (like the other portal backends): it starts with the
# session's environment, restarts if it crashes, and logs to the journal.
configure_file(data/kansio-portal.service.in ${CMAKE_CURRENT_BINARY_DIR}/kansio-portal.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/kansio-portal.service
        DESTINATION lib/systemd/user)
