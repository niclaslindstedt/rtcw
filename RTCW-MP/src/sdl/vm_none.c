/*
** vm_none.c -- the SDL port has no QVM compiler (JIT).
**
** NOT part of id's Return to Castle Wolfenstein.  Wolf runs its game modules as
** native libraries (no QVMs ship with the game); id's x86 compiler
** (qcommon/vm_x86.c) was a stub on Linux (unix/vm_x86.c).  Should a QVM ever
** be loaded, qcommon/vm.c:VM_Create uses the bytecode interpreter
** (qcommon/vm_interpreted.c), so these are never called.
**
** This program is free software; you can redistribute it and/or modify it
** under the terms of the GNU General Public License version 3 or later.
*/

#include "../qcommon/vm_local.h"

void VM_Compile( vm_t *vm, vmHeader_t *header ) {
	Com_Error( ERR_FATAL, "VM_Compile: no QVM compiler on this platform" );
}

int VM_CallCompiled( vm_t *vm, int *args ) {
	Com_Error( ERR_FATAL, "VM_CallCompiled: no QVM compiler on this platform" );
	return 0;
}
