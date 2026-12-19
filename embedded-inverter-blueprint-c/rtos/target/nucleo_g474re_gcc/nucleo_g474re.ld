/* ASP3 を使うファームウェアのメモリ配置（STM32G474RE: フラッシュ 512 KB、SRAM 128 KB）
 * タスクと割り込みのスタックは .bss に入る。スタートアップ（ASP3 の start.S）が .data と .bss を用意する */
ENTRY(_kernel_start)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 512K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
}

SECTIONS
{
    .text : ALIGN(4)
    {
        KEEP(*(.vector)) /* リセット時に読まれるベクタテーブル。必ずフラッシュの先頭に置く */
        *(.text*)
        KEEP(*(.init)) KEEP(*(.fini))
        KEEP(*(.rodata._kernel_*_p_evar)) /* ASP3 の設定ツールがビルドの最後に調べる値 */
        *(.rodata .rodata.*)
        . = ALIGN(4);
    } > FLASH
    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) . = ALIGN(4); } > FLASH

    .data : ALIGN(4)
    {
        __data_start = .;
        *(.data*)
        . = ALIGN(4);
    } > RAM AT> FLASH
    __idata_start = LOADADDR(.data);
    __idata_end = __idata_start + SIZEOF(.data);

    .bss (NOLOAD) : ALIGN(4)
    {
        __bss_start = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > RAM
    . = ALIGN(8);
    PROVIDE(end = .);
}
