/* Same content as bionic libc/arch-common/bionic/crtend.S (32-bit arm): the terminators of the arrays
   that crtbegin_dynamic.o opens with __PREINIT_ARRAY__ / __INIT_ARRAY__ / __FINI_ARRAY__. */
	.section .preinit_array, "aw"
	.balign 4
	.long 0
	.section .init_array, "aw"
	.balign 4
	.long 0
	.section .fini_array, "aw"
	.balign 4
	.long 0
	.section .note.GNU-stack, "", %progbits
