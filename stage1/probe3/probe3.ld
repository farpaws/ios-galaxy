SECTIONS {
	. = 0;
	.text : { *(.text.head) *(.text.vectors) *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*) }
	. = ALIGN(8);
	_end = .;
	/DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) *(.bss*) *(.ARM.attributes) }
}
