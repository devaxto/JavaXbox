package banditvault.oneclient.mixin;

import banditvault.oneclient.PerformanceDisplay;
import banditvault.oneclient.OneClientUwp;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(targets = "net.minecraft.unmapped.C_97866173", remap = false)
abstract class HudMixin {
    @Inject(method = "m_94668477(F)V", at = @At("TAIL"))
    private void banditHud(CallbackInfo ci) {
        if (OneClientUwp.ORIGINAL) {
            OneClientUwp.confirmWorldFrame();
            return;
        }
        PerformanceDisplay.draw(false, 0, 0);
    }
}
