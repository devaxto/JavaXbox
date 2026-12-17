package banditvault.oneclient.mixin;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Pseudo
@Mixin(targets = "org.polyfrost.polyplus.client.gui.serveredit.ServerEditForm", remap = false)
abstract class ServerEditFormMixin {
    @Inject(method = "<init>", at = @At("RETURN"))
    private void banditOpenForm(CallbackInfo ci) {
        banditvault.oneclient.PolyServerKeyboard.open(this);
    }
}
