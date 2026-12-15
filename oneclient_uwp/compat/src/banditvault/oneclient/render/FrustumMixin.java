package banditvault.oneclient.render;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Overwrite;
import org.spongepowered.asm.mixin.Shadow;

@Mixin(targets = "net.minecraft.unmapped.C_26019040", remap = false)
abstract class FrustumMixin {
    @Shadow public float[][] f_03140324;

    /**
     * @author Bandit
     * @reason The corner furthest along the plane normal maximizes the plane equation.
     * Test it once instead of checking up to eight corners per plane per chunk/entity.
     */
    @Overwrite
    public boolean m_72199101(double x0, double y0, double z0, double x1, double y1, double z1) {
        for (float[] p : f_03140324) {
            double x = p[0] >= 0 ? x1 : x0;
            double y = p[1] >= 0 ? y1 : y0;
            double z = p[2] >= 0 ? z1 : z0;
            if (!(p[0] * x + p[1] * y + p[2] * z + p[3] > 0)) return false;
        }
        return true;
    }
}
