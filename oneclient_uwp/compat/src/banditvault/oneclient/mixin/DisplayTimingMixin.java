package banditvault.oneclient.mixin;

import banditvault.oneclient.HardwareInfo;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(targets = "net.minecraft.client.Minecraft", remap = false)
abstract class DisplayTimingMixin {
    @Unique private long banditUpdateStart;

    @Inject(method = "m_66101954()V", at = @At(value = "INVOKE", target = "Lorg/lwjgl/opengl/Display;update()V"))
    private void banditBeforeUpdate(CallbackInfo ci) {
        banditUpdateStart = System.nanoTime();
    }

    @Inject(method = "m_66101954()V", at = @At(value = "INVOKE", target = "Lorg/lwjgl/opengl/Display;update()V",
            shift = At.Shift.AFTER))
    private void banditAfterUpdate(CallbackInfo ci) {
        HardwareInfo.record(banditUpdateStart, System.nanoTime());
    }
}
