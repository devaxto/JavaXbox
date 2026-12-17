package banditvault.oneclient.mixin;

import banditvault.oneclient.OneClientUwp;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

// Use PolyPlus's own vanilla title and OC button until the player requests
// Compose. Never write a temporary title preference to their OneConfig files.
@Pseudo
@Mixin(targets = "org.polyfrost.polyplus.client.gui.MainMenuReplacement", remap = false)
abstract class OriginalTitleMixin {
    @Unique private static boolean banditRequestedMenu;

    @Inject(method = {"enabled()Z", "replacesTitleScreen()Z"}, at = @At("HEAD"), cancellable = true)
    private static void banditWaitForOC(CallbackInfoReturnable<Boolean> result) {
        if (OneClientUwp.ORIGINAL && !banditRequestedMenu) result.setReturnValue(false);
    }

    @Inject(method = {"switchToLobby()V", "switchToPolyPlusMenu()V"}, at = @At("HEAD"))
    private static void banditOpenOC(CallbackInfo ci) {
        if (!OneClientUwp.ORIGINAL) return;
        banditRequestedMenu = true;
        OneClientUwp.stage("Opening OC");
    }
}
