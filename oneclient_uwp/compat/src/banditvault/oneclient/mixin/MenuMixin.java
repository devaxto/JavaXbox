package banditvault.oneclient.mixin;

import banditvault.oneclient.PerformanceDisplay;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(targets = "net.minecraft.unmapped.C_95462098", remap = false)
abstract class MenuMixin {
    @Inject(method = "m_93956703(IIF)V", at = @At("TAIL"))
    private void banditMenu(CallbackInfo ci) {
        PerformanceDisplay.draw(true);
    }
}
