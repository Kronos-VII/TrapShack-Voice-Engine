# RNNoise v0.2, built from local pinned sources. See PROVENANCE.md.
add_library(tve_rnnoise STATIC
    src/denoise.c src/rnn.c src/pitch.c src/kiss_fft.c src/celt_lpc.c src/nnet.c
    src/nnet_default.c src/parse_lpcnet_weights.c src/rnnoise_data.c src/rnnoise_tables.c)
target_include_directories(tve_rnnoise PUBLIC include PRIVATE src)
target_compile_definitions(tve_rnnoise PRIVATE RNNOISE_BUILD DISABLE_DEBUG_FLOAT)
set_target_properties(tve_rnnoise PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|x86_64|x64)$")
    # SSE4.1 or AVX2/FMA kernels are chosen once per instance from CPUID, so
    # the binary still starts on older CPUs.
    target_sources(tve_rnnoise PRIVATE src/x86/nnet_sse4_1.c src/x86/nnet_avx2.c
        src/x86/x86_dnn_map.c src/x86/x86cpu.c)
    target_compile_definitions(tve_rnnoise PRIVATE RNN_ENABLE_X86_RTCD CPU_INFO_BY_C)
    if(MSVC)
        # MSVC does not define the GCC feature macros the sources test for.
        target_compile_definitions(tve_rnnoise PRIVATE __SSE__ __SSE2__)
        set_source_files_properties(src/x86/nnet_sse4_1.c PROPERTIES COMPILE_DEFINITIONS "__SSE4_1__")
        set_source_files_properties(src/x86/nnet_avx2.c PROPERTIES COMPILE_OPTIONS "/arch:AVX2" COMPILE_DEFINITIONS "__SSE4_1__;__FMA__")
    else()
        set_source_files_properties(src/x86/nnet_sse4_1.c PROPERTIES COMPILE_OPTIONS "-msse4.1")
        set_source_files_properties(src/x86/nnet_avx2.c PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    endif()
endif()
if(MSVC)
    target_compile_definitions(tve_rnnoise PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
    target_compile_options(tve_rnnoise PRIVATE /w)
else()
    target_compile_options(tve_rnnoise PRIVATE -w)
    target_link_libraries(tve_rnnoise PUBLIC m)
endif()
