package banditvault.oneclient.mixin;

import banditvault.oneclient.OneClientUwp;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Pseudo
@Mixin(targets = {"org.polyfrost.polyplus.client.gui.PolyPlusMainMenuScreen",
        "org.polyfrost.polyplus.client.gui.PolyPlusLobbyScreen"}, remap = false)
abstract class OriginalMenuMixin {
    @Inject(method = "m_93956703(IIF)V", at = @At("RETURN"))
    private void banditOriginalFrame(CallbackInfo ci) {
        OneClientUwp.composeDrawn();
        banditvault.oneclient.PolyServerKeyboard.tick();
    }
}
