# The app's own code with TestHooks (fileops.h) switched on, for all the tests to share.
find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
set(SRC ${PROJECT_SOURCE_DIR}/src)
add_library(kansio-testable STATIC
    ${SRC}/filemodel.h ${SRC}/filemodel.cpp
    ${SRC}/fshelper.h ${SRC}/fshelper.cpp
    ${SRC}/fileops.h ${SRC}/fileops.cpp
    ${SRC}/apps.h ${SRC}/apps.cpp
    ${SRC}/actions.h ${SRC}/actions.cpp
    ${SRC}/shortcuts.h ${SRC}/shortcuts.cpp
    ${SRC}/outside.h ${SRC}/outside.cpp
    ${SRC}/git.h ${SRC}/git.cpp
    ${SRC}/diskscan.h ${SRC}/diskscan.cpp
    ${SRC}/compare.h ${SRC}/compare.cpp
    ${SRC}/drives.h ${SRC}/drives.cpp ${SRC}/drives_gio.cpp
    ${SRC}/fileinfo.h ${SRC}/fileinfo.cpp
    ${SRC}/checksum.h ${SRC}/checksum.cpp
    ${SRC}/thumbnails.h ${SRC}/thumbnails.cpp
    ${SRC}/coverart.h ${SRC}/coverart.cpp
    ${SRC}/thumbextra.h ${SRC}/thumbextra.cpp
    ${SRC}/recent.h ${SRC}/recent.cpp
    ${SRC}/showinfolder.h ${SRC}/showinfolder.cpp
)
target_include_directories(kansio-testable PUBLIC ${SRC})
target_compile_definitions(kansio-testable PUBLIC KANSIO_TESTS KANSIO_VERSION="test")
target_link_libraries(kansio-testable PUBLIC
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Concurrent Qt6::DBus Qt6::Test PkgConfig::LIBARCHIVE)
if(GIO_FOUND)
    target_link_libraries(kansio-testable PUBLIC PkgConfig::GIO)
    target_compile_definitions(kansio-testable PUBLIC KANSIO_HAVE_GIO)
endif()

foreach(name fileops filemodel shortcuts actions git diskscan compare markdown)
    add_executable(tst_${name} tst_${name}.cpp helpers.h)
    target_link_libraries(tst_${name} PRIVATE kansio-testable)
    add_test(NAME ${name} COMMAND tst_${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
endforeach()
