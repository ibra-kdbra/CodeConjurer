# The windows are a library too, so that the tests can use them.
add_library(wordproc-gui STATIC
    appearance.cpp
    commandline.cpp
    dialogs.cpp
    documentwindow.cpp
    editor.cpp
    icons.cpp
    mainwindow.cpp
    preview.cpp
    printing.cpp
    searchbar.cpp
    sizebox.cpp)
target_include_directories(wordproc-gui PUBLIC .)
target_link_libraries(wordproc-gui PUBLIC wordproc-core ${QT}::Widgets ${QT}::PrintSupport)

# The first line of the licence is shown in the window "About".
foreach(file ${PROJECT_SOURCE_DIR}/LICENSE ${PROJECT_SOURCE_DIR}/../LICENSE)
    if(EXISTS ${file} AND NOT licence_file)
        set(licence_file ${file})
        file(STRINGS ${file} licence_name LIMIT_COUNT 1)
        string(STRIP "${licence_name}" licence_name)
    endif()
endforeach()
set_source_files_properties(mainwindow.cpp PROPERTIES
    COMPILE_DEFINITIONS "WORDPROC_LICENCE=\"${licence_name}\"")

add_executable(WordProc main.cpp)
target_link_libraries(WordProc PRIVATE wordproc-gui)
set_target_properties(WordProc PROPERTIES
    WIN32_EXECUTABLE ON
    RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})

install(TARGETS WordProc RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${PROJECT_SOURCE_DIR}/data/wordproc.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${PROJECT_SOURCE_DIR}/data/wordproc.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
if(licence_file)
    install(FILES ${licence_file} DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()
