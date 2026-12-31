/*
 * Compiled to an object file. second follows first in .text, so before
 * relocation its FDE's initial location is not zero on a target whose
 * relocations keep the addend in place (REL, as on i386).
 */
int first(int x) { return x + 1; }

int second(int x) { return x * 3; }
