package banditvault.oneclient.mixin;

import java.util.HashMap;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Redirect;

@Mixin(targets = "net.minecraft.unmapped.C_03111506$C_56854011", remap = false)
abstract class SoundSourcesMixin {
    // Paulscode can leave the library alive with a cleared source map after OpenAL fails.
    // Vanilla already treats a missing source as "not playing" under its audio lock.
    @Redirect(method = "playing(Ljava/lang/String;)Z", at = @At(value = "INVOKE",
            target = "Ljava/util/HashMap;get(Ljava/lang/Object;)Ljava/lang/Object;"))
    private Object banditSource(HashMap<?, ?> sources, Object key) {
        return sources == null ? null : sources.get(key);
    }
}
