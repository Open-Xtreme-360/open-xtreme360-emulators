/* SPDX-License-Identifier: MIT */
/* The menu's letters, inside the program (SIL Open Font License, assets/OFL.txt). */
	.section .rodata
	.macro asset name, file
	.balign 16
	.global asset_\name
asset_\name:
	.incbin "\file"
	.global asset_\name\()_end
asset_\name\()_end:
	.byte 0
	.endm
	asset title_font, "assets/RedHatDisplay-Bold.ttf"
	asset text_font, "assets/RedHatText-SemiBold.ttf"
