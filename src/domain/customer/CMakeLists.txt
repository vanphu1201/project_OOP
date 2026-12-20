# Module thư viện miền nghiệp vụ Customer (phân hệ Nguyễn Anh Phúc).
add_library(logistics_domain_customer STATIC
    Customer.cpp
    CustomerOperation.cpp
    CustomerOperationView.cpp
    CustomerOperationQueryResult.cpp
    CustomerProfileService.cpp
    CustomerOperationService.cpp
    CustomerOperationQueryService.cpp
)

target_link_libraries(logistics_domain_customer PUBLIC
    logistics_domain_booking
)

target_include_directories(logistics_domain_customer PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)

target_compile_features(logistics_domain_customer PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(logistics_domain_customer PRIVATE /W4 /utf-8)
else()
    target_compile_options(logistics_domain_customer PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(logistics_domain_customer PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(logistics_domain_customer PUBLIC -fsanitize=address,undefined)
    endif()
endif()
