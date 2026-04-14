cmake_minimum_required(VERSION 3.16)

project(ClienBackup VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Network Sql WebEngineWidgets Test Gui)

add_executable(clien_backup
    src/main.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/core/AppPaths.h
    src/core/AppPaths.cpp
    src/core/BackupTypes.h
    src/core/RecordKey.h
    src/core/RecordKey.cpp
    src/core/BackupStateResolver.h
    src/core/BackupStateResolver.cpp
    src/core/ResponseClassifier.h
    src/core/ResponseClassifier.cpp
    src/core/FailureReasonPolicy.h
    src/core/FailureReasonPolicy.cpp
    src/core/SettingsManager.h
    src/core/SettingsManager.cpp
    src/core/ProgressTracker.h
    src/core/ProgressTracker.cpp
    src/core/ResumeManager.h
    src/core/ResumeManager.cpp
    src/core/StderrCapture.h
    src/core/StderrCapture.cpp
    src/core/WebSessionManager.h
    src/core/WebSessionManager.cpp
    src/core/StorageManager.h
    src/core/StorageManager.cpp
    src/ui/SettingsWidget.h
    src/ui/SettingsWidget.cpp
    src/repository/BrowseRepository.h
    src/repository/BrowseRepository.cpp
    src/repository/JobRepository.h
    src/repository/JobRepository.cpp
    src/repository/SeedRepository.h
    src/repository/SeedRepository.cpp
    src/repository/RevisionRepository.h
    src/repository/RevisionRepository.cpp
    src/service/VerificationService.h
    src/service/VerificationService.cpp
    src/service/BackupCoordinator.h
    src/service/BackupCoordinator.cpp
    src/parser/mypage/2026_04_13/MyArticleParser.h
    src/parser/mypage/2026_04_13/MyArticleParser.cpp
    src/parser/article/2026_04_13/ArticleDetailParser.h
    src/parser/article/2026_04_13/ArticleDetailParser.cpp
    src/parser/comment/2026_04_13/CommentFragmentParser.h
    src/parser/comment/2026_04_13/CommentFragmentParser.cpp
    src/seed/MyArticleSeedFetcher.h
    src/seed/MyArticleSeedFetcher.cpp
    src/backup/ArticleBackupWorker.h
    src/backup/ArticleBackupWorker.cpp
    src/backup/CommentBackupWorker.h
    src/backup/CommentBackupWorker.cpp
    src/ui/LoginWidget.h
    src/ui/LoginWidget.cpp
    src/ui/FilteredWebEnginePage.h
    src/ui/FilteredWebEnginePage.cpp
    src/ui/BackupExecutionWidget.h
    src/ui/BackupExecutionWidget.cpp
    src/ui/BackupBrowseWidget.h
    src/ui/BackupBrowseWidget.cpp
    src/ui/LogStatusWidget.h
    src/ui/LogStatusWidget.cpp
)

target_include_directories(clien_backup PRIVATE src)

target_link_libraries(clien_backup PRIVATE
    Qt5::Widgets
    Qt5::Network
    Qt5::Sql
    Qt5::WebEngineWidgets
)

enable_testing()

add_executable(parser_tests
    tests/ParserTests.cpp
    src/core/AppPaths.h
    src/core/AppPaths.cpp
    src/core/BackupTypes.h
    src/core/RecordKey.h
    src/core/RecordKey.cpp
    src/core/BackupStateResolver.h
    src/core/BackupStateResolver.cpp
    src/core/ResponseClassifier.h
    src/core/ResponseClassifier.cpp
    src/core/FailureReasonPolicy.h
    src/core/FailureReasonPolicy.cpp
    src/core/StorageManager.h
    src/core/StorageManager.cpp
    src/repository/BrowseRepository.h
    src/repository/BrowseRepository.cpp
    src/repository/JobRepository.h
    src/repository/JobRepository.cpp
    src/repository/SeedRepository.h
    src/repository/SeedRepository.cpp
    src/repository/RevisionRepository.h
    src/repository/RevisionRepository.cpp
    src/service/VerificationService.h
    src/service/VerificationService.cpp
    src/service/BackupCoordinator.h
    src/service/BackupCoordinator.cpp
    src/parser/mypage/2026_04_13/MyArticleParser.h
    src/parser/mypage/2026_04_13/MyArticleParser.cpp
    src/parser/article/2026_04_13/ArticleDetailParser.h
    src/parser/article/2026_04_13/ArticleDetailParser.cpp
    src/parser/comment/2026_04_13/CommentFragmentParser.h
    src/parser/comment/2026_04_13/CommentFragmentParser.cpp
)

target_include_directories(parser_tests PRIVATE src)
target_compile_definitions(parser_tests PRIVATE TESTS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

target_link_libraries(parser_tests PRIVATE
    Qt5::Test
    Qt5::Gui
    Qt5::Core
    Qt5::Sql
)

add_test(NAME parser_tests COMMAND parser_tests)
set_tests_properties(parser_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(core_helper_tests
    tests/CoreHelperTests.cpp
    src/core/BackupTypes.h
    src/core/RecordKey.h
    src/core/RecordKey.cpp
    src/core/BackupStateResolver.h
    src/core/BackupStateResolver.cpp
    src/core/ResponseClassifier.h
    src/core/ResponseClassifier.cpp
    src/core/FailureReasonPolicy.h
    src/core/FailureReasonPolicy.cpp
    src/service/BackupCoordinator.h
    src/service/BackupCoordinator.cpp
)

target_include_directories(core_helper_tests PRIVATE src)

target_link_libraries(core_helper_tests PRIVATE
    Qt5::Test
    Qt5::Core
)

add_test(NAME core_helper_tests COMMAND core_helper_tests)
set_tests_properties(core_helper_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
