# TOPPERS/ASP3 のターゲット依存部（NUCLEO-G474RE。STM32G474RE、Cortex-M4F）
#   asp3_core の外に置くターゲット（ASP3_TARGET_DIR で渡す）。asp3_core の target/mps2_an386_gcc を元にした
set(TARGETDIR ${CMAKE_CURRENT_LIST_DIR})

list(APPEND ASP3_CFG_FILES ${TARGETDIR}/target_kernel.cfg)
list(APPEND ASP3_KERNEL_CFG_TRB_FILES ${TARGETDIR}/target_kernel.py)
list(APPEND ASP3_CHECK_TRB_FILES ${TARGETDIR}/target_check.py)
list(APPEND ASP3_INCLUDE_DIRS ${TARGETDIR})

list(APPEND ASP3_COMPILE_DEFS
    TOPPERS_CORTEX_M4
    __TARGET_ARCH_THUMB=4
    TOPPERS_FPU_ENABLE         # 浮動小数点の演算回路を使う
    TOPPERS_FPU_CONTEXT        # タスクの切り替えで、浮動小数点のレジスタも保存する
    TOPPERS_FPU_LAZYSTACKING)

# 浮動小数点の渡し方（hard）は、制御の層のライブラリと同じにする（違うとリンクできない）
set(ASP3_CPU_OPTIONS -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16)
list(APPEND ASP3_COMPILE_OPTIONS ${ASP3_CPU_OPTIONS} -ffunction-sections -fdata-sections)
list(APPEND ASP3_LINK_OPTIONS ${ASP3_CPU_OPTIONS} -nostartfiles --specs=nosys.specs -Wl,--gc-sections)
set(ASP3_LDSCRIPT ${TARGETDIR}/nucleo_g474re.ld)

list(APPEND ASP3_TARGET_C_FILES
    ${TARGETDIR}/target_kernel_impl.c
    ${TARGETDIR}/target_board.c
    ${TARGETDIR}/target_timer.c)

include(${ASP3_ROOT_DIR}/arch/arm_m_gcc/common/arch.cmake)
