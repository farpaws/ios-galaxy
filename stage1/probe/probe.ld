SECTIONS {
	. = 0;
	.text : { *(.text.head) *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*) }
	. = ALIGN(8);
	_end = .;
	/DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) *(.bss*) *(.ARM.attributes) }
}
