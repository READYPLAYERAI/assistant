cmake_minimum_required(VERSION 3.21)
project(assistant VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Sql Test WebEngineWidgets)
find_package(KF6ConfigWidgets REQUIRED)
find_package(KF6XmlGui REQUIRED)
find_package(KF6CoreAddons REQUIRED)
find_package(KF6Config REQUIRED)
find_package(KF6WidgetsAddons REQUIRED)
find_package(KF6ColorScheme REQUIRED)
find_package(KF6Wallet REQUIRED)
qt_standard_project_setup()

set(ASSISTANT_SOURCES
    src/MainWindow.h
    src/MainWindow.cpp
    src/Settings.h
    src/Settings.cpp
    src/SearchResult.h
    src/SearchProvider.h
    src/SearchProvider.cpp
    src/Tool.h
    src/ToolPresentation.h
    src/ToolPresentation.cpp
    src/ToolPolicy.h
    src/ToolPolicy.cpp
    src/ApprovalBar.h
    src/ApprovalBar.cpp
    src/ToolRunner.h
    src/ToolRunner.cpp
    src/WebSearchTool.h
    src/WebSearchTool.cpp
    src/FetchPageTool.h
    src/FetchPageTool.cpp
    src/ProcessCapture.h
    src/ProcessCapture.cpp
    src/FsPath.h
    src/FsPath.cpp
    src/FileStatTool.h
    src/FileStatTool.cpp
    src/HashFileTool.h
    src/HashFileTool.cpp
    src/SqliteQueryTool.h
    src/SqliteQueryTool.cpp
    src/JsonQueryTool.h
    src/JsonQueryTool.cpp
    src/CsvQueryTool.h
    src/CsvQueryTool.cpp
    src/GitInfoTool.h
    src/GitInfoTool.cpp
    src/XmlQueryTool.h
    src/XmlQueryTool.cpp
    src/TomlQueryTool.h
    src/TomlQueryTool.cpp
    src/YamlQueryTool.h
    src/YamlQueryTool.cpp
    src/TextStatsTool.h
    src/TextStatsTool.cpp
    src/TokenCountTool.h
    src/TokenCountTool.cpp
    src/ListDirTool.h
    src/ListDirTool.cpp
    src/ReadFileTool.h
    src/ReadFileTool.cpp
    src/GlobTool.h
    src/GlobTool.cpp
    src/GrepTool.h
    src/GrepTool.cpp
    src/DiffTool.h
    src/DiffTool.cpp
    src/FormatNumber.h
    src/ExpressionParser.h
    src/ExpressionParser.cpp
    src/CalculatorTool.h
    src/CalculatorTool.cpp
    src/SysInfoTool.h
    src/SysInfoTool.cpp
    src/RegexTool.h
    src/RegexTool.cpp
    src/TextCodecTool.h
    src/TextCodecTool.cpp
    src/UrlParseTool.h
    src/UrlParseTool.cpp
    src/ColorConvertTool.h
    src/ColorConvertTool.cpp
    src/SemverCompareTool.h
    src/SemverCompareTool.cpp
    src/WhichTool.h
    src/WhichTool.cpp
    src/EnvVarTool.h
    src/EnvVarTool.cpp
    src/SunTimesTool.h
    src/SunTimesTool.cpp
    src/UnitConverter.h
    src/UnitConverter.cpp
    src/UnitConvertTool.h
    src/UnitConvertTool.cpp
    src/CurrencyTool.h
    src/CurrencyTool.cpp
    src/TimeTool.h
    src/TimeTool.cpp
    src/ClipboardReadTool.h
    src/ClipboardReadTool.cpp
    src/WeatherTool.h
    src/WeatherTool.cpp
    src/DictionaryTool.h
    src/DictionaryTool.cpp
    src/WikiSummaryTool.h
    src/WikiSummaryTool.cpp
    src/NetDiagTool.h
    src/NetDiagTool.cpp
    src/SecretStore.h
    src/SecretStore.cpp
    src/OpenRouterClient.h
    src/OpenRouterClient.cpp
    src/BrowserEngine.h
    src/BrowserEngine.cpp
    src/KagiLoginDialog.h
    src/KagiLoginDialog.cpp
    src/KagiSearchProvider.h
    src/KagiSearchProvider.cpp
    src/ChatStore.h
    src/ChatStore.cpp
    src/ConfigureDialog.h
    src/ConfigureDialog.cpp
    src/TimeFormat.h
    src/TimeFormat.cpp
    src/TranscriptView.h
    src/TranscriptView.cpp
    src/MarkdownDocument.h
    src/MarkdownDocument.cpp
    src/MarkdownEmitter.h
    src/MarkdownEmitter.cpp
    src/ThreadItemDelegate.h
    src/ThreadItemDelegate.cpp
)

qt_add_executable(assistant
    src/main.cpp
    ${ASSISTANT_SOURCES}
)

qt_add_resources(assistant "assistant_ui" PREFIX "/" FILES resources/assistantui.rc)
qt_add_resources(assistant "assistant_tools" PREFIX "/tools" BASE resources/tools
    FILES resources/tools/kagi_extract.js resources/tools/readability.js
          resources/tools/turndown.js resources/tools/turndown-plugin-gfm.js)

target_link_libraries(assistant PRIVATE Qt6::Widgets Qt6::Network Qt6::Sql Qt6::WebEngineWidgets
    KF6::ConfigWidgets KF6::XmlGui KF6::CoreAddons KF6::ConfigCore KF6::WidgetsAddons KF6::ColorScheme KF6::Wallet)

install(TARGETS assistant RUNTIME DESTINATION bin)
install(FILES resources/assistant.desktop DESTINATION share/applications)

option(ASSISTANT_BUILD_SCREENSHOTS "Build the documentation screenshot generator" OFF)

if(ASSISTANT_BUILD_SCREENSHOTS)
    qt_add_executable(assistant_screenshots
        tools/Screenshots.cpp
        ${ASSISTANT_SOURCES}
    )
    qt_add_resources(assistant_screenshots "assistant_ui" PREFIX "/" FILES resources/assistantui.rc)
    target_include_directories(assistant_screenshots PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(assistant_screenshots PRIVATE
        Qt6::Widgets Qt6::Network Qt6::Sql Qt6::WebEngineWidgets
        KF6::ConfigWidgets KF6::XmlGui KF6::CoreAddons KF6::ConfigCore
        KF6::WidgetsAddons KF6::ColorScheme KF6::Wallet)
endif()

enable_testing()

qt_add_executable(assistant_chatstore_test
    tests/ChatStoreTest.cpp
    src/ChatStore.cpp
)

target_include_directories(assistant_chatstore_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_chatstore_test PRIVATE Qt6::Sql Qt6::Test)

add_test(NAME chatstore COMMAND assistant_chatstore_test)

qt_add_executable(assistant_settings_test
    tests/SettingsTest.cpp
    src/Settings.cpp
    src/SecretStore.cpp
)

target_include_directories(assistant_settings_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_settings_test PRIVATE Qt6::Core Qt6::Test
    KF6::ConfigCore KF6::Wallet)

add_test(NAME settings COMMAND assistant_settings_test)

qt_add_executable(assistant_openrouter_test
    tests/OpenRouterClientTest.cpp
    src/OpenRouterClient.cpp
)

target_include_directories(assistant_openrouter_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_openrouter_test PRIVATE Qt6::Network Qt6::Test)

add_test(NAME openrouter COMMAND assistant_openrouter_test)

qt_add_executable(assistant_tools_test
    tests/ToolRunnerTest.cpp
    src/ToolRunner.cpp
    src/SearchProvider.cpp
    src/WebSearchTool.cpp
    src/FetchPageTool.cpp
    src/ToolPresentation.cpp
    src/ToolPolicy.cpp
    src/Settings.cpp
    src/SecretStore.cpp
)

target_include_directories(assistant_tools_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_tools_test PRIVATE Qt6::Core Qt6::Test
    KF6::ConfigCore KF6::Wallet)

add_test(NAME tools COMMAND assistant_tools_test)
set_tests_properties(tools PROPERTIES
    ENVIRONMENT "ASSISTANT_KEYRING=off;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-config")

qt_add_executable(assistant_fstools_test
    tests/FsToolsTest.cpp
    src/ProcessCapture.cpp
    src/FsPath.cpp
    src/ListDirTool.cpp
    src/ReadFileTool.cpp
    src/GlobTool.cpp
    src/GrepTool.cpp
)

target_include_directories(assistant_fstools_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_fstools_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME fstools COMMAND assistant_fstools_test)

qt_add_executable(assistant_gittool_test
    tests/GitInfoToolTest.cpp
    src/GitInfoTool.cpp
    src/ProcessCapture.cpp
    src/FsPath.cpp
)

target_include_directories(assistant_gittool_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_gittool_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME gittool COMMAND assistant_gittool_test)

qt_add_executable(assistant_structureddata_test
    tests/StructuredDataToolsTest.cpp
    src/XmlQueryTool.cpp
    src/TomlQueryTool.cpp
    src/YamlQueryTool.cpp
    src/FsPath.cpp
)

target_include_directories(assistant_structureddata_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_structureddata_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME structureddata COMMAND assistant_structureddata_test)

qt_add_executable(assistant_filetools_test
    tests/FileToolsTest.cpp
    src/FileStatTool.cpp
    src/HashFileTool.cpp
    src/FsPath.cpp
)

target_include_directories(assistant_filetools_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_filetools_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME filetools COMMAND assistant_filetools_test)

qt_add_executable(assistant_dataquery_test
    tests/DataQueryToolsTest.cpp
    src/SqliteQueryTool.cpp
    src/JsonQueryTool.cpp
    src/CsvQueryTool.cpp
    src/FsPath.cpp
)

target_include_directories(assistant_dataquery_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_dataquery_test PRIVATE Qt6::Core Qt6::Sql Qt6::Test)

add_test(NAME dataquery COMMAND assistant_dataquery_test)

qt_add_executable(assistant_diff_test
    tests/DiffToolTest.cpp
    src/DiffTool.cpp
    src/FsPath.cpp
)

target_include_directories(assistant_diff_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_diff_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME diff COMMAND assistant_diff_test)

qt_add_executable(assistant_calc_test
    tests/CalcToolsTest.cpp
    src/ExpressionParser.cpp
    src/CalculatorTool.cpp
    src/UnitConverter.cpp
    src/UnitConvertTool.cpp
    src/CurrencyTool.cpp
)

target_include_directories(assistant_calc_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_calc_test PRIVATE Qt6::Core Qt6::Network Qt6::Test)

add_test(NAME calc COMMAND assistant_calc_test)

qt_add_executable(assistant_regex_test
    tests/RegexToolTest.cpp
    src/RegexTool.cpp
)

target_include_directories(assistant_regex_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_regex_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME regex COMMAND assistant_regex_test)

qt_add_executable(assistant_toolpresentation_test
    tests/ToolPresentationTest.cpp
    src/ToolPresentation.cpp
)

target_include_directories(assistant_toolpresentation_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_toolpresentation_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME toolpresentation COMMAND assistant_toolpresentation_test)

qt_add_executable(assistant_policy_test
    tests/ToolPolicyTest.cpp
    src/ToolPolicy.cpp
    src/ToolPresentation.cpp
)

target_include_directories(assistant_policy_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_policy_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME policy COMMAND assistant_policy_test)

qt_add_executable(assistant_approvalbar_test
    tests/ApprovalBarTest.cpp
    src/ApprovalBar.cpp
    src/ToolPolicy.cpp
    src/ToolPresentation.cpp
)

target_include_directories(assistant_approvalbar_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_approvalbar_test PRIVATE
    Qt6::Widgets Qt6::Test
    KF6::ColorScheme KF6::ConfigCore)

add_test(NAME approvalbar COMMAND assistant_approvalbar_test)
set_tests_properties(approvalbar PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(assistant_textcodec_test
    tests/TextCodecToolTest.cpp
    src/TextCodecTool.cpp
)

target_include_directories(assistant_textcodec_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_textcodec_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME textcodec COMMAND assistant_textcodec_test)

qt_add_executable(assistant_devutil_test
    tests/DevUtilToolsTest.cpp
    src/UrlParseTool.cpp
    src/ColorConvertTool.cpp
    src/SemverCompareTool.cpp
    src/TextStatsTool.cpp
    src/TokenCountTool.cpp
    src/FsPath.cpp
)

target_include_directories(assistant_devutil_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_devutil_test PRIVATE Qt6::Gui Qt6::Core Qt6::Test)

add_test(NAME devutil COMMAND assistant_devutil_test)
set_tests_properties(devutil PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(assistant_sysenv_test
    tests/SysTextToolsTest.cpp
    src/WhichTool.cpp
    src/EnvVarTool.cpp
    src/SunTimesTool.cpp
)

target_include_directories(assistant_sysenv_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_sysenv_test PRIVATE Qt6::Core Qt6::Test)
add_test(NAME sysenv COMMAND assistant_sysenv_test)

qt_add_executable(assistant_timeweather_test
    tests/TimeWeatherToolsTest.cpp
    src/TimeTool.cpp
    src/WeatherTool.cpp
)

target_include_directories(assistant_timeweather_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_timeweather_test PRIVATE Qt6::Core Qt6::Network Qt6::Test)

add_test(NAME timeweather COMMAND assistant_timeweather_test)

qt_add_executable(assistant_netdiag_test
    tests/NetDiagToolTest.cpp
    src/NetDiagTool.cpp
    src/ProcessCapture.cpp
)

target_include_directories(assistant_netdiag_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_netdiag_test PRIVATE Qt6::Core Qt6::Network Qt6::Test)

add_test(NAME netdiag COMMAND assistant_netdiag_test)

qt_add_executable(assistant_markdown_test
    tests/MarkdownTest.cpp
    src/MarkdownDocument.cpp
    src/MarkdownEmitter.cpp
)

target_include_directories(assistant_markdown_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_markdown_test PRIVATE Qt6::Gui Qt6::Test)

add_test(NAME markdown COMMAND assistant_markdown_test)
set_tests_properties(markdown PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(assistant_clipboard_test
    tests/ClipboardReadToolTest.cpp
    src/ClipboardReadTool.cpp
)

target_include_directories(assistant_clipboard_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_clipboard_test PRIVATE Qt6::Gui Qt6::Test)

add_test(NAME clipboard COMMAND assistant_clipboard_test)
set_tests_properties(clipboard PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(assistant_transcript_test
    tests/TranscriptStreamTest.cpp
    src/TranscriptView.cpp
    src/ToolPresentation.cpp
    src/TimeFormat.cpp
    src/MarkdownDocument.cpp
    src/MarkdownEmitter.cpp
)

target_include_directories(assistant_transcript_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_transcript_test PRIVATE
    Qt6::Widgets Qt6::Sql Qt6::Test
    KF6::CoreAddons KF6::ColorScheme KF6::WidgetsAddons)

add_test(NAME transcript COMMAND assistant_transcript_test)
set_tests_properties(transcript PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(assistant_sysinfo_test
    tests/SysInfoToolTest.cpp
    src/SysInfoTool.cpp
)

target_include_directories(assistant_sysinfo_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_sysinfo_test PRIVATE Qt6::Core Qt6::Test)

add_test(NAME sysinfo COMMAND assistant_sysinfo_test)

qt_add_executable(assistant_dictionary_test
    tests/DictionaryToolTest.cpp
    src/DictionaryTool.cpp
)

target_include_directories(assistant_dictionary_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_dictionary_test PRIVATE Qt6::Core Qt6::Network Qt6::Test)

add_test(NAME dictionary COMMAND assistant_dictionary_test)

qt_add_executable(assistant_wiki_test
    tests/WikiSummaryToolTest.cpp
    src/WikiSummaryTool.cpp
)

target_include_directories(assistant_wiki_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(assistant_wiki_test PRIVATE Qt6::Core Qt6::Network Qt6::Test)

add_test(NAME wiki COMMAND assistant_wiki_test)

