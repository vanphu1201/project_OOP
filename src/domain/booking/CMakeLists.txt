# Module thư viện miền nghiệp vụ Booking (phân hệ Nguyễn Anh Phúc).
add_library(logistics_domain_booking STATIC
    CargoItem.cpp
    Booking.cpp
    SurchargeRecord.cpp
    Shipment.cpp
)

target_include_directories(logistics_domain_booking PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)

target_compile_features(logistics_domain_booking PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(logistics_domain_booking PRIVATE /W4)
else()
    target_compile_options(logistics_domain_booking PRIVATE -Wall -Wextra)
endif()
