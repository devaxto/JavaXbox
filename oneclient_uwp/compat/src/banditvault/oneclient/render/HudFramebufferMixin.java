package banditvault.oneclient.render;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

@Mixin(targets = "net.minecraft.unmapped.C_16155876", remap = false)
abstract class HudFramebufferMixin {
    @Shadow public static boolean f_55116004;

    // Polydium's optional HUD cache needs FBO support. Leave options.txt untouched.
    @Inject(method = "m_16091954()Z", at = @At("HEAD"), cancellable = true)
    private static void banditHudFramebuffer(CallbackInfoReturnable<Boolean> result) {
        if (f_55116004) result.setReturnValue(true);
    }
}
