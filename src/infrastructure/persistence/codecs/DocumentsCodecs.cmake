# Cấu hình CMake riêng cho Codec phân hệ Documents (Lâm Thanh Trúc).
# Không đặt tên CMakeLists.txt trong thư mục codecs/ để tránh tranh chấp quyền sở hữu với FileDataRepository.

if(NOT TARGET logistics_codecs_documents)
    add_library(logistics_codecs_documents STATIC
        ${CMAKE_CURRENT_LIST_DIR}/DebitNoteCodec.cpp
    )

    target_include_directories(logistics_codecs_documents PUBLIC
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
    )

    target_compile_features(logistics_codecs_documents PUBLIC cxx_std_17)

    if(TARGET logistics_domain_documents)
        target_link_libraries(logistics_codecs_documents PUBLIC logistics_domain_documents)
    endif()

    if(MSVC)
        target_compile_options(logistics_codecs_documents PRIVATE /W4 /utf-8)
    else()
        target_compile_options(logistics_codecs_documents PRIVATE -Wall -Wextra)
        if(ENABLE_SANITIZERS)
            target_compile_options(logistics_codecs_documents PRIVATE
                -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(logistics_codecs_documents PUBLIC
                -fsanitize=address,undefined)
        endif()
    endif()
endif()
