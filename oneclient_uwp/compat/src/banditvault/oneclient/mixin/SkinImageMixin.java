package banditvault.oneclient.mixin;

import banditvault.oneclient.SkinPixels;
import java.awt.image.BufferedImage;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

@Mixin(targets = "net.minecraft.unmapped.C_68075090", remap = false)
abstract class SkinImageMixin {
    @Inject(method = "m_85174467(Ljava/awt/image/BufferedImage;)Ljava/awt/image/BufferedImage;",
            at = @At("HEAD"), cancellable = true)
    private void banditConvertSkin(BufferedImage input, CallbackInfoReturnable<BufferedImage> result) {
        result.setReturnValue(SkinPixels.convert(input));
    }
}
