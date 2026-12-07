/* RenderWare's change to its copy of libpng, written from the exe's bytes. Its casts of a double to an integer
 * (png.h.patch includes this, and the other patches call int32fromreal at each one) convert through a float with
 * the FPU set to truncate and set back after: fstp dword, fnstcw, fld dword, mov ax / or ah, 0Ch / mov, fldcw,
 * fistp dword, fldcw (png_set_gAMA's at 7d1be0), where the release's call __ftol. The float is the argument's own
 * cast, outside the function: taken as the parameter's conversion instead, png_set_cHRM, png_write_cHRM,
 * png_init_read_transformations and png_build_gamma_table schedule a load or a store an instruction off. */
#ifndef PNGRWREAL_H
#define PNGRWREAL_H

/* It also calls pow, its arguments pushed, where /O2's intrinsic is __CIpow (png_build_gamma_table's at 7da080). */
#pragma function(pow)

static __inline int
int32fromfloat(float x)
{
   short savemode;
   short workmode;
   int res;

   __asm
   {
      fnstcw savemode
      fld dword ptr [x]
      mov ax, savemode
      or ah, 0Ch
      mov workmode, ax
      fldcw workmode
      fistp dword ptr [res]
      fldcw savemode
   }

   return res;
}

#define int32fromreal(x) int32fromfloat((float)(x))

#endif
