add_library(logistics_presentation_documents STATIC
    DocumentsMenu.cpp
)

target_include_directories(logistics_presentation_documents PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)

target_compile_features(logistics_presentation_documents PUBLIC cxx_std_17)

if(TARGET logistics_domain_documents)
    target_link_libraries(logistics_presentation_documents PUBLIC logistics_domain_documents)
endif()

if(MSVC)
    target_compile_options(logistics_presentation_documents PRIVATE /W4 /utf-8)
else()
    target_compile_options(logistics_presentation_documents PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(logistics_presentation_documents PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(logistics_presentation_documents PUBLIC -fsanitize=address,undefined)
    endif()
endif()
