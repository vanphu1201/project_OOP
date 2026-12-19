# Kiểm thử đơn vị cho phân hệ Customer (phân hệ Nguyễn Anh Phúc).
function(logistics_add_customer_unit_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE logistics_domain_customer)
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
        ${CMAKE_CURRENT_LIST_DIR}/../../../include
    )
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

logistics_add_customer_unit_test(customer_test CustomerTest.cpp)
logistics_add_customer_unit_test(customer_operation_status_test CustomerOperationStatusTest.cpp)
logistics_add_customer_unit_test(customer_operation_test CustomerOperationTest.cpp)
logistics_add_customer_unit_test(customer_operation_view_test CustomerOperationViewTest.cpp)
logistics_add_customer_unit_test(customer_operation_query_result_test CustomerOperationQueryResultTest.cpp)
