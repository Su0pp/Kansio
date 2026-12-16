cmake_minimum_required(VERSION 3.21)
project(kansio VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Concurrent DBus)
qt_standard_project_setup()

qt_add_executable(kansio
    src/main.cpp
    src/thumbnails.h src/thumbnails.cpp
    src/coverart.h src/coverart.cpp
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
    TabBar.qml
    PreviewPane.qml
    InputDialog.qml
    QuickLook.qml
    SearchOptions.qml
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
    SOURCES
        src/filemodel.h src/filemodel.cpp
        src/fshelper.h src/fshelper.cpp
        src/fileops.h src/fileops.cpp
        src/apps.h src/apps.cpp
        src/drives.h src/drives.cpp
        src/fileinfo.h src/fileinfo.cpp
    QML_FILES ${KANSIO_QML_PATHS}
)

target_include_directories(kansio PRIVATE src)

target_link_libraries(kansio PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Concurrent Qt6::DBus)

include(GNUInstallDirs)
install(TARGETS kansio RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/kansio.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
