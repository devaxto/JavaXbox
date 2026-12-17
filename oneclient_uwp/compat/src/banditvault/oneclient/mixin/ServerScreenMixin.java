package banditvault.oneclient.mixin;

import banditvault.controllercore.ServerKeyboard;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Shadow;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(targets = {"net.minecraft.unmapped.C_82860087", "net.minecraft.unmapped.C_10350466"}, remap = false)
abstract class ServerScreenMixin {
    @Shadow(remap = false) protected abstract void m_29116903(char character, int code);
    @Unique private boolean banditUnavailable;

    @Inject(method = "m_53520780()V", at = @At("TAIL"))
    private void banditServerKeyboard(CallbackInfo ci) {
        if (banditUnavailable) return;
        try {
            for (Field member : getClass().getDeclaredFields()) {
                if (!member.getType().getName().equals("net.minecraft.unmapped.C_16178213")) continue;
                member.setAccessible(true);
                Object field = member.get(this);
                Class<?> type = member.getType();
                if (field == null || !(boolean)type.getMethod("m_88884748").invoke(field)) continue;
                String value = (String)type.getMethod("m_79292215").invoke(field);
                int max = (int)type.getMethod("m_51924759").invoke(field);
                Method set = type.getMethod("m_31911570", String.class);
                ServerKeyboard.Result result = ServerKeyboard.edit(field, value, max, text -> {
                    try {
                        set.invoke(field, text);
                        // Let the normal End-key handler recompute Done/Join validity.
                        m_29116903((char)0, 207);
                    } catch (ReflectiveOperationException e) { throw new IllegalStateException(e); }
                });
                if (result == ServerKeyboard.Result.SUBMITTED && member.getName().equals("f_39059114"))
                    m_29116903((char)0, 15); // Tab from server name to address.
                return;
            }
            ServerKeyboard.close();
        } catch (ReflectiveOperationException | RuntimeException ex) {
            ServerKeyboard.close();
            banditUnavailable = true;
            System.err.println("[Bandit] Server field unavailable: " + ex.getClass().getSimpleName());
        }
    }

    @Inject(method = "m_23755539(III)V", at = @At("RETURN"))
    private void banditSelectServerField(int x, int y, int button, CallbackInfo ci) {
        if (button == 0) ServerKeyboard.rearm();
    }

    @Inject(method = "m_47002234()V", at = @At("HEAD"))
    private void banditCloseServer(CallbackInfo ci) { ServerKeyboard.close(); }
}
