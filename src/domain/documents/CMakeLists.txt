add_library(logistics_domain_documents STATIC
    AdjustmentNote.cpp
    DebitNote.cpp
    DemDetAlertService.cpp
    DebitNoteService.cpp
)

target_include_directories(logistics_domain_documents PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)

target_compile_features(logistics_domain_documents PUBLIC cxx_std_17)

if(TARGET logistics_domain_fees)
    target_link_libraries(logistics_domain_documents PUBLIC logistics_domain_fees)
else()
    target_sources(logistics_domain_documents PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../fees/Money.cpp
    )
endif()

if(TARGET logistics_domain_customer)
    target_link_libraries(logistics_domain_documents PUBLIC logistics_domain_customer)
endif()

if(MSVC)
    target_compile_options(logistics_domain_documents PRIVATE /W4 /utf-8)
else()
    target_compile_options(logistics_domain_documents PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(logistics_domain_documents PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(logistics_domain_documents PUBLIC -fsanitize=address,undefined)
    endif()
endif()
