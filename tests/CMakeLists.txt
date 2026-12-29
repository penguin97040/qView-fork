# Tests for qView
# This CMakeLists.txt should be included by the parent project

# Find Qt Test component and other dependencies
find_package(Qt${QT_VERSION_MAJOR} COMPONENTS Core Gui Network Widgets Svg Test REQUIRED)

# Get the same source files as the main project
set(TEST_SOURCES
    ../src/mainwindow.cpp
    ../src/openwith.cpp
    ../src/qvgraphicsview.cpp
    ../src/qvoptionsdialog.cpp
    ../src/qvapplication.cpp
    ../src/qvaboutdialog.cpp
    ../src/qvrenamedialog.cpp
    ../src/qvwelcomedialog.cpp
    ../src/qvinfodialog.cpp
    ../src/qvimagecore.cpp
    ../src/qvshortcutdialog.cpp
    ../src/actionmanager.cpp
    ../src/settingsmanager.cpp
    ../src/shortcutmanager.cpp
    ../src/singleinstance.cpp
    ../src/wallpaper.cpp
)

# Add platform-specific sources
if(WIN32)
    if(NOT NO_WIN32)
        list(APPEND TEST_SOURCES ../src/qvwin32functions.cpp)
    endif()
elseif(APPLE)
    if(NOT NO_COCOA)
        list(APPEND TEST_SOURCES ../src/qvcocoafunctions.mm)
    endif()
elseif(UNIX AND NOT APPLE)
    if(NOT NO_X11)
        list(APPEND TEST_SOURCES ../src/qvlinuxx11functions.cpp)
    endif()
endif()

# Add updatechecker if enabled
if(NOT QV_DISABLE_ONLINE_VERSION_CHECK)
    list(APPEND TEST_SOURCES ../src/updatechecker.cpp)
endif()

# Application code, built once and shared by the test executables
add_library(qviewtestlib STATIC ${TEST_SOURCES})

# Add include directory for source headers
target_include_directories(qviewtestlib PUBLIC ../src)

# Link to Qt libraries
target_link_libraries(qviewtestlib PUBLIC
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Svg
    Qt${QT_VERSION_MAJOR}::Test
)

# Platform-specific libraries
if(WIN32 AND NOT NO_WIN32)
    target_compile_definitions(qviewtestlib PUBLIC WIN32_LOADED)
elseif(APPLE AND NOT NO_COCOA)
    target_compile_definitions(qviewtestlib PUBLIC COCOA_LOADED)
endif()

if(PLATFORM_SPECIFIC_LIBS)
    target_link_libraries(qviewtestlib PUBLIC ${PLATFORM_SPECIFIC_LIBS})
endif()

# Add compile definitions
target_compile_definitions(qviewtestlib PUBLIC
    "VERSION=${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}"
    "QV_VERSION_STRING=\"${PROJECT_VERSION}\""
    QT_DEPRECATED_WARNINGS
    QT_NO_FOREACH
)

if(NOT QV_DISABLE_ONLINE_VERSION_CHECK)
    target_compile_definitions(qviewtestlib PUBLIC QV_DISABLE_ONLINE_VERSION_CHECK)
endif()

# Test executables. Resources in a static library would not be registered, so each one has its own.
add_executable(actionmanagertests tst_actionmanagertests.cpp ../resources/resources.qrc)
target_link_libraries(actionmanagertests PRIVATE qviewtestlib)
add_test(NAME ActionManagerTests COMMAND actionmanagertests)

add_executable(featuretests tst_featuretests.cpp ../resources/resources.qrc)
target_link_libraries(featuretests PRIVATE qviewtestlib)
add_test(NAME FeatureTests COMMAND featuretests)
