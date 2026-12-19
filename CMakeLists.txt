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

# Nơi đăng ký các module con khi thành viên hoàn thiện code ở các giai đoạn sau:
# Ví dụ:
#   add_subdirectory(src/domain/booking)
#   add_subdirectory(src/infrastructure/clock)
#   add_subdirectory(src/presentation/booking)
#   add_subdirectory(tests/src/unit/booking)
# Lưu ý: tests/include/ chỉ dùng cho target kiểm thử (target_include_directories).
