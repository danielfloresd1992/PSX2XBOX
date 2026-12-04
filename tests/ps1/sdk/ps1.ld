/* Script de enlace para ejecutables PS-X EXE de prueba */
ENTRY(_start)
SECTIONS {
  . = 0x80010000;
  __text_start = .;
  .text : { *(.text.start) *(.text*) }
  .rodata : { *(.rodata*) }
  .data : { *(.data*) *(.sdata*) }
  _gp = ALIGN(16) + 0x7FF0;
  . = ALIGN(4);
  __data_end = .;
  .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(4); __bss_end = .; }
  /DISCARD/ : { *(.MIPS.*) *(.reginfo) *(.comment) *(.pdr) *(.gnu.*) }
}
