# Kiểm thử đơn vị cho phân hệ Booking (phân hệ Nguyễn Anh Phúc).
add_executable(booking_status_enums_test StatusEnumsTest.cpp)
target_include_directories(booking_status_enums_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../../../include
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)
target_compile_features(booking_status_enums_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(booking_status_enums_test PRIVATE /W4)
else()
    target_compile_options(booking_status_enums_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME booking_status_enums_test COMMAND booking_status_enums_test)
