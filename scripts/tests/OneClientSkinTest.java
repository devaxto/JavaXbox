import banditvault.oneclient.SkinPixels;
import java.awt.image.BufferedImage;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Path;
import java.util.Arrays;

public final class OneClientSkinTest {
    private static BufferedImage sample(int height, boolean overlay) {
        var image = new BufferedImage(64, height, BufferedImage.TYPE_INT_ARGB);
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < 64; x++) {
                int alpha = overlay && (x + y) % 5 == 0 ? 0 : 255;
                image.setRGB(x, y, (alpha << 24) | (x << 16) | (y << 8) | (x ^ y));
            }
        }
        return image;
    }

    private static int[] pixels(BufferedImage image) {
        return image.getRGB(0, 0, 64, 64, null, 0, 64);
    }

    public static void main(String[] args) throws Exception {
        if (SkinPixels.convert(null) != null) throw new AssertionError("Missing skin");
        for (int height : new int[] {32, 64}) {
            for (boolean overlay : new boolean[] {false, true}) {
                var image = sample(height, overlay);
                var actual = SkinPixels.convert(image);
                if (actual.getWidth() != 64 || actual.getHeight() != 64 || actual == image) {
                    throw new AssertionError("Invalid skin dimensions");
                }
                if (args.length == 0) continue;
                // Only the desktop test invokes vanilla Graphics. No game entry point is called.
                URL jar = Path.of(args[0]).toUri().toURL();
                try (var loader = new URLClassLoader(new URL[] {jar})) {
                    var type = loader.loadClass("net.minecraft.unmapped.C_68075090");
                    var convert = type.getMethod("m_85174467", BufferedImage.class);
                    var expected = (BufferedImage) convert.invoke(type.getConstructor().newInstance(), image);
                    int mismatch = Arrays.mismatch(pixels(expected), pixels(actual));
                    if (mismatch >= 0) throw new AssertionError("Skin mismatch at " + mismatch +
                            " height=" + height + " overlay=" + overlay);
                }
            }
        }
        var translucent = sample(64, false);
        translucent.setRGB(35, 4, 0x7fabcdef);
        if (SkinPixels.convert(translucent).getRGB(35, 4) != 0x7fabcdef) {
            throw new AssertionError("Lost translucent layer");
        }
        System.out.println(args.length == 0 ? "Skin conversion passed" : "Skin pixels matched Minecraft 1.8.9");
    }
}
