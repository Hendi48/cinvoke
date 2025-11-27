/*
C/Invoke Source Code File

Copyright (c) 2006 Will Weisser
Copyright (c) 2018-2019 Hendi

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

   1. Redistributions of source code must retain the above copyright notice,
this list of conditions and the following disclaimer.
   2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation
and/or other materials provided with the distribution.
   3. The name of the author may not be used to endorse or promote products
derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR IMPLIED
WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO
EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
*/
#ifdef CINVOKE_BUILD
#include "../cinvoke.h"
#include "../cinvoke-private.h"
#else
#include "cinvoke.h"
#include "cinvoke-private.h"
#endif

#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

void arch_free_errstr(char *str) {
	free(str);
}

cinv_status_t arch_library_create(CInvContext *context, const char *path,
	ArchLibrary *library_out) {
	void *dl = dlopen(path, RTLD_LAZY);
	if (!dl) {
		context_set_error(context, -1, strdup(dlerror()), 1);
		return CINV_ERROR;
	}
		
	library_out->dl = dl;

	return CINV_SUCCESS;
}
cinv_status_t arch_library_get_entrypoint(CInvContext *context,
	ArchLibrary *library, const char *name, void **entrypoint_out) {
	void *sym = dlsym(library->dl, name);
	if (!sym) {
		context_set_error(context, -1, strdup(dlerror()), 1);
		return CINV_ERROR;
	}

	*entrypoint_out = sym;

	return CINV_SUCCESS;
}
cinv_status_t arch_library_delete(CInvContext *context, ArchLibrary *library) {
	if (dlclose(library->dl)) {
		context_set_error(context, -1, strdup(dlerror()), 1);
		return CINV_ERROR;
	}

	return CINV_SUCCESS;
}

const static int LEN = 4096;

char *arch_callback_stub(void *functionp, void *param,
	short stacksize, cinv_callconv_t cc, cinv_type_t types[], int numparams) {
	char *ret = mmap(0, LEN, PROT_EXEC|PROT_READ|PROT_WRITE,
		MAP_ANON|MAP_PRIVATE, -1, 0);
	if (ret == MAP_FAILED)
		return NULL;
	
	// void f() { ((void (*)(void *))0xAAAABBBB)((void *)0xCCCCDDDD); } but changed r3 to r4
	memcpy(ret,
		"\x00\xC0\xA0\xE1" // mov r12, r0
		"\x0C\x00\x9F\xE5\x10\x40\x2D\xE9\x08\x40\x9F\xE5"
		"\x34\xFF\x2F\xE1\x10\x80\xBD\xE8"
		"\xDD\xDD\xCC\xCC\xBB\xBB\xAA\xAA",
		32);

	memcpy(ret + 24, &param, 4);
	memcpy(ret + 28, &functionp, 4);
	
	return ret;
}
void arch_free_stub(char *stub) {
	munmap(stub, LEN);
}

static int is_long(cinv_type_t t) {
	return t == CINV_T_EXTRALONG || t == CINV_T_DOUBLE;
}

int arch_is_register_parm(cinv_callconv_t callingconvention, int index,
	int num_params, cinv_type_t types[]) {
	int num = 0;
	int i;
	for (i = 0; i <= index; i++) {
		if (is_long(types[i]))
			num += (i != 1 ? 2 : 3); // ARMEL: 64-bit types can only be stored in r0-r1 OR r2-r3
		else
			num++;
	}
	return num <= 4;
}

void set_parm(ArchRegParms *regparms, int index, void *p, cinv_type_t type) {
	int *toset[] = {
		&(regparms->io0), &(regparms->io1), &(regparms->io2),
		&(regparms->io3)
	};
	switch (type) {
	case CINV_T_CHAR:
		*(toset[index]) = *(char *)p;
		break;
	case CINV_T_SHORT:
		*(toset[index]) = *(short *)p;
		break;
	case CINV_T_PTR:
	case CINV_T_INT:
	case CINV_T_LONG:
		*(toset[index]) = *(int *)p;
		break;
	case CINV_T_DOUBLE:
	case CINV_T_EXTRALONG:
		*(toset[index]) = (int)((*(long long *)p) & 0xFFFFFFFF);
		*(toset[index + 1]) = (int)((*(long long *)p) >> 32);
		break;
	case CINV_T_FLOAT:
		*((float *)toset[index]) = *(float *)p;
		break;
	default: break;
	}
}

void arch_set_register_parms(ArchRegParms *regparms, 
	cinv_callconv_t callingconvention, int num_params, void *parameters[], 
	cinv_type_t types[]) {
	int num = 0;
	int i;
	for (i = 0; i < num_params; i++) {
		if (num < 4) {
			if (is_long(types[i]) && i == 1) { // ARMEL
				num++;
			}
			set_parm(regparms, num, parameters[i], types[i]);
			if (is_long(types[i]))
				num += 2;
			else
				num++;
		}
	}
}
void get_parm(void *po, int index, ArchRegParms *regparms, cinv_type_t type) {
	int *toget[] = {
		&(regparms->io0), &(regparms->io1), &(regparms->io2),
		&(regparms->io3)
	};
	switch (type) {
	case CINV_T_CHAR:
		*(char *)po = *toget[index];
		break;
	case CINV_T_SHORT:
		*(short *)po = *toget[index];
		break;
	case CINV_T_PTR:
	case CINV_T_INT:
	case CINV_T_LONG:
		*(int *)po = *toget[index];
		break;
	case CINV_T_DOUBLE:
	case CINV_T_EXTRALONG:
		*(long long *)po = ((long long)*toget[index + 1]) << 32;
		*(long long *)po |= *toget[index];
		break;
	case CINV_T_FLOAT:
		*(float *)po = *((float *)toget[index]);
		break;
	default: break;
	}
}
void arch_get_register_parms(ArchRegParms *regparms,
	cinv_callconv_t callingconvention, int num_params, void *parameters_out[],
	cinv_type_t types[]) {
	int num = 0;
	int i;
	for (i = 0; i < num_params; i++) {
		if (num < 4) {
			if (is_long(types[i]) && i == 1) { // ARMEL
				num++;
			}
			get_parm(parameters_out[i], num, regparms, types[i]);
			if (is_long(types[i]))
				num += 2;
			else
				num++;
		}
	}
}

void arch_getval_char(ArchRetValue *archval, char *outval) {
	*outval = archval->ivallow;
}
void arch_getval_short(ArchRetValue *archval, short *outval) {
	*outval = archval->ivallow;
}
void arch_getval_int(ArchRetValue *archval, int *outval) {
	*outval = archval->ivallow;
}
void arch_getval_long(ArchRetValue *archval, long int *outval) {
	*outval = archval->ivallow;
}
void arch_getval_extralong(ArchRetValue *archval, long long int *outval) {
	*outval = archval->ivalhigh;
	*outval <<= 32;
	*outval |= archval->ivallow;
}
void arch_getval_float(ArchRetValue *archval, float *outval) {
	*(int*)outval = archval->ivallow;
}
void arch_getval_double(ArchRetValue *archval, double *outval) {
	*(int*)outval = archval->ivallow;
	*((int*)outval+1) = archval->ivalhigh;
}
void arch_getval_ptr(ArchRetValue *archval, void **outval) {
	*outval = (void *)archval->ivallow;
}

void arch_setval_char(ArchRetValue *archval, char val) {
	archval->ivallow = val;
}
void arch_setval_short(ArchRetValue *archval, short val) {
	archval->ivallow = val;
}
void arch_setval_int(ArchRetValue *archval, int val) {
	archval->ivallow = val;
}
void arch_setval_long(ArchRetValue *archval, long int val) {
	archval->ivallow = val;
}
void arch_setval_extralong(ArchRetValue *archval, long long int val) {
	archval->ivalhigh = (val >> 32);
	archval->ivallow = val;
}
void arch_setval_float(ArchRetValue *archval, float val) {
	archval->ivallow = *(int*)&val;
}
void arch_setval_double(ArchRetValue *archval, double val) {
	archval->ivalhigh = (*(long long int*)&val >> 32);
	archval->ivallow = *(int*)&val;
}
void arch_setval_ptr(ArchRetValue *archval, void *val) {
	archval->ivallow = (int)val;
}

void arch_size_char(int *stacksize_out, int *structsize_out,
	int *structalign_out) {
	*stacksize_out = 4;
	*structsize_out = 1;
}
void arch_size_short(int *stacksize_out, int *structsize_out,
	int *structalign_out) {
	*stacksize_out = 4;
	*structsize_out = 2;
	*structalign_out = 2;
}
void arch_size_int(int *stacksize_out, int *structsize_out,
	int *structalign_out) {
	*stacksize_out = 4;
	*structsize_out = 4;
	*structalign_out = 4;
}
void arch_size_long(int *stacksize_out, int *structsize_out,
	int *structalign_out) {
	*stacksize_out = 4;
	*structsize_out = 4;
	*structalign_out = 4;
}
void arch_size_extralong(int *stacksize_out, int *structsize_out,
	int *structalign_out) {
	*stacksize_out = 8;
	*structsize_out = 8;
	*structalign_out = 8; // ?
}
void arch_size_float(int *stacksize_out, int *structsize_out,
	int *structalign_out) {
	*stacksize_out = 4;
	*structsize_out = 4;
	*structalign_out = 4;
}
void arch_size_double(int *stacksize_out, int *structsize_out,
	int *structalign_out) {
	*stacksize_out = 8;
	*structsize_out = 8;
	*structalign_out = 8; // ?
}
void arch_size_ptr(int *stacksize_out, int *structsize_out,
	int *structalign_out) {
	*stacksize_out = 4;
	*structsize_out = 4;
	*structalign_out = 4;
}
