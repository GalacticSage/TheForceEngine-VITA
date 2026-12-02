/* PS Vita: keep a fixed gap between the code and data segments.
   vita-elf-create appends ~4.5 KB of import/export tables right after the code segment and fails
   ("segment 1 overlaps") when the data segment starts closer than that. */
SECTIONS
{
	. = . + 0x2000;
}
INSERT BEFORE .preinit_array;
