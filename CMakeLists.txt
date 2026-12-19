cmake_minimum_required(VERSION 3.16)
project(LogisticsFCL VERSION 0.1.0 LANGUAGES CXX)

# Chuẩn ngôn ngữ bắt buộc: C++17
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Tùy chọn bật AddressSanitizer và UndefinedBehaviorSanitizer (GCC/Clang)
option(ENABLE_SANITIZERS "Enable ASan and UBSan when supported" OFF)

# Target thực thi chính (Composition Root)
add_executable(logistics_fcl
    src/main.cpp
)

target_include_directories(logistics_fcl PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(logistics_fcl PRIVATE /W4)
else()
    target_compile_options(logistics_fcl PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(logistics_fcl PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(logistics_fcl PRIVATE -fsanitize=address,undefined)
    endif()
endif()

# Kiểm thử tự động với CTest
include(CTest)
enable_testing()

# Test Bước 1 (Trần Văn Phú): Role và DateTime
add_executable(datetime_role_test
    tests/src/unit/clock/DateTimeRoleTest.cpp
)

target_include_directories(datetime_role_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(datetime_role_test PRIVATE /W4)
else()
    target_compile_options(datetime_role_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(datetime_role_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(datetime_role_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME DateTimeRoleTest COMMAND datetime_role_test)

# Nơi đăng ký các module con tiếp theo khi thành viên hoàn thiện code:
# Lưu ý: tests/include/ chỉ dùng cho target kiểm thử (target_include_directories).
