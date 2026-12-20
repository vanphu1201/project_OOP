# Cấu hình CMake riêng cho các Codec phân hệ Booking & Customer (Nguyễn Anh Phúc).
# Không đặt tên CMakeLists.txt trong thư mục codecs/ để tránh tranh chấp quyền sở hữu với FileDataRepository.

if(NOT TARGET logistics_codecs_booking_customer)
    add_library(logistics_codecs_booking_customer STATIC
        ${CMAKE_CURRENT_LIST_DIR}/BookingCustomerCodecUtils.cpp
        ${CMAKE_CURRENT_LIST_DIR}/CustomerCodec.cpp
        ${CMAKE_CURRENT_LIST_DIR}/CustomerOperationCodec.cpp
        ${CMAKE_CURRENT_LIST_DIR}/BookingCodec.cpp
        ${CMAKE_CURRENT_LIST_DIR}/ShipmentCodec.cpp
    )

    target_include_directories(logistics_codecs_booking_customer PUBLIC
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
    )

    target_compile_features(logistics_codecs_booking_customer PUBLIC cxx_std_17)

    # Khai báo phụ thuộc tường minh lên cả hai thư viện miền Booking & Customer.
    # Yêu cầu dự án CMake gốc hoặc harness đã gọi (hoặc sẽ gọi) add_subdirectory cho cả
    # src/domain/booking và src/domain/customer (CMake phân giải tên target ở pha generate,
    # không còn lệ thuộc vào thứ tự include file .cmake này).
    target_link_libraries(logistics_codecs_booking_customer PUBLIC
        logistics_domain_booking
        logistics_domain_customer
    )

    if(MSVC)
        target_compile_options(logistics_codecs_booking_customer PRIVATE /W4 /utf-8)
    else()
        target_compile_options(logistics_codecs_booking_customer PRIVATE -Wall -Wextra)
        if(ENABLE_SANITIZERS)
            target_compile_options(logistics_codecs_booking_customer PRIVATE
                -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(logistics_codecs_booking_customer PUBLIC
                -fsanitize=address,undefined)
        endif()
    endif()
endif()
