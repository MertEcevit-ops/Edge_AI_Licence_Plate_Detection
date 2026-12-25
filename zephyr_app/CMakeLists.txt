# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20.0)

set(BOARD stm32n6570_dk CACHE STRING "")
set(SHIELD st_b_cams_imx_mb1854)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(plate_reader LANGUAGES C)

# ST's NPU runtime comes from the installed ST Edge AI Core, the same version that
# generated model/ (it is not copied into this repository because of its licence).
set(STEDGEAI_CORE_DIR $ENV{STEDGEAI_CORE_DIR} CACHE PATH "ST Edge AI Core folder, e.g. /opt/ST/STEdgeAI/4.0")
if(NOT EXISTS ${STEDGEAI_CORE_DIR}/Middlewares/ST/AI/Npu/ll_aton)
  message(FATAL_ERROR "Set STEDGEAI_CORE_DIR to the ST Edge AI Core 4.0 folder")
endif()
set(AI ${STEDGEAI_CORE_DIR}/Middlewares/ST/AI)

target_include_directories(app PRIVATE src core model)
target_sources(app PRIVATE
  src/main.c src/camera.c src/npu.c
  core/detect.c core/plate_text.c core/track.c core/image.c
  model/detector.c model/stai_detector.c model/reader.c model/stai_reader.c)
target_sources_ifdef(CONFIG_PLATE_LINK app PRIVATE src/link.c core/packet.c)

target_include_directories(app PRIVATE ${AI}/Inc ${AI}/Npu/ll_aton ${AI}/Npu/Devices/STM32N6xx)
target_compile_definitions(app PRIVATE
  LL_ATON_PLATFORM=LL_ATON_PLAT_STM32N6 LL_ATON_OSAL=LL_ATON_OSAL_ZEPHYR
  LL_ATON_RT_MODE=LL_ATON_RT_ASYNC LL_ATON_SW_FALLBACK
  LL_ATON_DBG_BUFFER_INFO_EXCLUDED=1 APP_HAS_PARALLEL_NETWORKS=0)
foreach(f ll_aton ll_aton_osal_zephyr ll_aton_debug ll_aton_lib ll_aton_lib_sw_operators
        ll_aton_rt_main ll_aton_runtime ll_aton_cipher ll_aton_stai_internal ll_aton_util
        ll_sw_float ll_sw_integer ecloader)
  target_sources(app PRIVATE ${AI}/Npu/ll_aton/${f}.c)
  set_source_files_properties(${AI}/Npu/ll_aton/${f}.c PROPERTIES COMPILE_OPTIONS "-w")
endforeach()
target_sources(app PRIVATE ${AI}/Npu/Devices/STM32N6xx/npu_cache.c ${AI}/Npu/Devices/STM32N6xx/mcu_cache.c)
target_link_directories(app PUBLIC ${AI}/Lib/GCC/ARMCortexM55)
target_link_libraries(app PRIVATE :NetworkRuntime1200_CM55_GCC.a)
