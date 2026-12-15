package banditvault.oneclient.mixin;

import banditvault.oneclient.PerformanceDisplay;
import banditvault.oneclient.OneClientUwp;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(targets = "net.minecraft.unmapped.C_95462098", remap = false)
abstract class MenuMixin {
    @Inject(method = "m_93956703(IIF)V", at = @At("TAIL"))
    private void banditMenu(int x, int y, float delta, CallbackInfo ci) {
        if (OneClientUwp.ORIGINAL) {
            OneClientUwp.confirmFrame();
            return;
        }
        PerformanceDisplay.draw(true, x, y);
    }

    @Inject(method = "m_23755539(III)V", at = @At("HEAD"), cancellable = true)
    private void banditClick(int x, int y, int button, CallbackInfo ci) {
        if (!OneClientUwp.ORIGINAL && PerformanceDisplay.click(x, y, button)) ci.cancel();
    }
}
