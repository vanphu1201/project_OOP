function(logistics_add_documents_header_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
        ${CMAKE_CURRENT_LIST_DIR}/../../../include
    )
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
        if(ENABLE_SANITIZERS)
            target_compile_options(${target_name} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target_name} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

function(logistics_add_documents_unit_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE logistics_domain_documents)
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
        ${CMAKE_CURRENT_LIST_DIR}/../../../include
    )
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
        if(ENABLE_SANITIZERS)
            target_compile_options(${target_name} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target_name} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

logistics_add_documents_header_test(dem_det_status_test DemDetStatusTest.cpp)
logistics_add_documents_header_test(missing_tariff_alert_item_test MissingTariffAlertItemTest.cpp)
logistics_add_documents_header_test(dem_det_alert_item_test DemDetAlertItemTest.cpp)
logistics_add_documents_header_test(dem_det_alert_report_test DemDetAlertReportTest.cpp)

logistics_add_documents_unit_test(adjustment_note_test AdjustmentNoteTest.cpp)
logistics_add_documents_unit_test(debit_note_test DebitNoteTest.cpp)