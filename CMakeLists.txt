cmake_minimum_required(VERSION 3.16)

project(PigeonCpp LANGUAGES CXX)

if (POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif ()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PIGEON_USE_FAISS "Use FAISS for clustering and nearest-centroid search" ON)
option(PIGEON_FETCH_FAISS "Fetch FAISS from GitHub when PIGEON_USE_FAISS is enabled" ON)
option(PIGEON_USE_VECTOR_BATCH_PIR "Use the Vectorized Batch PIR implementation backed by Microsoft SEAL" ON)
option(PIGEON_USE_TIPTOE_EMBEDDING "Use Tiptoe's msmarco-distilbert-base-tas-b embedding backend with PCA projection" OFF)
set(PIGEON_BATCH_PIR_MAX_DIMENSION 16 CACHE STRING "Maximum first dimension for Vectorized Batch PIR demo/test runs")

function(pigeon_patch_faiss_mingw FAISS_SOURCE_DIR)
    if (NOT MINGW)
        return()
    endif ()

    set(_aligned_table "${FAISS_SOURCE_DIR}/faiss/utils/AlignedTable.h")
    if (NOT EXISTS "${_aligned_table}")
        message(FATAL_ERROR "FAISS AlignedTable.h was not found: ${_aligned_table}")
    endif ()

    file(READ "${_aligned_table}" _aligned_table_text)
    if (NOT _aligned_table_text MATCHES "faiss_mingw_posix_memalign")
        set(_needle "#include <faiss/impl/platform_macros.h>\n")
        set(_replacement "#include <faiss/impl/platform_macros.h>\n\n#if defined(__MINGW32__) && !defined(_MSC_VER)\n#include <cerrno>\n#include <malloc.h>\nstatic inline int faiss_mingw_posix_memalign(void **ptr, size_t alignment, size_t size) {\n    if (alignment < sizeof(void*) || (alignment & (alignment - 1)) != 0) {\n        *ptr = nullptr;\n        return EINVAL;\n    }\n    *ptr = _aligned_malloc(size, alignment);\n    return *ptr ? 0 : ENOMEM;\n}\n#ifndef posix_memalign\n#define posix_memalign faiss_mingw_posix_memalign\n#endif\n#undef posix_memalign_free\n#define posix_memalign_free _aligned_free\n#endif\n")
        string(REPLACE "${_needle}" "${_replacement}" _patched_aligned_table "${_aligned_table_text}")
        if (_patched_aligned_table STREQUAL _aligned_table_text)
            message(FATAL_ERROR "Failed to patch FAISS AlignedTable.h for MinGW")
        endif ()
        file(WRITE "${_aligned_table}" "${_patched_aligned_table}")
        message(STATUS "Patched FAISS AlignedTable.h for MinGW aligned allocation")
    endif ()

    set(_distances_simd "${FAISS_SOURCE_DIR}/faiss/utils/distances_simd.cpp")
    if (NOT EXISTS "${_distances_simd}")
        message(FATAL_ERROR "FAISS distances_simd.cpp was not found: ${_distances_simd}")
    endif ()

    file(READ "${_distances_simd}" _distances_simd_text)
    if (NOT _distances_simd_text MATCHES "reinterpret_cast<std::uintptr_t>")
        string(REPLACE "#include <cstring>\n" "#include <cstring>\n#include <cstdint>\n" _patched_distances_simd "${_distances_simd_text}")
        string(REPLACE "((((long)a) | ((long)b) | ((long)c)) & 15)"
                       "((reinterpret_cast<std::uintptr_t>(a) | reinterpret_cast<std::uintptr_t>(b) | reinterpret_cast<std::uintptr_t>(c)) & 15)"
                       _patched_distances_simd "${_patched_distances_simd}")
        if (_patched_distances_simd STREQUAL _distances_simd_text)
            message(FATAL_ERROR "Failed to patch FAISS distances_simd.cpp for MinGW pointer casts")
        endif ()
        file(WRITE "${_distances_simd}" "${_patched_distances_simd}")
        message(STATUS "Patched FAISS distances_simd.cpp for MinGW pointer casts")
    endif ()
endfunction()

if (PIGEON_USE_VECTOR_BATCH_PIR)
    find_package(SEAL 4.1 REQUIRED)

    add_library(VectorizedBatchPIR
            third_party/vectorized_batchpir/src/batchpirclient.cpp
            third_party/vectorized_batchpir/src/batchpirparams.cpp
            third_party/vectorized_batchpir/src/batchpirserver.cpp
            third_party/vectorized_batchpir/src/client.cpp
            third_party/vectorized_batchpir/src/pirparams.cpp
            third_party/vectorized_batchpir/src/server.cpp
    )
    target_include_directories(VectorizedBatchPIR PUBLIC
            ${CMAKE_CURRENT_LIST_DIR}/third_party/vectorized_batchpir
            ${CMAKE_CURRENT_LIST_DIR}/third_party/vectorized_batchpir/header
    )
    target_link_libraries(VectorizedBatchPIR PUBLIC SEAL::seal)
    target_compile_definitions(VectorizedBatchPIR PUBLIC
            PIGEON_BATCH_PIR_MAX_DIMENSION=${PIGEON_BATCH_PIR_MAX_DIMENSION}
    )
    if (WIN32)
        target_link_libraries(VectorizedBatchPIR PUBLIC bcrypt)
    endif ()
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(VectorizedBatchPIR PRIVATE -O3)
    endif ()
endif ()

add_library(PigeonCore
        src/batch_pir_backend.cpp
        src/benchmark.cpp
        src/bulletin_board.cpp
        src/embedding.cpp
        src/retriever.cpp
        src/sender.cpp
        src/service_provider.cpp
        src/toy_crypto.cpp
)

target_include_directories(PigeonCore PUBLIC ${CMAKE_CURRENT_LIST_DIR}/src)

if (PIGEON_USE_TIPTOE_EMBEDDING)
    target_compile_definitions(PigeonCore PUBLIC PIGEON_USE_TIPTOE_EMBEDDING)
endif ()

if (PIGEON_USE_FAISS)
    target_compile_definitions(PigeonCore PUBLIC PIGEON_USE_FAISS)

    if (PIGEON_FETCH_FAISS)
        include(FetchContent)
        set(FAISS_ENABLE_GPU OFF CACHE BOOL "" FORCE)
        set(FAISS_ENABLE_PYTHON OFF CACHE BOOL "" FORCE)
        set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
                faiss
                URL https://github.com/facebookresearch/faiss/archive/refs/tags/v1.8.0.zip
        )
        FetchContent_MakeAvailable(faiss)
        pigeon_patch_faiss_mingw("${faiss_SOURCE_DIR}")
        target_link_libraries(PigeonCore PUBLIC faiss)
    else ()
        find_package(faiss CONFIG REQUIRED)
        target_link_libraries(PigeonCore PUBLIC faiss)
    endif ()
endif ()

if (PIGEON_USE_VECTOR_BATCH_PIR)
    target_compile_definitions(PigeonCore PUBLIC PIGEON_USE_VECTOR_BATCH_PIR)
    target_link_libraries(PigeonCore PUBLIC VectorizedBatchPIR)
endif ()

add_executable(Pigeon src/main.cpp)
target_link_libraries(Pigeon PRIVATE PigeonCore)

add_executable(PigeonTests tests/protocol_tests.cpp)
target_link_libraries(PigeonTests PRIVATE PigeonCore)

enable_testing()
add_test(NAME PigeonProtocolTests COMMAND PigeonTests)
