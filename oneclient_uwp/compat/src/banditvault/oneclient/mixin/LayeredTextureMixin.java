package banditvault.oneclient.mixin;

import java.awt.Graphics;
import java.awt.Image;
import java.awt.image.BufferedImage;
import java.awt.image.ImageObserver;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Redirect;

@Mixin(targets = {"net.minecraft.unmapped.C_75568734", "net.minecraft.unmapped.C_80745364"}, remap = false)
abstract class LayeredTextureMixin {
    // Both loaders immediately draw one layer per getGraphics(), with no intervening calls.
    // Keep the destination local to the loading thread and never construct a Win32 Graphics.
    @Unique private static final ThreadLocal<BufferedImage> banditDestination = new ThreadLocal<>();

    @Redirect(method = "m_18285387(Lnet/minecraft/unmapped/C_52500310;)V", at = @At(value = "INVOKE",
            target = "Ljava/awt/image/BufferedImage;getGraphics()Ljava/awt/Graphics;"))
    private Graphics banditBeginLayer(BufferedImage destination) {
        banditDestination.set(destination);
        return null; // Only consumed by the paired redirect below.
    }

    @Redirect(method = "m_18285387(Lnet/minecraft/unmapped/C_52500310;)V", at = @At(value = "INVOKE",
            target = "Ljava/awt/Graphics;drawImage(Ljava/awt/Image;IILjava/awt/image/ImageObserver;)Z"))
    private boolean banditDrawLayer(Graphics unused, Image image, int x, int y, ImageObserver observer) {
        BufferedImage destination = banditDestination.get();
        banditDestination.remove();
        BufferedImage layer = (BufferedImage) image;
        int width = Math.min(layer.getWidth(), destination.getWidth() - x);
        int height = Math.min(layer.getHeight(), destination.getHeight() - y);
        for (int j = Math.max(0, -y); j < height; j++) {
            for (int i = Math.max(0, -x); i < width; i++) {
                int pixel = layer.getRGB(i, j);
                int alpha = pixel >>> 24;
                if (alpha == 0) continue;
                if (alpha < 255) {
                    int base = destination.getRGB(x + i, y + j);
                    int remaining = ((base >>> 24) * (255 - alpha) + 127) / 255;
                    int total = alpha + remaining;
                    int result = total << 24;
                    for (int shift = 0; shift <= 16; shift += 8) {
                        int src = (pixel >>> shift) & 255;
                        int dst = (base >>> shift) & 255;
                        result |= ((src * alpha + dst * remaining + total / 2) / total) << shift;
                    }
                    pixel = result;
                }
                destination.setRGB(x + i, y + j, pixel);
            }
        }
        return true;
    }
}
