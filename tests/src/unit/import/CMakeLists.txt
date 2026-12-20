# Phạm Phương Vy
add_library(vy_import_tests OBJECT
    CSVReaderTest.cpp
    FakeCsvReaderTest.cpp
    ImportValidatorTest.cpp
    ImportServiceTest.cpp
    ImportReportTest.cpp
    ImportMenuTest.cpp
)
target_include_directories(vy_import_tests PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../../../include"
    "${CMAKE_CURRENT_LIST_DIR}/../../../../tests/include"
)
target_compile_features(vy_import_tests PUBLIC cxx_std_17)
set_target_properties(vy_import_tests PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(vy_import_tests PRIVATE /W4 /utf-8)
else()
    target_compile_options(vy_import_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    target_compile_options(vy_import_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(vy_import_tests INTERFACE -fsanitize=address,undefined)
endif()

# FakeCsvReader được build đúng một lần, runner link riêng target này.
add_library(vy_fake_csv OBJECT ../../fakes/FakeCsvReader.cpp)
target_include_directories(vy_fake_csv PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../../../include"
    "${CMAKE_CURRENT_LIST_DIR}/../../../../tests/include"
)
target_compile_features(vy_fake_csv PUBLIC cxx_std_17)
set_target_properties(vy_fake_csv PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(vy_fake_csv PRIVATE /W4 /utf-8)
else()
    target_compile_options(vy_fake_csv PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    target_compile_options(vy_fake_csv PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(vy_fake_csv INTERFACE -fsanitize=address,undefined)
endif()
