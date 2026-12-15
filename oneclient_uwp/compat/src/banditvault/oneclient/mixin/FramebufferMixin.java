package banditvault.oneclient.mixin;

import banditvault.oneclient.OneClientUwp;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

@Mixin(targets = "net.minecraft.unmapped.C_16155876", remap = false)
abstract class FramebufferMixin {
    @Shadow public static boolean f_55116004;

    // Original composites its UI into a framebuffer. Ignore the Direct preset's
    // fboEnable=false only when the GL capability check actually passed.
    @Inject(method = "m_16091954()Z", at = @At("HEAD"), cancellable = true)
    private static void banditOriginalFramebuffer(CallbackInfoReturnable<Boolean> result) {
        if (OneClientUwp.ORIGINAL && f_55116004) result.setReturnValue(true);
    }
}
