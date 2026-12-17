package banditvault.oneclient.mixin;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Pseudo
@Mixin(targets = "org.polyfrost.polyplus.client.gui.lobbyshell.LobbyShell", remap = false)
abstract class LobbyShellMixin {
    @Inject(method = "setEditing", at = @At("HEAD"))
    private void banditCloseForm(CallbackInfo ci) {
        banditvault.oneclient.PolyServerKeyboard.open(null);
    }
}
