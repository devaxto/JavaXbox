package banditvault.oneclient.mixin;

import banditvault.oneclient.HardwareInfo;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

@Mixin(targets = "net.minecraft.unmapped.C_16155876", remap = false)
abstract class CpuMixin {
    @Inject(method = "m_24812603()Ljava/lang/String;", at = @At("RETURN"), cancellable = true)
    private static void banditCpu(CallbackInfoReturnable<String> result) {
        if ("<unknown>".equals(result.getReturnValue())) result.setReturnValue(HardwareInfo.CPU);
    }
}
