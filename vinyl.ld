SECTIONS {
  .all 0x40071ED8 : { *(.text*) . = ALIGN(4); *(.rodata*) *(.data*) *(.bss*) *(COMMON) }
  .ui1 0x40071D18 : { *(.ui1) }
  .ui2 0x40071968 : { *(.ui2) }
  .ui4 0x4006B0A4 : { *(.ui4) *(.ui4c) }
  .ui5 0x40051A8C : { *(.ui5) }
  .ui6 0x40051E30 : { *(.ui6) }
  .exp 0x40071B44 : { *(.exp) }
  .spare 0x400EC910 : { *(.spare) . = ALIGN(2); *(.ui3) }
  /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
