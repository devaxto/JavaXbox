package banditvault.oneclient.render;

import banditvault.oneclient.ModelBatch;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(targets = "net.minecraft.unmapped.C_94760802", remap = false)
abstract class ModelBatchMixin {
    // Collect the quads of a whole model part inside one legacy display list.
    // Argentum's PolygonMixin skips per-face begin/draw while this builder is active.
    @Inject(method = "m_29024027(F)V", at = @At(value = "INVOKE",
            target = "Lorg/lwjgl/opengl/GL11;glNewList(II)V", shift = At.Shift.AFTER))
    private void banditBeginPart(float scale, CallbackInfo ci) throws Throwable {
        ModelBatch.begin();
    }

    @Inject(method = "m_29024027(F)V", at = @At(value = "INVOKE",
            target = "Lorg/lwjgl/opengl/GL11;glEndList()V"))
    private void banditEndPart(float scale, CallbackInfo ci) throws Throwable {
        ModelBatch.end();
    }
}
