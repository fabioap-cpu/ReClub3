// Only race vehicles constructed by 1FAC08 / 2CB63F get a projector.
// Argument 6 independently controls player-only detail and must stay intact.
X86_EXTERN_FUNC(__imp__sub_000FBA90);
X86_FUNC(sub_000FBA90){
    const uint32_t sp=ctx.esp, caller=X86_MEM32(sp);
    if((caller==0x1fac0d || caller==0x2cb644) && !X86_MEM8(sp+0x14)){
        X86_MEM8(sp+0x14)=1;
        __imp__sub_000FBA90(ctx,base);
        X86_MEM8(sp+0x14)=0;
        return;
    }
    __imp__sub_000FBA90(ctx,base);
}

// FDC60 saves EBX on entry. Only its 0x80 pass uses BL at FDE7B
// to skip non-camera vehicles. Keep the original damage, scene, camera
// and headlight checks and use the game's transform and spotlight list.
X86_EXTERN_FUNC(__imp__sub_000E3A30);
X86_FUNC(sub_000E3A30){
    const bool carDraw=X86_MEM32(ctx.esp)==0xfde40;
    __imp__sub_000E3A30(ctx,base);
    if(mc3::style && carDraw && X86_MEM32(ctx.esp+0x164)==0x80 && !(ctx.ebx&255u) &&
       X86_MEM32(ctx.esi+0x2ec) && X86_MEM8(ctx.esi+0x1ac))
        ctx.ebx|=1u;
}

// FBBE2 can fail under guest heap pressure. Preserve the null projector
// so FDEAE can skip it, without running the setup method on address zero.
X86_EXTERN_FUNC(__imp__sub_0003C3E0);
X86_FUNC(sub_0003C3E0){
    if(!ctx.ecx && X86_MEM32(ctx.esp)==0xfbc20){ctx.esp+=0x1c;return;}
    __imp__sub_0003C3E0(ctx,base);
}
