/*
 * anm_run_quick, as a static function: each file whose sprite loop calls it every pass includes this and
 * gets its own copy beside the loop. One shared copy can sit beside only one caller, and the I-cache is
 * 4 KB and direct-mapped (tools/icache.py): with the player's shots and the effects both calling one
 * copy, one of them always lost.
 */
#define INS_TIME(p)     (*(s16 *)(p))     /* as anm.c's */

/* anm_run's frame for the common idle case, exactly: nothing due, no interrupt, no move to interpolate,
   a scale's interpolation done as anm_run does it (the bullets' spawn shrink), and a fade (if any) that
   changes alpha alone (the other channels, equal at both ends, come out unchanged from anm_run's
   per-channel sum). Returns 0 when it doesn't apply, for anm_run. */
static int anm_run_quick(AnmVm *vm)
{
    u8 *ins = vm->ip;
    s32 f, d;
    int c0, c;

    if (!ins || vm->interrupt || INS_TIME(ins) <= vm->time || vm->dpos)
        return 0;
    if (vm->dcolor > 0 && (vm->color0 ^ vm->color1) & 0x00FFFFFF)
        return 0;
    vm->rot[0] += vm->rotvel[0];
    vm->rot[1] += vm->rotvel[1];
    vm->rot[2] += vm->rotvel[2];
    if (vm->dscale > 0) {                       /* as anm_run: the spawn animations' shrink */
        vm->tscale++;
        if (vm->tscale >= vm->dscale) {
            vm->sy = vm->sfy;
            vm->sx = vm->sfx;
            vm->dscale = 0;
            vm->sfx = vm->sfy = 0;
        } else {
            f = (vm->tscale << 16) / vm->dscale;
            d = vm->sfx - vm->six;              /* anm.c's mulfrac */
            vm->sx = vm->six + (d >> 16) * f + (s32)((((u32)d & 0xFFFF) * (u32)f) >> 16);
            d = vm->sfy - vm->siy;
            vm->sy = vm->siy + (d >> 16) * f + (s32)((((u32)d & 0xFFFF) * (u32)f) >> 16);
        }
        if (vm->flags & VM_FLIP_X)
            vm->sx = -vm->sx;
        if (vm->flags & VM_FLIP_Y)
            vm->sy = -vm->sy;
    } else {
        vm->sy += vm->sfy;
        vm->sx += vm->sfx;
    }
    if (vm->dcolor > 0) {
        vm->tcolor++;
        f = vm->tcolor >= vm->dcolor ? 65536 : (vm->tcolor << 16) / vm->dcolor;
        c0 = (int)(vm->color0 >> 24);
        c = c0 + ((((int)(vm->color1 >> 24) - c0) * f) >> 16);
        if (c < 0)
            c = 0;
        if (c > 255)
            c = 255;
        vm->color = (vm->color0 & 0x00FFFFFF) | (u32)c << 24;
        if (vm->tcolor >= vm->dcolor)
            vm->dcolor = 0;
    }
    vm->time++;
    return 1;
}

