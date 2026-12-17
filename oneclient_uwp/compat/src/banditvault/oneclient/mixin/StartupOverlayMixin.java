package banditvault.oneclient.mixin;

import banditvault.oneclient.OneClientUwp;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

@Pseudo
@Mixin(targets = "org.polyfrost.polyplus.client.lobby.StartupOverlay", remap = false)
abstract class StartupOverlayMixin {
    @Inject(method = "enabled()Z", at = @At("HEAD"), cancellable = true)
    private static void banditSkipStartupOverlay(CallbackInfoReturnable<Boolean> result) {
        if (OneClientUwp.ORIGINAL) result.setReturnValue(false);
    }
}
