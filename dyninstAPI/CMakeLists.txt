include_guard(GLOBAL)

include(DyninstLibrary)

add_subdirectory(src/ASTs)
add_subdirectory(src/BPatch)
add_subdirectory(src/codegen)
add_subdirectory(src/parsing)
add_subdirectory(src/patching)
add_subdirectory(src/dynproc)
add_subdirectory(src/registerSpace)
add_subdirectory(src/Relocation)
add_subdirectory(src/StackMod)
add_subdirectory(src/trampolines)

set(
  _subprojects
  dyninstAPI_ASTs
  dyninstAPI_bpatch
  dyninstAPI_codegen
  dyninstAPI_parsing
  dyninstAPI_patching
  dyninstAPI_dynproc
  dyninstAPI_registerSpace
  dyninstAPI_relocation
  dyninstAPI_trampolines
)

if(TARGET dyninstAPI_stackmod)
  list(APPEND _subprojects dyninstAPI_stackmod)
endif()

set(_public_headers ${_BPatch_public_headers})

set(
  _private_headers
  src/addressSpace.h
  src/AmdgpuKernelDescriptor.h
  src/AmdgpuPointHandler.h
  ${PROJECT_SOURCE_DIR}/external/amdgpu/AMDHSAKernelDescriptor.h
  ${PROJECT_SOURCE_DIR}/external/amdgpu/AMDGPUEFlags.h
  src/binaryEdit.h
  src/codeRange.h
  src/debug.h
  src/emitter.h
  src/emit-x86.h
  src/find_main.h
  src/freebsd.h
  src/hybridAnalysis.h
  src/image.h
  src/inst-aarch64.h
  src/inst-power.h
  src/inst-x86.h
  src/linux-aarch64.h
  src/linux.h
  src/linux-power.h
  src/linux-x86.h
  src/mapped_module.h
  src/mapped_object.h
  src/opcode.h
  src/os.h
  src/pdwinnt.h
  src/PointHandler.h
  src/regTracker.h
  src/unix.h
  src/util.h
)

set(
  _sources
  src/addressSpace.C
  src/binaryEdit.C
  src/codeRange.C
  src/debug.C
  src/find_main.C
  src/find_main_aarch64.C
  src/find_main_ppc.C
  src/find_main_riscv64.C
  src/find_main_pe.C
  src/find_main_x86.C
  src/hybridCallbacks.C
  src/hybridInstrumentation.C
  src/hybridOverwrites.C
  src/image.C
  src/mapped_module.C
  src/mapped_object.C
  src/regTracker.C
  src/variable.C
)

if(DYNINST_CODEGEN_ARCH_I386 OR DYNINST_CODEGEN_ARCH_X86_64)
  list(APPEND _sources src/addressSpace-x86.C src/inst-x86.C src/emit-x86.C)

  if(DYNINST_CODEGEN_ARCH_I386)
    list(APPEND _sources src/addressSpace-IA32.C)
  elseif(DYNINST_CODEGEN_ARCH_X86_64)
    list(APPEND _sources src/addressSpace-AMD64.C)
  endif()

elseif(DYNINST_CODEGEN_ARCH_PPC64LE)
  list(APPEND _sources src/addressSpace-ppc.C src/inst-power.C)
elseif(DYNINST_CODEGEN_ARCH_AARCH64)
  list(APPEND _sources src/addressSpace-aarch64.C)
elseif(DYNINST_CODEGEN_ARCH_AMDGPU_GFX9)
  # One build for the gfx9 family (DYNINST_CODEGEN_ARCH_AMDGPU_GFX9): the emitter of each generation
  # (gfx908, gfx90a, gfx940, gfx950) is built in, and the instrumented object's is picked at run time.
  list(
    APPEND _sources
    src/addressSpace-amdgpu.C
    src/inst-amdgpu.C
    src/AmdgpuKernelDescriptor.C
    src/AmdgpuPointHandler.C
    src/amdgpu-kernel-meta.C
    src/amdgpu-scratch-abi-gfx908.C
    src/amdgpu-emitcall-gfx908.C
  )
endif()

if(DYNINST_OS_FreeBSD)
  list(APPEND _sources src/freebsd.C src/unix.C)
elseif(DYNINST_OS_Linux)
  list(APPEND _sources src/linux.C src/unix.C)
  if(DYNINST_HOST_ARCH_I386 OR DYNINST_HOST_ARCH_X86_64)
    list(APPEND _sources src/linux-x86.C)
  elseif(DYNINST_HOST_ARCH_PPC64LE)
    list(APPEND _sources src/linux-power.C)
  elseif(DYNINST_HOST_ARCH_AARCH64)
    list(APPEND _sources src/linux-aarch64.C)
  endif()
elseif(DYNINST_OS_Windows)
  list(
    APPEND _sources
    src/hybridCallbacks.C
    src/hybridInstrumentation.C
    src/hybridOverwrites.C
    src/inst-winnt.C
    src/pdwinnt.C
  )
endif()

dyninst_library(
  dyninstAPI
  PUBLIC_HEADER_FILES ${_public_headers}
  PRIVATE_HEADER_FILES ${_private_headers}
  SOURCE_FILES ${_sources}
  DYNINST_DEPS common instructionAPI stackwalk pcontrol patchAPI parseAPI symtabAPI
  DYNINST_INTERNAL_DEPS dynDwarf dynElf ${_subprojects}
  HEADER_DEPS Dyninst::Boost_headers
  PRIVATE_DEPS Threads::Threads Dyninst::PeParse
)

# gcc/clang search directories
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  execute_process(
    COMMAND ${CMAKE_CXX_COMPILER} -print-search-dirs
    OUTPUT_VARIABLE SEARCH_DIRS
  )
  if(SEARCH_DIRS MATCHES "libraries:[ ]?[=]?(.+)\n")
    set(DYNINST_COMPILER_SEARCH_DIRS ${CMAKE_MATCH_1})
  endif()

  # Rewriting a 32-bit static binary links the 32-bit libgcc.a, which is only
  # in the compiler's 32-bit multilib directory. The rewriter skips archives of
  # the wrong word size, so these follow the native directories.
  if(BUILD_RTLIB_32)
    execute_process(
      COMMAND ${CMAKE_CXX_COMPILER} -m32 -print-search-dirs
      OUTPUT_VARIABLE SEARCH_DIRS_32
    )
    if(SEARCH_DIRS_32 MATCHES "libraries:[ ]?[=]?(.+)\n")
      string(APPEND DYNINST_COMPILER_SEARCH_DIRS ":${CMAKE_MATCH_1}")
    endif()
  endif()
endif()

foreach(t ${dyninstAPI_TARGETS})
  if(DYNINST_OS_Windows)
    target_link_libraries(${t} PRIVATE dbghelp WS2_32 imagehlp)
  endif()

  if(DYNINST_OS_UNIX)
    target_compile_definitions(
      ${t}
      PRIVATE "DYNINST_COMPILER_SEARCH_DIRS=${DYNINST_COMPILER_SEARCH_DIRS}"
    )
  endif()
endforeach()

foreach(sp ${_subprojects})
  target_include_directories(
    dyninstAPI_headers
    INTERFACE "$<BUILD_INTERFACE:$<TARGET_PROPERTY:${sp},INTERFACE_INCLUDE_DIRECTORIES>>"
  )
endforeach()
